// Any order of events. What each output must do is worked out from the list of
// everything that has happened, in every block and in both directions: neither
// a block too early nor one too late. No count is kept between two blocks, and
// the hold gets the input as it is: what counts of it is decided here again.
use super::*;
#[path = "measure_signal_post_order_facts_tests.rs"]
mod order_facts;
use order_facts::{Dice, Floor};

/// Time in samples at 96 kHz.
const SECOND_96: u64 = 96_000;
const RISE_96: u64 = SECOND_96 / 50;

/// One block with sound in it, as it reached a POST.
#[derive(Clone, Copy)]
struct Heard {
    at: usize,
    time: u64,
    playing: bool,
    /// Neither the DAW's own material nor under a command's mute.
    peak: Option<f32>,
    /// What this POST knew as quiet by then.
    limit: f32,
}
#[derive(Clone, Copy, PartialEq, Debug)]
enum Known {
    /// It has a place, and mutes nobody yet.
    Announced,
    Mutes,
    /// Its command is gone and never said how PRE ended.
    Lost,
    PreStopped,
    /// The delay left when its command ended.
    Ended(u64),
    Over,
}
struct Interval {
    owner: usize,
    known: Known,
    since: usize,
    /// What its own POST knew as quiet when it began.
    limit: f32,
    /// A POST that waited is gone and had not waited it out.
    owed: bool,
    /// The step in which it first muted something.
    began: Option<usize>,
}
/// When an output was last not back in full.
#[derive(Clone, Copy, PartialEq)]
enum Level {
    AlwaysFull,
    Dim,
    FullSince(u64),
}
struct Run {
    id: usize,
    created: usize,
    /// Takes that were only announced when it was made.
    announced_then: Vec<usize>,
    post: Post,
    heard: Vec<Heard>,
    floor: Floor,
    /// Whom this output waits for, and the command that mutes it.
    waits: Vec<usize>,
    take: Option<usize>,
    announced: Option<usize>,
    /// The last take that muted here, and what the user saw when pressing.
    last: Option<usize>,
    noted: Vec<usize>,
    /// When a take ended that another one is to follow.
    awaits: Option<u64>,
    told_none: bool,
    may_rise: bool,
    level: Level,
    /// The endpoint's rise of 20 ms, as far as it is left.
    rise: u64,
}
impl Run {
    fn new(id: usize, created: usize, post: Post, waits: Vec<usize>, may_rise: bool) -> Self {
        Self {
            id,
            created,
            announced_then: Vec::new(),
            post,
            heard: Vec::new(),
            floor: Floor::default(),
            waits,
            take: None,
            announced: None,
            last: None,
            noted: Vec::new(),
            awaits: None,
            told_none: false,
            may_rise,
            level: if may_rise {
                Level::Dim
            } else {
                Level::AlwaysFull
            },
            rise: 0,
        }
    }
}

struct World {
    now_ns: u64,
    step: usize,
    runs: Vec<Run>,
    takes: Vec<Interval>,
    ids: usize,
    /// The levels of those that are gone.
    gone: Vec<Level>,
}
impl World {
    fn learn(&mut self, take: usize, known: Known) {
        let step = self.step;
        let take = &mut self.takes[take];
        (take.known, take.since) = (known, step);
    }
    /// Whether this POST has waited for all that `take` still asks for. The
    /// first block after the news is not counted, but a loud one is heard.
    fn waited(&self, i: usize, take: usize) -> bool {
        let take = &self.takes[take];
        if !matches!(take.known, Known::PreStopped | Known::Ended(_)) {
            return false;
        }
        let heard = &self.runs[i].heard;
        let blocks = &heard[heard.partition_point(|h| h.at < take.since)..];
        let Some((_, counted)) = blocks.split_first() else {
            return false;
        };
        let sum = |blocks: &[Heard]| blocks.iter().map(|h| h.time).sum::<u64>();
        match take.known {
            Known::PreStopped => {
                let played = counted.iter().filter(|h| h.playing).map(|h| h.time);
                played.sum::<u64>() >= 4 * SECOND_96
            }
            Known::Ended(rest) => {
                let quiet = |h: &Heard, peak: f32| peak < h.limit || peak < take.limit;
                let loud = blocks
                    .iter()
                    .rposition(|h| h.peak.is_some_and(|peak| !quiet(h, peak)));
                sum(counted) >= rest && loud.is_none_or(|k| sum(&blocks[k + 1..]) >= SECOND_96)
            }
            _ => unreachable!(),
        }
    }
    /// Whether a POST made now has to wait for it, and its place stays taken.
    fn unfinished(&self, take: usize) -> bool {
        let waits = self.runs.iter().any(|run| run.waits.contains(&take));
        let Interval { known, owed, .. } = self.takes[take];
        known != Known::Over && (known == Known::Announced || waits || owed)
    }
    fn create(&mut self) {
        self.ids += 1;
        let waits: Vec<usize> = (0..self.takes.len())
            .filter(|&k| self.unfinished(k))
            .collect();
        let alive = self.runs.iter().map(|run| run.level);
        let lately = alive
            .chain(self.gone.iter().copied())
            .any(|level| match level {
                Level::AlwaysFull => false,
                Level::Dim => true,
                Level::FullSince(t) => self.now_ns - t <= 10_000 * MS,
            });
        let hold = self.runs[0].post.hold.successor_at(self.now_ns);
        let post = Post::new(hold, self.now_ns);
        // A take that has muted nothing yet is no reason to touch the output.
        let muted = |&k: &usize| self.takes[k].began.is_some();
        let may_rise = lately || waits.iter().any(muted);
        let mut run = Run::new(self.ids, self.step, post, waits, may_rise);
        run.announced_then = run.waits.iter().copied().filter(|k| !muted(k)).collect();
        self.runs.push(run);
    }
    fn remove(&mut self, i: usize) {
        let mut run = self.runs.remove(i);
        run.post.now_ns = self.now_ns;
        for take in &run.waits {
            let take = &mut self.takes[*take];
            take.owed |= !matches!(take.known, Known::Announced | Known::Over);
        }
        for take in std::mem::take(&mut run.waits) {
            if self.takes[take].owner == run.id && self.takes[take].known == Known::Mutes {
                self.learn(take, Known::Lost);
            }
        }
        if let Some(take) = run.announced {
            assert_eq!(self.takes[take].known, Known::Announced);
            run.post.give_back(name(take));
            self.learn(take, Known::Over);
        }
        self.gone.push(match run.level {
            Level::Dim => Level::FullSince(self.now_ns),
            level => level,
        });
    }
    /// What this POST is muted by, at this moment.
    fn note(&mut self, i: usize) {
        self.runs[i].post.hold.note_seen();
        let muting =
            |take: &usize| !matches!(self.takes[*take].known, Known::Announced | Known::Over);
        self.runs[i].noted = self.runs[i].waits.iter().copied().filter(muting).collect();
    }
    fn press(&mut self, i: usize) {
        let noted = std::mem::take(&mut self.runs[i].noted);
        assert_eq!(self.runs[i].post.hold.press(), !noted.is_empty());
        for take in noted {
            self.runs[i].waits.retain(|&k| k != take);
            // Another POST still measures there and keeps its own, also once
            // PRE has stopped, as what it sent is still on its way, and while
            // the next take of the same action is to come.
            let own = self.runs[i].last == Some(take);
            let measures = self.runs.iter().any(|run| {
                let awaits = run.awaits.is_some() && !run.told_none;
                run.take == Some(take) || awaits && run.last == Some(take)
            });
            if own || !measures {
                self.learn(take, Known::Over);
            }
        }
    }
    fn announce(&mut self, i: usize) -> bool {
        let taken = (0..self.takes.len()).filter(|&k| self.unfinished(k));
        let room = taken.count() < SLOTS;
        let take = self.takes.len();
        let given = self.runs[i].post.hold.reserve(name(take));
        assert_eq!(given, room, "step {}", self.step);
        if room {
            self.takes.push(Interval {
                owner: self.runs[i].id,
                known: Known::Announced,
                since: self.step,
                limit: 0.0,
                owed: false,
                began: None,
            });
            self.runs[i].announced = Some(take);
        }
        room
    }
    fn prove(&mut self, take: usize) {
        let _ = self.runs[0].post.hold.prove(name(take));
        if matches!(self.takes[take].known, Known::Mutes | Known::Lost) {
            self.learn(take, Known::PreStopped);
        }
    }

    /// What is over at the start of a block. An empty one has no output: there
    /// only the command that a press has ended is told so.
    fn start(&mut self, i: usize, block: &Block) -> u64 {
        if block.frames != 0 {
            self.await_next(i, block);
            self.let_go(i);
        }
        let Some(take) = self.runs[i].take else {
            assert!(!self.runs[i].post.hold.starts_block(block));
            return 0;
        };
        let over = !self.runs[i].waits.contains(&take);
        let named = Block {
            take: name(take),
            ..*block
        };
        let ends = self.runs[i].post.hold.starts_block(&named);
        assert_eq!(ends, over, "step {}", self.step);
        if over {
            self.runs[i].take = None; // its command ends here
        }
        name(take)
    }
    fn let_go(&mut self, i: usize) {
        for take in std::mem::take(&mut self.runs[i].waits) {
            let awaited = self.runs[i].awaits.is_some() && self.runs[i].last == Some(take);
            let over = self.takes[take].known == Known::Over;
            if !over && (awaited || !self.waited(i, take)) {
                self.runs[i].waits.push(take);
            }
        }
    }
    /// Whether the next take of the same action is still to come at the start
    /// of this block.
    fn await_next(&mut self, i: usize, block: &Block) {
        let run = &mut self.runs[i];
        let Some(ended_ns) = run.awaits else { return };
        let late = block.now_ns - ended_ns >= 30_000 * MS;
        let other = block.action != 0 && block.action != ACTION;
        if std::mem::take(&mut run.told_none) || other || late || block.playing {
            run.awaits = None;
        }
    }

    fn block(&mut self, i: usize, dice: &mut Dice) {
        let fast = dice.roll(2) == 0;
        let mut block = facts(self.now_ns);
        block.rate = if fast { 96_000 } else { RATE };
        block.frames = dice.of(&[0, 480, 480, 4_800, 24_000, 96_000]);
        block.playing = dice.roll(2) == 0;
        block.peak = dice.of(&[0.0, 0.0, 0.0, 5.0e-4, 5.0e-4, 1.0, f32::NAN]);
        block.action = dice.of(&[0, ACTION, ACTION, ACTION + 1]);
        block.rising = self.runs[i].rise > 0;
        let of_96 = if fast { 1 } else { 2 };
        let time = u64::from(block.frames) * of_96;
        if self.runs[i].take.is_some() {
            block.action = ACTION; // of the command that is still there
        }
        block.take = self.start(i, &block);
        if block.frames == 0 {
            assert_eq!(self.runs[i].post.hold.observe(&block), Verdict::Pass);
            return;
        }
        // What its command does in this block.
        block.muted = self.runs[i].take.is_some();
        let mut begun = None;
        if self.runs[i].announced.is_some() && dice.roll(2) == 0 {
            let take = self.runs[i].announced.take().unwrap();
            if let Some(old) = self.runs[i].take.replace(take) {
                if self.takes[old].known == Known::Mutes {
                    self.learn(old, Known::Lost);
                }
            }
            self.learn(take, Known::Mutes);
            self.takes[take].began = Some(self.step);
            let run = &mut self.runs[i];
            if !run.waits.contains(&take) {
                run.waits.push(take);
            }
            (run.last, run.awaits, run.told_none) = (Some(take), None, false);
            (block.muted, block.take, block.action) = (true, name(take), ACTION);
            begun = Some(take);
        } else if let Some(take) = self.runs[i].take {
            match dice.roll(6) {
                0 => {
                    block.release = STOPPED | HELD;
                    if self.takes[take].known == Known::Mutes {
                        self.learn(take, Known::PreStopped);
                    }
                }
                1 => {
                    let rest = dice.of(&[0_i64, 480, 24_000, 192_000]);
                    let follows = dice.roll(2) == 0;
                    block.release = release_word(rest, follows);
                    self.learn(take, Known::Ended(rest as u64 * of_96));
                    self.runs[i].take = None;
                    self.runs[i].awaits = follows.then_some(self.now_ns);
                }
                _ => {}
            }
        }
        let shut = self.runs[i]
            .waits
            .iter()
            .any(|&k| self.takes[k].known != Known::Announced);
        // Its first block: it may take the place of one that was muted since, by
        // a take that was already prepared.
        let run = &self.runs[i];
        let since = |&k: &usize| self.takes[k].began.is_some_and(|step| step > run.created);
        let since = run.heard.is_empty() && run.announced_then.iter().any(since);
        let first = std::mem::take(&mut self.runs[i].may_rise) || since;
        let expected = match (block.muted, shut) {
            (false, true) => Verdict::Clear,
            (false, false) if first => Verdict::Rise,
            _ => Verdict::Pass,
        };
        let run = &mut self.runs[i];
        assert_eq!(
            run.post.hold.observe(&block),
            expected,
            "step {}",
            self.step
        );
        // What reached the speakers: 20 ms of rise after the last silence.
        let silent = block.muted || shut;
        if silent || first {
            run.rise = RISE_96;
            run.level = Level::Dim;
        } else if run.rise == 0 && run.level == Level::Dim {
            run.level = Level::FullSince(self.now_ns);
        }
        run.rise = if silent {
            run.rise
        } else {
            run.rise.saturating_sub(time)
        };
        run.floor.hear(&block, silent);
        let limit = run.floor.limit();
        if let Some(take) = begun {
            self.takes[take].limit = limit;
        }
        let peak = (!block.playing && !block.muted).then_some(block.peak);
        let (at, playing) = (self.step, block.playing);
        run.heard.push(Heard {
            at,
            time,
            playing,
            peak,
            limit,
        });
        self.now_ns += time * 1_000_000_000 / SECOND_96;
    }
}
const ACTION: u64 = 7;
fn name(take: usize) -> u64 {
    100 + take as u64
}

/// `busy` makes many takes and few presses, until no place is left.
fn any_order(seed: u64, steps: usize, busy: bool) -> bool {
    let mut dice = Dice(seed.wrapping_mul(0x9e37_79b9_7f4a_7c15));
    let first = Post::new(KirinPostHold::alone(), 1_000_000_000);
    let mut world = World {
        now_ns: first.now_ns,
        step: 0,
        runs: vec![Run::new(0, 0, first, Vec::new(), false)],
        takes: Vec::new(),
        ids: 0,
        gone: Vec::new(),
    };
    let mut full = false;
    for step in 1..=steps {
        world.step = step;
        let i = dice.roll(world.runs.len() as u64) as usize;
        match dice.roll(18) {
            0 if world.runs.len() < 5 => world.create(),
            1 if world.runs.len() > 1 => world.remove(i),
            2 if !busy || dice.roll(300) == 0 => {
                world.note(i);
                world.press(i);
            }
            3 if !world.takes.is_empty() && (!busy || dice.roll(20) == 0) => {
                let take = dice.roll(world.takes.len() as u64) as usize;
                world.prove(take);
            }
            4 if world.runs[i].announced.is_some() => {
                let take = world.runs[i].announced.take().unwrap();
                world.runs[i].post.give_back(name(take));
                world.learn(take, Known::Over);
            }
            4..=6 if world.runs[i].announced.is_none() => full |= !world.announce(i),
            7 => world.now_ns += dice.of(&[1, 9_000, 60_000]) * MS,
            // Seen now, pressed when other things have happened.
            8 => world.note(i),
            9 if !busy => world.press(i),
            10 => {
                world.runs[i].post.hold.end_bridge();
                world.runs[i].told_none = true;
            }
            _ => world.block(i, &mut dice),
        }
    }
    // Whatever was left closed: once every PRE is proven stopped, each POST
    // that plays passes after the block with the news and 4 s.
    for take in 0..world.takes.len() {
        world.prove(take);
    }
    for run in &mut world.runs {
        run.post.now_ns = world.now_ns;
        assert!(run.post.plays_until_open(402).is_some());
        assert!((0..400).all(|_| run.post.play() == Verdict::Pass));
    }
    full
}

#[test]
fn no_order_of_events_opens_early_or_late() {
    for seed in 1..=6_000 {
        let run = std::panic::catch_unwind(|| any_order(seed, 160, false));
        assert!(run.is_ok(), "seed {seed}");
    }
}

#[test]
fn no_order_of_events_loses_an_interval_when_all_places_are_taken() {
    let full = (1..=60)
        .filter(|&seed| {
            let run = std::panic::catch_unwind(|| any_order(seed, 4_000, true));
            run.unwrap_or_else(|_| panic!("seed {seed}"))
        })
        .count();
    assert!(full > 20, "{full}"); // the refusal was really met
}
