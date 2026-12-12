//! Explicit non-RT SIGNAL driver. Merely constructing a worker never spawns
//! this service, arms audio, or makes an uncertified host eligible.
use super::*;
use kirin_measure::measure_probe_gate::AcceptedProbeRepeat;

use std::{
    io,
    sync::{
        atomic::{AtomicBool, AtomicU8},
        mpsc::{self, Receiver, RecvTimeoutError, SyncSender, TrySendError},
    },
    thread::{self, JoinHandle},
    time::Duration,
};

const COMMANDS: usize = 4;
const DRAIN_INTERVAL: Duration = Duration::from_millis(3);
const IDLE_INTERVAL: Duration = Duration::from_millis(100);

enum Command {
    Prepare {
        mark: ProbeRepeatMark,
        channels: usize,
        expected_frames: u64,
        deadline: Instant,
        callback_watermark_ns: Arc<AtomicU64>,
        reply: mpsc::Sender<Option<PostIngress>>,
    },
    Written(Box<SignalWrittenProof>),
    Finish(
        Box<CompletedLocalMeasurement>,
        mpsc::Sender<Result<(), MeasureCompletionError>>,
    ),
}

/// One actual completed PRE write, owned by the non-RT controller until queued.
pub struct SignalWrittenProof {
    pub span: WrittenProbeSpan,
    pub floors: SweepNoiseFloor,
    pub accepted: AcceptedProbeRepeat,
}

/// Owner/control-thread end. Commands carry only already available proofs.
/// There is no constructor or write path for starting host playback here.
pub struct SignalWorkerHandle {
    command: Option<SyncSender<Command>>,
    joined: Option<JoinHandle<()>>,
    observed: Arc<AtomicU8>,
    stopping: Arc<AtomicBool>,
}

impl SignalMeasureWorker {
    pub fn spawn(self) -> io::Result<SignalWorkerHandle> {
        let (command, receiver) = mpsc::sync_channel(COMMANDS);
        let observed = Arc::new(AtomicU8::new(0));
        let status = Arc::clone(&observed);
        let stopping = Arc::new(AtomicBool::new(false));
        let worker_stopping = Arc::clone(&stopping);
        let joined = thread::Builder::new()
            .name("hypha-measure-signal".into())
            .spawn(move || run(self, receiver, status, worker_stopping))?;
        Ok(SignalWorkerHandle {
            command: Some(command),
            joined: Some(joined),
            observed,
            stopping,
        })
    }
}

impl SignalWorkerHandle {
    /// Control thread only. The returned receiver never waits on the audio thread.
    pub fn request_repeat(
        &self,
        mark: ProbeRepeatMark,
        channels: usize,
        expected_frames: u64,
        deadline: Instant,
        callback_watermark_ns: Arc<AtomicU64>,
    ) -> Option<Receiver<Option<PostIngress>>> {
        let (reply, prepared) = mpsc::channel();
        self.command
            .as_ref()?
            .try_send(Command::Prepare {
                mark,
                channels,
                expected_frames,
                deadline,
                callback_watermark_ns,
                reply,
            })
            .ok()?;
        Some(prepared)
    }

    /// A full queue returns the exact proof, allowing a control-thread retry
    /// rather than losing a completed PRE write while POST is still draining.
    pub fn submit_written(
        &self,
        proof: Box<SignalWrittenProof>,
    ) -> Result<(), Box<SignalWrittenProof>> {
        let Some(command) = self.command.as_ref() else {
            return Err(proof);
        };
        match command.try_send(Command::Written(proof)) {
            Ok(()) => Ok(()),
            Err(
                TrySendError::Full(Command::Written(proof))
                | TrySendError::Disconnected(Command::Written(proof)),
            ) => Err(proof),
            Err(_) => unreachable!("try_send returns precisely the submitted command"),
        }
    }

    pub fn observed_repeats(&self) -> u8 {
        self.observed.load(Ordering::Acquire)
    }

    /// Only a controller that observed the three real outcomes should request completion.
    /// A busy/closed mailbox returns the same report metadata for an explicit retry.
    pub fn request_finish(
        &self,
        document: Box<CompletedLocalMeasurement>,
    ) -> Result<Receiver<Result<(), MeasureCompletionError>>, Box<CompletedLocalMeasurement>> {
        if self.observed_repeats() != 3 {
            return Err(document);
        }
        let Some(command) = self.command.as_ref() else {
            return Err(document);
        };
        let (reply, receipt) = mpsc::channel();
        match command.try_send(Command::Finish(document, reply)) {
            Ok(()) => Ok(receipt),
            Err(
                TrySendError::Full(Command::Finish(document, _))
                | TrySendError::Disconnected(Command::Finish(document, _)),
            ) => Err(document),
            Err(_) => unreachable!("try_send returns precisely the submitted command"),
        }
    }

    /// Teardown only, off the audio thread. A dropped result receiver does
    /// not permit the pump to send a second terminal result.
    pub fn stop_and_join(mut self) -> thread::Result<()> {
        self.request_service_stop();
        self.joined.take().map_or(Ok(()), JoinHandle::join)
    }

    /// Revoke the non-RT service work without waiting for a running FFT.
    /// The controller still owns output stop and exact result cancellation.
    pub fn request_service_stop(&mut self) {
        // Set before dropping the sender: a disconnected queue can still
        // deliver buffered commands, which are not new stop authority.
        self.stopping.store(true, Ordering::Release);
        drop(self.command.take());
    }

    /// Reap only after the thread finished. Do not block a UI message tick
    /// or interpret service completion as confirmation of stopped output.
    pub fn try_reap_service(&mut self) -> Option<thread::Result<()>> {
        if !self.joined.as_ref()?.is_finished() {
            return None;
        }
        self.joined.take().map(JoinHandle::join)
    }
}

impl Drop for SignalWorkerHandle {
    fn drop(&mut self) {
        self.request_service_stop();
    }
}

fn run(
    mut worker: SignalMeasureWorker,
    commands: Receiver<Command>,
    observed: Arc<AtomicU8>,
    stopping: Arc<AtomicBool>,
) {
    let mut written = None;
    while !stopping.load(Ordering::Acquire) {
        let interval = if worker.next_repeat.is_some() {
            DRAIN_INTERVAL
        } else {
            IDLE_INTERVAL
        };
        let command = commands.recv_timeout(interval);
        if stopping.load(Ordering::Acquire) {
            return;
        }
        match command {
            Ok(Command::Prepare {
                mark,
                channels,
                expected_frames,
                deadline,
                callback_watermark_ns,
                reply,
            }) => {
                let result = worker.prepare_repeat(
                    mark,
                    channels,
                    expected_frames,
                    deadline,
                    callback_watermark_ns,
                );
                if matches!(reply.send(result), Err(mpsc::SendError(Some(_)))) {
                    // No controller took the POST ingress. Drop its paired
                    // reader immediately; a callback can never complete it.
                    return;
                }
            }
            Ok(Command::Written(proof)) => {
                if worker.next_repeat.is_none() || written.is_some() {
                    worker.analysis_failed();
                    return;
                }
                written = Some(proof);
            }
            Ok(Command::Finish(document, reply)) => {
                let _ = reply.send(worker.finish(*document));
                return;
            }
            Err(RecvTimeoutError::Disconnected) => return,
            Err(RecvTimeoutError::Timeout) => {}
        }
        // Poll independent of PRE proof and of UI or control tick. Waiting
        // for the write receipt must not fill the bounded POST ring.
        match worker.poll(written.as_deref()) {
            SignalWorkerTurn::Pending | SignalWorkerTurn::PendingPreProof => {}
            SignalWorkerTurn::Observed => {
                written = None;
                observed.fetch_add(1, Ordering::Release);
            }
            SignalWorkerTurn::Failed | SignalWorkerTurn::Retired => return,
        }
    }
}
