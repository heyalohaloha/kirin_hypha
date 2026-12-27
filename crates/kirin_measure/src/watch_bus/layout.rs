//! Byte layout of one bus file, shared by the writer and the reader.
//!
//! One process module keeps one file open and rewrites it in place. A reader takes the whole
//! file in one read. Nothing here is atomic for the reader: every slot carries its own number,
//! length, CRC and generation, and a slot that does not check out is ignored for that read.
//! The contract with Kirin OS is `WATCH-BUS` version 1; all numbers are little endian.
use uuid::Uuid;

pub(super) const VERSION: u32 = 1;
pub(super) const SLOTS: usize = 256;
pub(super) const HEAD: usize = 64;
pub(super) const ENTRY: usize = 64;
pub(super) const SMALL_AT: usize = HEAD + SLOTS * ENTRY;
/// Number, length, CRC32 and generation in front of every slot body.
pub(super) const FRAME: usize = 16;

/// A small slot (needle) and a large one (the snapshot text) for every instance.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) struct Shape {
    pub(super) magic: [u8; 4],
    pub(super) small: usize,
    pub(super) large: usize,
}

pub(super) const WATCH_SUFFIX: &str = "bus";
/// Needles and Watch snapshots. Kirin OS reads this file.
pub(super) const WATCH: Shape = Shape {
    magic: *b"KWB1",
    small: 1024,
    large: 16 * 1024 + 256,
};

impl Shape {
    pub(super) const fn large_at(self) -> usize {
        SMALL_AT + SLOTS * self.small
    }

    pub(super) const fn bytes(self) -> usize {
        self.large_at() + SLOTS * self.large
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Role {
    Pre = 1,
    Post = 2,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) struct Place {
    pub(crate) role: Role,
    pub(crate) owner: Uuid,
    pub(crate) group: Uuid,
    pub(crate) instance: Uuid,
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub(super) struct Entry {
    pub(super) used: bool,
    pub(super) role: u8,
    pub(super) generation: u32,
    pub(super) small: u32,
    pub(super) large: u32,
    pub(super) owner: [u8; 16],
    pub(super) group: [u8; 16],
    pub(super) instance: [u8; 16],
}

pub(super) const fn entry_at(slot: usize) -> usize {
    HEAD + slot * ENTRY
}

pub(super) fn put_u32(out: &mut [u8], at: usize, value: u32) {
    out[at..at + 4].copy_from_slice(&value.to_le_bytes());
}

pub(super) fn put_u64(out: &mut [u8], at: usize, value: u64) {
    out[at..at + 8].copy_from_slice(&value.to_le_bytes());
}

pub(super) fn get_u32(from: &[u8], at: usize) -> Option<u32> {
    Some(u32::from_le_bytes(from.get(at..at + 4)?.try_into().ok()?))
}

impl Entry {
    pub(super) fn put(&self, image: &mut [u8], slot: usize) {
        let out = &mut image[entry_at(slot)..entry_at(slot) + ENTRY];
        out.fill(0);
        out[0] = u8::from(self.used);
        out[1] = self.role;
        put_u32(out, 4, self.generation);
        put_u32(out, 8, self.small);
        put_u32(out, 12, self.large);
        out[16..32].copy_from_slice(&self.owner);
        out[32..48].copy_from_slice(&self.group);
        out[48..64].copy_from_slice(&self.instance);
    }

    #[cfg(test)]
    pub(super) fn get(from: &[u8]) -> Option<Self> {
        Some(Self {
            used: *from.first()? == 1,
            role: *from.get(1)?,
            generation: get_u32(from, 4)?,
            small: get_u32(from, 8)?,
            large: get_u32(from, 12)?,
            owner: from.get(16..32)?.try_into().ok()?,
            group: from.get(32..48)?.try_into().ok()?,
            instance: from.get(48..64)?.try_into().ok()?,
        })
    }
}

/// The next slot number. Zero means "nothing yet", so a wrap goes on at one.
pub(super) fn after(number: u32) -> u32 {
    number.wrapping_add(1).max(1)
}

pub(super) fn put_frame(out: &mut [u8], number: u32, generation: u32, body: &[u8]) {
    put_u32(out, 0, number);
    put_u32(out, 4, body.len() as u32);
    put_u32(out, 8, crc32(body));
    put_u32(out, 12, generation);
    out[FRAME..FRAME + body.len()].copy_from_slice(body);
}

/// The body of a slot, only when number, generation, length and CRC all agree.
pub(super) fn get_frame(from: &[u8], number: u32, generation: u32) -> Option<&[u8]> {
    if get_u32(from, 0)? != number || get_u32(from, 12)? != generation {
        return None;
    }
    let body = from.get(FRAME..FRAME.checked_add(get_u32(from, 4)? as usize)?)?;
    (crc32(body) == get_u32(from, 8)?).then_some(body)
}

const CRC_TABLE: [u32; 256] = {
    let mut table = [0_u32; 256];
    let mut index = 0;
    while index < 256 {
        let mut value = index as u32;
        let mut bit = 0;
        while bit < 8 {
            value = if value & 1 == 1 {
                0xEDB8_8320 ^ (value >> 1)
            } else {
                value >> 1
            };
            bit += 1;
        }
        table[index] = value;
        index += 1;
    }
    table
};

/// CRC-32 (IEEE), as zlib computes it.
pub(super) fn crc32(bytes: &[u8]) -> u32 {
    !bytes.iter().fold(u32::MAX, |crc, &byte| {
        CRC_TABLE[((crc ^ u32::from(byte)) & 0xFF) as usize] ^ (crc >> 8)
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn crc_matches_the_published_check_value_and_zlib() {
        assert_eq!(crc32(b"123456789"), 0xCBF4_3926);
        assert_eq!(crc32(b""), 0);
        let long: Vec<u8> = (0..5000_u32).map(|n| (n * 31 % 251) as u8).collect();
        assert_eq!(crc32(&long), crc32fast::hash(&long));
    }

    #[test]
    fn watch_layout_is_the_agreed_one() {
        assert_eq!(SMALL_AT, 16_448);
        assert_eq!(WATCH.large_at(), 278_592);
        assert_eq!(WATCH.bytes(), 278_592 + 256 * 16_640);
    }

    #[test]
    fn a_frame_is_refused_unless_every_field_agrees() {
        let mut slot = [0_u8; 64];
        put_frame(&mut slot, 7, 3, b"{\"v\":1}");
        assert_eq!(get_frame(&slot, 7, 3), Some(&b"{\"v\":1}"[..]));
        assert_eq!(get_frame(&slot, 8, 3), None);
        assert_eq!(get_frame(&slot, 7, 4), None);
        for at in [4, 8, FRAME, FRAME + 6] {
            let mut torn = slot;
            torn[at] ^= 1;
            assert_eq!(get_frame(&torn, 7, 3), None, "byte {at}");
        }
        let mut long = slot;
        put_u32(&mut long, 4, 4000);
        assert_eq!(get_frame(&long, 7, 3), None);
        assert_eq!(after(0), 1);
        assert_eq!(after(u32::MAX), 1);
    }
}
