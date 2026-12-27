//! One file for all instances of this module in this process.
//!
//! Instances hand their bytes to a `Seat`; one thread copies them into the file with
//! positioned writes on a handle that stays open. No audio thread ever reaches this code.
use super::{
    layout::{
        after, put_frame, put_u32, put_u64, Entry, Place, Shape, ENTRY, FRAME, HEAD, SLOTS,
        SMALL_AT, VERSION, WATCH, WATCH_SUFFIX,
    },
    store::Store,
    want::{self, Detail, Want},
};
use std::{
    path::{Path, PathBuf},
    sync::{
        atomic::{AtomicBool, Ordering::SeqCst},
        Arc, Condvar, Mutex, MutexGuard, Weak,
    },
    thread::{self, JoinHandle},
    time::{Duration, Instant, SystemTime},
};
use uuid::Uuid;

/// Needles while somebody looks: 45 to 50 new values a second, as each instance wrote before.
const NEEDLE_PERIOD: Duration = Duration::from_millis(20);
const QUIET_PERIOD: Duration = Duration::from_millis(100);

/// What an instance has to say about its needle in this lap.
pub(crate) enum Needle {
    /// Nothing newer, and the last value still stands.
    Same,
    Value(Vec<u8>),
    /// Stopped, bypassed or otherwise closed: readers drop the needle now.
    Closed,
}

/// Read by the bus thread only. Must not wait for anything, and must not own a `Seat`: the
/// thread may be the one that drops it.
pub(crate) trait NeedleSource: Send + Sync {
    fn needle(&self, now: Instant, wall: SystemTime) -> Needle;
}

struct State {
    /// Head, index and small slots, byte for byte as in the file.
    image: Vec<u8>,
    entries: Vec<Entry>,
    /// Framed large bodies that are not in the file yet.
    large: Vec<Option<Vec<u8>>>,
    /// Goes on when a snapshot is withdrawn, so that a number never comes back.
    counted: Vec<u32>,
    small_changed: bool,
    index_changed: bool,
    closing: bool,
}

impl State {
    fn new(shape: Shape, started_ms: u64) -> Self {
        let mut image = vec![0; shape.large_at()];
        image[..4].copy_from_slice(&shape.magic);
        put_u32(&mut image, 4, VERSION);
        put_u32(&mut image, 8, SLOTS as u32);
        put_u32(&mut image, 12, ENTRY as u32);
        put_u32(&mut image, 16, HEAD as u32);
        put_u32(&mut image, 20, shape.small as u32);
        put_u32(&mut image, 24, SMALL_AT as u32);
        put_u32(&mut image, 28, shape.large as u32);
        put_u32(&mut image, 32, shape.large_at() as u32);
        put_u64(&mut image, 40, started_ms);
        put_u32(&mut image, 56, std::process::id());
        Self {
            image,
            entries: vec![Entry::default(); SLOTS],
            large: (0..SLOTS).map(|_| None).collect(),
            counted: vec![0; SLOTS],
            small_changed: false,
            index_changed: true,
            closing: false,
        }
    }

    fn top(&self) -> usize {
        self.entries
            .iter()
            .rposition(|e| e.used)
            .map_or(0, |i| i + 1)
    }

    fn store_entry(&mut self, slot: usize) {
        self.entries[slot].put(&mut self.image, slot);
        self.index_changed = true;
    }

    fn sit(&mut self, place: Place) -> Option<(usize, u32)> {
        let slot = self.entries.iter().position(|e| !e.used)?;
        let generation = after(self.entries[slot].generation);
        self.entries[slot] = Entry {
            used: true,
            role: place.role as u8,
            generation,
            small: 0,
            large: 0,
            owner: *place.owner.as_bytes(),
            group: *place.group.as_bytes(),
            instance: *place.instance.as_bytes(),
        };
        self.large[slot] = None;
        self.store_entry(slot);
        Some((slot, generation))
    }

    fn leave(&mut self, slot: usize) {
        self.entries[slot].used = false;
        self.entries[slot].small = 0;
        self.entries[slot].large = 0;
        self.large[slot] = None;
        self.store_entry(slot);
    }

    /// False when the body does not fit its slot: nothing changes, the caller keeps its file.
    fn small(&mut self, shape: Shape, slot: usize, body: &[u8]) -> bool {
        if body.len() + FRAME > shape.small {
            return false;
        }
        let entry = &mut self.entries[slot];
        entry.small = after(entry.small);
        let (number, generation) = (entry.small, entry.generation);
        let at = SMALL_AT + slot * shape.small;
        put_frame(
            &mut self.image[at..at + shape.small],
            number,
            generation,
            body,
        );
        self.store_entry(slot);
        self.small_changed = true;
        true
    }

    fn large(&mut self, shape: Shape, slot: usize, body: &[u8]) -> bool {
        if body.len() + FRAME > shape.large {
            return false;
        }
        self.counted[slot] = after(self.counted[slot]);
        let entry = &mut self.entries[slot];
        entry.large = self.counted[slot];
        let mut frame = vec![0; FRAME + body.len()];
        put_frame(&mut frame, entry.large, entry.generation, body);
        self.large[slot] = Some(frame);
        self.store_entry(slot);
        true
    }
}

/// Slot, generation, owner and the instance that knows the needle.
type Source = (usize, u32, Uuid, Weak<dyn NeedleSource>);

struct Shared {
    shape: Shape,
    root: PathBuf,
    state: Mutex<State>,
    wake: Condvar,
    sources: Mutex<Vec<Source>>,
    want: Mutex<Arc<Want>>,
}

fn hold<T>(lock: &Mutex<T>) -> MutexGuard<'_, T> {
    lock.lock().unwrap_or_else(|poisoned| poisoned.into_inner())
}

impl Shared {
    fn want(&self) -> Arc<Want> {
        Arc::clone(&hold(&self.want))
    }

    /// True when the answer changed.
    fn look(&self) -> bool {
        let seen = want::look(&self.root, SystemTime::now());
        let mut want = hold(&self.want);
        if **want == seen {
            return false;
        }
        let ended = want.snapshots() && !seen.snapshots();
        *want = Arc::new(seen);
        drop(want);
        if ended {
            // Nobody refreshes these now. The next reader starts with none, not with old ones.
            let mut state = hold(&self.state);
            for slot in 0..state.top() {
                if state.entries[slot].large != 0 {
                    state.entries[slot].large = 0;
                    state.large[slot] = None;
                    state.store_entry(slot);
                }
            }
        }
        true
    }

    /// Needles of the instances somebody takes from here. The others are withdrawn once.
    fn collect(&self, want: &Want) {
        let mut sources = hold(&self.sources);
        sources.retain(|(_, _, _, source)| source.strong_count() != 0);
        if sources.is_empty() {
            return;
        }
        let (now, wall) = (Instant::now(), SystemTime::now());
        let said: Vec<_> = sources
            .iter()
            .map(|(slot, generation, owner, source)| {
                let needle = match source.upgrade() {
                    Some(source) if want.needle(owner) => source.needle(now, wall),
                    _ => Needle::Closed,
                };
                (*slot, *generation, needle)
            })
            .collect();
        drop(sources);
        let mut state = hold(&self.state);
        for (slot, generation, needle) in said {
            let entry = state.entries[slot];
            if !entry.used || entry.generation != generation {
                continue;
            }
            match needle {
                Needle::Same => {}
                Needle::Value(body) => {
                    state.small(self.shape, slot, &body);
                }
                // An empty body is the withdrawn needle. Say it once.
                Needle::Closed if small_length(&state.image, self.shape, slot) != 0 => {
                    state.small(self.shape, slot, &[]);
                }
                Needle::Closed => {}
            }
        }
    }

    fn flush(&self, store: &Store, staged: &mut Vec<u8>, wall: SystemTime) {
        let mut state = hold(&self.state);
        let large: Vec<_> = state
            .large
            .iter_mut()
            .enumerate()
            .filter_map(|(slot, body)| body.take().map(|body| (slot, body)))
            .collect();
        let top = state.top();
        put_u32(&mut state.image, 36, top as u32);
        let now_ms = crate::watch_link::unix_ms(wall).unwrap_or(0);
        put_u64(&mut state.image, 48, now_ms);
        let end = if state.small_changed {
            SMALL_AT + top * self.shape.small
        } else if state.index_changed {
            // The whole index: a place that was left above the new top says so as well.
            SMALL_AT
        } else {
            HEAD
        };
        state.small_changed = false;
        state.index_changed = false;
        staged.clear();
        staged.extend_from_slice(&state.image[..end]);
        drop(state);
        // Bodies first: an index that names a body not yet written would cost one read.
        for (slot, frame) in large {
            store.write(self.shape.large_at() + slot * self.shape.large, &frame);
        }
        store.write(0, staged);
    }
}

fn small_length(image: &[u8], shape: Shape, slot: usize) -> u32 {
    super::layout::get_u32(image, SMALL_AT + slot * shape.small + 4).unwrap_or(0)
}

fn run(shared: Arc<Shared>, store: Store) {
    let mut staged = Vec::with_capacity(shared.shape.large_at());
    let mut looked: Option<Instant> = None;
    loop {
        let lap = Instant::now();
        let period = if shared.want().anyone() {
            want::LOOK_PERIOD
        } else {
            want::IDLE_LOOK_PERIOD
        };
        if looked.is_none_or(|at| lap.duration_since(at) >= period) {
            looked = Some(lap);
            shared.look();
        }
        let want = shared.want();
        let needles = want.needles();
        shared.collect(&want);
        shared.flush(&store, &mut staged, SystemTime::now());
        if needles {
            // `sleep` is precise on Windows, a timed wait there rounds up to 15.6 ms steps.
            thread::sleep(
                NEEDLE_PERIOD
                    .saturating_sub(lap.elapsed())
                    .max(Duration::from_millis(1)),
            );
            if hold(&shared.state).closing {
                return;
            }
        } else {
            let state = hold(&shared.state);
            let (state, _) = shared
                .wake
                .wait_timeout_while(state, QUIET_PERIOD.saturating_sub(lap.elapsed()), |s| {
                    !s.closing
                })
                .unwrap_or_else(|poisoned| poisoned.into_inner());
            if state.closing {
                return;
            }
        }
    }
}

/// The open file and its thread. Ends with the last seat.
struct Bus {
    shared: Arc<Shared>,
    worker: Option<JoinHandle<()>>,
    #[cfg(test)]
    path: PathBuf,
}

impl Bus {
    fn open(root: &Path) -> Option<Self> {
        let started = SystemTime::now();
        let store = Store::create(root, WATCH_SUFFIX, WATCH.bytes() as u64)?;
        #[cfg(test)]
        let path = store.path().to_owned();
        let shared = Arc::new(Shared {
            shape: WATCH,
            root: root.to_owned(),
            state: Mutex::new(State::new(
                WATCH,
                crate::watch_link::unix_ms(started).unwrap_or(0),
            )),
            wake: Condvar::new(),
            sources: Mutex::default(),
            want: Mutex::default(),
        });
        // The first tick of the first instance already knows whether somebody looks.
        shared.look();
        let running = Arc::clone(&shared);
        let worker = thread::Builder::new()
            .name("hypha-watch-bus".into())
            .spawn(move || run(running, store))
            .ok()?;
        Some(Self {
            shared,
            worker: Some(worker),
            #[cfg(test)]
            path,
        })
    }
}

impl Drop for Bus {
    fn drop(&mut self) {
        hold(&self.shared.state).closing = true;
        self.shared.wake.notify_all();
        if let Some(worker) = self.worker.take() {
            // The thread closes and removes the file. It never owns a seat, so it never joins
            // itself here.
            let _ = worker.join();
        }
    }
}

static OPEN: Mutex<Vec<(PathBuf, Weak<Bus>)>> = Mutex::new(Vec::new());

/// The bus of `root` in this module, opened by the first seat.
fn bus(root: &Path) -> Option<Arc<Bus>> {
    let mut open = hold(&OPEN);
    open.retain(|(_, bus)| bus.strong_count() != 0);
    if let Some(found) = open
        .iter()
        .filter(|(at, _)| at == root)
        .find_map(|(_, bus)| bus.upgrade())
    {
        return Some(found);
    }
    let made = Arc::new(Bus::open(root)?);
    open.push((root.to_owned(), Arc::downgrade(&made)));
    Some(made)
}

/// How an instance hands out its needle now.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum NeedleRoute {
    /// Nobody shows Hypha: no needle, no curve, no points.
    Quiet,
    /// The bus thread takes it from the instance.
    Bus,
    /// A reader that only knows the older file of each instance.
    File,
}

/// What readers want from one instance. Cheap to clone, never keeps the bus open.
#[derive(Clone)]
pub(crate) struct Demand {
    shared: Arc<Shared>,
    owner: Uuid,
}

impl Demand {
    pub(crate) fn needle(&self) -> NeedleRoute {
        let want = self.shared.want();
        if want.needle_file() {
            NeedleRoute::File
        } else if want.anyone() {
            NeedleRoute::Bus
        } else {
            NeedleRoute::Quiet
        }
    }

    /// This instance's own needle is among those the reader shows.
    pub(crate) fn needle_wanted(&self) -> bool {
        self.shared.want().needle(&self.owner)
    }

    pub(crate) fn snapshot(&self) -> Option<Detail> {
        self.shared.want().snapshot(&self.owner)
    }

    /// Instances of this module that have a place now.
    pub(crate) fn seated(&self) -> usize {
        let state = hold(&self.shared.state);
        state.entries.iter().filter(|e| e.used).count()
    }
}

/// One instance's place in the file. Dropping it empties the place, and no needle of the
/// instance is being read after that.
pub(crate) struct Seat {
    bus: Arc<Bus>,
    slot: usize,
    generation: u32,
    owner: Uuid,
    bound: AtomicBool,
}

impl Seat {
    pub(super) fn take(root: &Path, place: Place) -> Option<Self> {
        let bus = bus(root)?;
        let (slot, generation) = hold(&bus.shared.state).sit(place)?;
        Some(Self {
            bus,
            slot,
            generation,
            owner: place.owner,
            bound: AtomicBool::new(false),
        })
    }

    /// The snapshot text. False when it does not fit; the caller then keeps to its file.
    pub(crate) fn snapshot(&self, text: &[u8]) -> bool {
        hold(&self.bus.shared.state).large(self.bus.shared.shape, self.slot, text)
    }

    /// The first call names the instance's needle for as long as this seat exists.
    pub(crate) fn needles_from(&self, source: &Arc<dyn NeedleSource>) {
        if !self.bound.swap(true, SeqCst) {
            let source = Arc::downgrade(source);
            hold(&self.bus.shared.sources).push((self.slot, self.generation, self.owner, source));
        }
    }

    pub(crate) fn demand(&self) -> Demand {
        Demand {
            shared: Arc::clone(&self.bus.shared),
            owner: self.owner,
        }
    }

    #[cfg(test)]
    pub(crate) fn path(&self) -> &Path {
        &self.bus.path
    }

    /// Look at the marks now instead of at the next period.
    #[cfg(test)]
    pub(crate) fn look(&self) {
        self.bus.shared.look();
    }
}

impl Drop for Seat {
    fn drop(&mut self) {
        // Waits for a needle being read right now: nothing of the instance is used after this.
        hold(&self.bus.shared.sources).retain(|(slot, generation, _, _)| {
            (*slot, *generation) != (self.slot, self.generation)
        });
        hold(&self.bus.shared.state).leave(self.slot);
    }
}
