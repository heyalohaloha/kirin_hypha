//! What a PRE hands to its POST: the snapshot and the two short histories, ten times a second.
//!
//! These were files that the PRE replaced and the POST opened again and again. Now each has a
//! slot in one open file per module. The PRE's own thread writes its slots, so nothing is
//! later than it was, and the files remain for anything that reads those (see the callers).
use super::{
    layout::{after, get_frame, get_u32, put_frame, put_u32, FRAME, HEAD, VERSION},
    store::{is_name, read_at, Store, DIRECTORY},
};
use std::{
    collections::{hash_map::Entry, HashMap},
    fs::File,
    path::{Path, PathBuf},
    sync::{Arc, Mutex, MutexGuard, OnceLock, Weak},
    time::{Duration, Instant},
};
use uuid::Uuid;

const MAGIC: [u8; 4] = *b"KHP1";
const SUFFIX: &str = "peer";
const FIRST: usize = 4096;
/// One body of up to 64 KB, the limit of the history files, with its head.
const STRIDE: usize = 68 * 1024;
const IDENTITY: usize = 64;
const MAX_BODY: usize = STRIDE - IDENTITY - FRAME;
const MAX_SLOTS: usize = 1024;
const MAX_FILES: usize = 64;
const LIST_PERIOD: Duration = Duration::from_secs(1);
const SEARCH_PERIOD: Duration = Duration::from_millis(250);
/// A read can meet a write. The writer needs microseconds, so ask again at once.
const TRIES: usize = 4;

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub(crate) enum Kind {
    Snapshot = 1,
    History = 2,
    Levels = 3,
}

type Key = (Kind, Uuid, Uuid);

/// `<root>/<group>/<instance>/<any file>`, with both folders plain identities.
fn key(file: &Path, kind: Kind) -> Option<(&Path, Key)> {
    let id = |path: &Path| Uuid::parse_str(path.file_name()?.to_str()?).ok();
    let instance = file.parent()?;
    let group = instance.parent()?;
    Some((group.parent()?, (kind, id(group)?, id(instance)?)))
}

fn hold<T>(lock: &Mutex<T>) -> MutexGuard<'_, T> {
    lock.lock().unwrap_or_else(|poisoned| poisoned.into_inner())
}

fn identity(kind: u32, generation: u32, (_, group, instance): Key) -> [u8; IDENTITY] {
    let mut out = [0; IDENTITY];
    put_u32(&mut out, 0, kind);
    put_u32(&mut out, 4, generation);
    out[16..32].copy_from_slice(group.as_bytes());
    out[32..48].copy_from_slice(instance.as_bytes());
    out
}

struct Shelf {
    store: Store,
    /// Used, and the generation of the last holder.
    slots: Mutex<Vec<(bool, u32)>>,
}

impl Shelf {
    fn open(root: &Path) -> Option<Self> {
        let store = Store::create(root, SUFFIX, FIRST as u64)?;
        let mut head = [0; HEAD];
        head[..4].copy_from_slice(&MAGIC);
        put_u32(&mut head, 4, VERSION);
        put_u32(&mut head, 8, STRIDE as u32);
        store.write(0, &head).then_some(Self {
            store,
            slots: Mutex::default(),
        })
    }

    fn sit(&self, key: Key) -> Option<(usize, u32)> {
        let mut slots = hold(&self.slots);
        let slot = match slots.iter().position(|(used, _)| !used) {
            Some(slot) => slot,
            None if slots.len() < MAX_SLOTS => {
                slots.push((false, 0));
                slots.len() - 1
            }
            None => return None,
        };
        let generation = after(slots[slot].1);
        let ready = self
            .store
            .write(at(slot), &identity(key.0 as u32, generation, key))
            && self.store.write(12, &(slots.len() as u32).to_le_bytes());
        ready.then(|| {
            slots[slot] = (true, generation);
            (slot, generation)
        })
    }
}

const fn at(slot: usize) -> usize {
    FIRST + slot * STRIDE
}

type Open = Mutex<Vec<(PathBuf, Weak<Shelf>)>>;
static OPEN: Open = Mutex::new(Vec::new());

fn shelf(root: &Path) -> Option<Arc<Shelf>> {
    let mut open = hold(&OPEN);
    open.retain(|(_, shelf)| shelf.strong_count() != 0);
    let found = open
        .iter()
        .filter(|(at, _)| at == root)
        .find_map(|(_, shelf)| shelf.upgrade());
    if found.is_some() {
        return found;
    }
    let made = Arc::new(Shelf::open(root)?);
    open.push((root.to_owned(), Arc::downgrade(&made)));
    Some(made)
}

struct Held {
    shelf: Arc<Shelf>,
    key: Key,
    slot: usize,
    generation: u32,
    number: u32,
}

impl Drop for Held {
    fn drop(&mut self) {
        let mut slots = hold(&self.shelf.slots);
        self.shelf
            .store
            .write(at(self.slot), &identity(0, self.generation, self.key));
        slots[self.slot].0 = false;
    }
}

/// The slot of one instance and one kind, taken when the first body comes.
#[derive(Default)]
pub(crate) struct Slot {
    file: Option<PathBuf>,
    held: Option<Held>,
    frame: Vec<u8>,
}

impl Slot {
    /// Hand `body`, which `file` would hold, to the POST. False: only the file can carry it.
    pub(crate) fn put(&mut self, file: &Path, kind: Kind, body: &[u8]) -> bool {
        if self.file.as_deref() != Some(file) {
            self.held = None;
            self.file = Some(file.to_owned());
            self.held = key(file, kind).and_then(|(root, key)| {
                let shelf = shelf(root)?;
                let (slot, generation) = shelf.sit(key)?;
                Some(Held {
                    shelf,
                    key,
                    slot,
                    generation,
                    number: 0,
                })
            });
        }
        let Some(held) = self.held.as_mut() else {
            return false;
        };
        let number = after(held.number);
        self.frame.clear();
        self.frame.resize(FRAME, 0);
        let fits = body.len() <= MAX_BODY;
        if fits {
            self.frame.resize(FRAME + body.len(), 0);
            put_frame(&mut self.frame, number, held.generation, body);
        }
        // One that does not fit leaves an empty frame: the reader must not keep the old one.
        let sent = held
            .shelf
            .store
            .write(at(held.slot) + IDENTITY, &self.frame);
        held.number = number;
        sent && fits
    }
}

/// How long the file may stay behind the slot. It is there for readers that know no slot.
const FILE_PERIOD: Duration = Duration::from_secs(1);

/// A body that changes ten times a second: at once in the slot, once a second in its file.
#[derive(Default)]
pub(crate) struct Relay {
    slot: Slot,
    filed: Option<Instant>,
    behind: Option<(PathBuf, Vec<u8>)>,
}

impl Relay {
    /// Gives the body back when only the file can carry it.
    pub(crate) fn send(
        &mut self,
        file: &Path,
        kind: Kind,
        body: Vec<u8>,
        now: Instant,
    ) -> Result<(), Vec<u8>> {
        if !self.slot.put(file, kind, &body) {
            self.behind = None;
            return Err(body);
        }
        self.behind = Some((file.to_owned(), body));
        self.settle(now);
        Ok(())
    }

    /// Bring the file up to date when its second is over, also after the last change.
    pub(crate) fn settle(&mut self, now: Instant) {
        let due = self
            .filed
            .is_none_or(|at| now.saturating_duration_since(at) >= FILE_PERIOD);
        if let Some((file, body)) = self.behind.take_if(|_| due) {
            self.filed = Some(now);
            let _ = crate::atomic_file::write_bytes_atomic(&file, &body);
        }
    }
}

struct Found {
    file: Arc<File>,
    path: PathBuf,
    slot: usize,
}

#[derive(Default)]
struct Shelves {
    listed: Option<Instant>,
    searched: Option<Instant>,
    open: HashMap<PathBuf, Arc<File>>,
    found: HashMap<Key, Found>,
}

fn stride_is_known(file: &File) -> bool {
    let mut head = [0; HEAD];
    read_at(file, &mut head, 0).is_ok_and(|read| read == HEAD)
        && head[..4] == MAGIC
        && get_u32(&head, 4) == Some(VERSION)
        && get_u32(&head, 8) == Some(STRIDE as u32)
}

impl Shelves {
    fn list(&mut self, root: &Path, now: Instant) {
        self.listed = Some(now);
        let mut here = Vec::new();
        if let Ok(entries) = std::fs::read_dir(root.join(DIRECTORY)) {
            let plain = |e: &std::fs::DirEntry| {
                e.file_type().is_ok_and(|kind| kind.is_file())
                    && e.file_name().to_str().is_some_and(|n| is_name(n, SUFFIX))
            };
            here.extend(entries.flatten().filter(plain).take(MAX_FILES));
        }
        let here: Vec<_> = here.into_iter().map(|e| e.path()).collect();
        // A handle outlives the name of its file. What is no longer listed has no writer.
        self.open.retain(|path, _| here.contains(path));
        let open = &self.open;
        self.found.retain(|_, found| open.contains_key(&found.path));
        for path in here {
            if let Entry::Vacant(place) = self.open.entry(path) {
                let file = File::open(place.key()).ok().filter(stride_is_known);
                file.map(|file| place.insert(Arc::new(file)));
            }
        }
    }

    /// Two places with the same identity decide nothing: the ordinary file does.
    fn search(&mut self, key: Key, now: Instant) {
        self.searched = Some(now);
        self.found.remove(&key);
        let mut places = Vec::new();
        for (path, file) in &self.open {
            let mut top = [0; 4];
            if !read_at(file, &mut top, 12).is_ok_and(|read| read == 4) {
                continue;
            }
            for slot in 0..(u32::from_le_bytes(top) as usize).min(MAX_SLOTS) {
                if names(file, slot, key).is_some() {
                    places.push(Found {
                        file: Arc::clone(file),
                        path: path.clone(),
                        slot,
                    });
                }
            }
        }
        if places.len() == 1 {
            self.found.extend(places.pop().map(|place| (key, place)));
        }
    }
}

/// The generation of `slot`, when it belongs to `key`.
fn names(file: &File, slot: usize, key: Key) -> Option<u32> {
    let mut head = [0; IDENTITY];
    let read = read_at(file, &mut head, at(slot) as u64).ok()?;
    let generation = get_u32(&head, 4)?;
    (read == IDENTITY && head == identity(key.0 as u32, generation, key)).then_some(generation)
}

fn body(file: &File, slot: usize, key: Key) -> Option<Vec<u8>> {
    let start = (at(slot) + IDENTITY) as u64;
    for _ in 0..TRIES {
        let generation = names(file, slot, key)?;
        let mut frame = vec![0; FRAME];
        if read_at(file, &mut frame, start).ok()? != FRAME {
            return None;
        }
        let (number, bytes) = (get_u32(&frame, 0)?, get_u32(&frame, 4)? as usize);
        if number == 0 {
            return None;
        }
        if bytes <= MAX_BODY {
            frame.resize(FRAME + bytes, 0);
            let read = read_at(file, &mut frame[FRAME..], start + FRAME as u64).ok()?;
            if read == bytes {
                if let Some(body) = get_frame(&frame, number, generation) {
                    return Some(body.to_vec());
                }
            }
        }
        std::thread::yield_now();
    }
    None
}

fn shelves() -> &'static Mutex<HashMap<PathBuf, Shelves>> {
    static SHELVES: OnceLock<Mutex<HashMap<PathBuf, Shelves>>> = OnceLock::new();
    SHELVES.get_or_init(Mutex::default)
}

/// The newest body the owner of `file` handed over, or `None`: the caller then reads the file.
pub(crate) fn read(file: &Path, kind: Kind) -> Option<Vec<u8>> {
    let (root, key) = key(file, kind)?;
    let now = Instant::now();
    let passed = |at: Option<Instant>, period| {
        at.is_none_or(|at| now.saturating_duration_since(at) >= period)
    };
    let (handle, slot) = {
        let mut table = hold(shelves());
        if table.len() > 8 && !table.contains_key(root) {
            table.clear();
        }
        let shelves = table.entry(root.to_owned()).or_default();
        if passed(shelves.listed, LIST_PERIOD) {
            shelves.list(root, now);
        }
        let known = |s: &Shelves| {
            let found = s.found.get(&key)?;
            names(&found.file, found.slot, key).map(|_| (Arc::clone(&found.file), found.slot))
        };
        match known(shelves) {
            Some(found) => found,
            None if passed(shelves.searched, SEARCH_PERIOD) => {
                shelves.search(key, now);
                known(shelves)?
            }
            None => return None,
        }
    };
    body(&handle, slot, key).filter(|body| !body.is_empty())
}

/// The text a PRE's `pre.json` holds, as new as the PRE's last tick.
pub(crate) fn pre_text(pre_json: &Path) -> Option<String> {
    String::from_utf8(read(pre_json, Kind::Snapshot)?).ok()
}

/// The same from its open slot, else from its file within the pairing budget.
pub(crate) fn latest_pre(pre_json: &Path) -> Option<String> {
    pre_text(pre_json).or_else(|| crate::pair_commit_budget::read_text(pre_json).ok())
}

#[cfg(test)]
#[path = "peer_tests.rs"]
mod tests;
