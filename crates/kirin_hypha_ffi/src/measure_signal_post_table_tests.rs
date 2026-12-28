// The written rules, computed row by row by someone who has not seen this code.
// The table is not kept in the repository: HYPHA_HOLD_ORACLE names it.
use super::*;
use std::collections::{BTreeMap, HashMap};

/// Rows whose own answer is compared, and rows that only change the state: what
/// those do is seen in the blocks after them.
#[derive(Default, Debug, PartialEq)]
struct Rows {
    blocks: u32,
    reservations: u32,
    presses: u32,
    changes: u32,
}

#[test]
#[ignore = "needs the table named by HYPHA_HOLD_ORACLE"]
fn the_independent_table_agrees_in_every_block() {
    let path = std::env::var("HYPHA_HOLD_ORACLE").expect("HYPHA_HOLD_ORACLE");
    let text = std::fs::read_to_string(path).unwrap();
    let mut rows = Rows::default();
    let mut verdicts: BTreeMap<String, u32> = BTreeMap::new();
    let mut trial = String::new();
    let mut origin = owner();
    let mut posts: HashMap<usize, Post> = HashMap::new();
    let (mut reserved, mut begun) = (HashMap::new(), HashMap::new());
    let (mut total, mut wrong) = (0, Vec::new());
    for line in text.lines().skip(1) {
        total += 1;
        let f: Vec<&str> = line.split('\t').collect();
        if f[0] != trial {
            trial = f[0].to_string();
            origin = owner();
            posts = HashMap::new();
            (reserved, begun) = (HashMap::new(), HashMap::new());
        }
        let n = |i: usize| f[i].parse::<i64>().unwrap();
        let (p, take) = (n(3) as usize, n(10) as u64);
        origin.now_ns = n(11) as u64 + 1;
        for post in posts.values_mut() {
            post.now_ns = origin.now_ns;
        }
        let seen = match f[2] {
            "reserve" if origin.hold.reserve(take) => {
                reserved.insert(take, origin.hold.guard.reserved(take).unwrap());
                "ok"
            }
            "reserve" => "refused",
            "press" => {
                posts[&p].hold.note_seen();
                match posts[&p].hold.press() {
                    _ if f[13] == "control" => "control", // seen in the blocks after it
                    true => "opened",
                    false => "nothing",
                }
            }
            "block" => {
                let mut block = facts(origin.now_ns);
                (block.frames, block.rate) = (n(4) as u32, n(5) as u32);
                block.playing = n(6) != 0;
                block.peak = if n(7) != 0 { 0.0 } else { 1.0 };
                block.muted = n(8) != 0;
                (block.take, block.action) = (take, take);
                block.release = if n(14) != 0 { STOPPED } else { 0 };
                if n(9) >= 0 {
                    block.release |= release_word(n(9), n(12) != 0);
                }
                block.rising = n(15) != 0;
                let post = &posts[&p];
                let verdict = match reserved.contains_key(&take) {
                    true => post.hold.observe(&block),
                    false => post.hold.callback(&block),
                };
                if post.hold.take.load(Ordering::Relaxed) == take {
                    let place = post.hold.place.load(Ordering::Relaxed);
                    let serial = post.hold.current.load(Ordering::Relaxed);
                    begun.entry(take).or_insert((place, serial));
                }
                match verdict {
                    // No output, whatever its command says.
                    Verdict::Pass if block.frames == 0 => "pass",
                    // What its command clears is not cleared a second time.
                    Verdict::Pass if block.muted => "clear",
                    Verdict::Pass => "pass",
                    Verdict::Clear if !block.muted => "clear",
                    Verdict::Rise if !block.muted => "rise",
                    _ => "twice",
                }
            }
            change => {
                match change {
                    "create" => drop(posts.insert(p, origin.next())),
                    "drop" => drop(posts.remove(&p)),
                    "prove" => drop(origin.hold.prove(take)),
                    "no-next" => posts[&p].hold.end_bridge(),
                    // As the end of the take's `Reservation`.
                    "owner-gone" => {
                        if let Some(&(place, serial)) = begun.get(&take) {
                            drop(Reservation {
                                guard: Arc::clone(&origin.hold.guard),
                                place,
                                serial,
                            });
                        }
                    }
                    "give-back" => {
                        // Refused before: it holds nothing to give back.
                        if let Some(&(place, serial)) = reserved.get(&take) {
                            origin.hold.guard.give_back(place, serial);
                        }
                    }
                    other => panic!("{other}"),
                }
                "control"
            }
        };
        *match f[2] {
            "block" => &mut rows.blocks,
            "reserve" => &mut rows.reservations,
            "press" => &mut rows.presses,
            _ => &mut rows.changes,
        } += 1;
        *verdicts.entry(seen.to_string()).or_default() += 1;
        if seen != f[13] {
            wrong.push(format!("{seen}: {line}"));
        }
    }
    println!("{total} rows, all of them read: {rows:?}, answers {verdicts:?}");
    for line in wrong.iter().take(2_000) {
        println!("WRONG {line}");
    }
    assert_eq!(wrong.len(), 0);
    assert_eq!(
        rows.blocks + rows.reservations + rows.presses + rows.changes,
        total
    );
    assert!(rows.blocks > 25_000 && rows.presses > 1_000);
}
