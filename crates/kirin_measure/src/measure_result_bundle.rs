//! Immutable, non-RT AUTO v2 export. Capture authority never crosses this boundary.
use super::{Advance, AutoSession, Cell, Observation, PointId, RunContext};
use crate::measure_export::MAX_LOCAL_JSON_BYTES;
use crate::measure_presentation::repeats::subtraction_roundoff;
use serde::Serialize;
use sha2::{Digest, Sha256};
use std::{collections::BTreeMap, fmt::Write};

#[derive(Serialize)]
struct Snapshot<'a> {
    schema: &'static str,
    context: &'a RunContext,
    plan: &'a [Cell],
    completed: &'a BTreeMap<u32, Observation>,
    unavailable: &'a BTreeMap<u32, String>,
    stopped: bool,
}
pub struct Export {
    pub json: Vec<u8>,
    pub csv: String,
    /// UTF-8 PNG iTXt key/value, also the content address of the exact companion JSON.
    pub png_identity: (&'static str, String),
}
pub struct Comparison<'a> {
    pub previous: &'a Observation,
    pub current: &'a Observation,
    pub changed: bool,
}
impl AutoSession {
    pub fn export(&self) -> Option<Export> {
        if self.completed.is_empty() || !matches!(self.state, Advance::Stopped | Advance::Complete)
        {
            return None;
        }
        let json = serde_json::to_vec(&Snapshot {
            schema: "hypha.auto.v2",
            context: &self.context,
            plan: &self.queue,
            completed: &self.completed,
            unavailable: &self.unavailable,
            stopped: self.state == Advance::Stopped,
        })
        .ok()?;
        if json.len() > MAX_LOCAL_JSON_BYTES {
            return None;
        }
        let identity = format!(
            "hypha.auto.v2:{}:{}:{:x}",
            self.context.hypha_version,
            self.context.run,
            Sha256::digest(&json)
        );
        let mut csv =
            String::from("identity,ordinal,plan,frequency_hz,level_cdbfs,take,receipt,gain_db\r\n");
        for (ordinal, o) in &self.completed {
            for (i, (id, value)) in o.receipts.iter().zip(&o.values).enumerate() {
                write!(
                    csv,
                    "{identity},{ordinal},{},{},{},{},{id},{value}\r\n",
                    o.recipe.plan,
                    o.recipe.actual_hz,
                    o.recipe.level_cdbfs,
                    i + 1
                )
                .ok()?;
            }
        }
        Some(Export {
            json,
            csv,
            png_identity: ("Hypha-Result", identity),
        })
    }
    pub fn comparison<'a>(
        &'a self,
        current: PointId,
        previous: &'a Self,
        prior: PointId,
    ) -> Option<Comparison<'a>> {
        let a = &self.context;
        let b = &previous.context;
        if current.run != a.run
            || prior.run != b.run
            || a.run == b.run
            || a.ticket == b.ticket
            || a.hypha_version != b.hypha_version
            || a.pair_epoch != b.pair_epoch
            || a.wrapper != b.wrapper
            || a.host != b.host
            || a.sample_rate != b.sample_rate
            || a.buffer_frames != b.buffer_frames
            || a.calibration != b.calibration
            || a.delay_samples != b.delay_samples
        {
            return None;
        }
        let x = self.completed.get(&current.ordinal)?;
        let y = previous.completed.get(&prior.ordinal)?;
        if x.recipe != y.recipe
            || x.history.is_some()
            || y.history.is_some()
            || !matches!(x.recipe.cell, Cell::Static(_) | Cell::Gain(..))
        {
            return None;
        }
        let (m, n) = (x.median(), y.median());
        let delta = (m - n).abs();
        delta.is_finite().then_some(Comparison {
            previous: y,
            current: x,
            changed: delta >= 0.05 - subtraction_roundoff(m, n, 0.05),
        })
    }
}

fn png_crc(bytes: &[u8]) -> u32 {
    let mut crc = u32::MAX;
    for &byte in bytes {
        crc ^= u32::from(byte);
        for _ in 0..8 {
            crc = (crc >> 1) ^ (0xedb88320 & 0u32.wrapping_sub(crc & 1));
        }
    }
    !crc
}
impl Export {
    /// Owner supplies an already encoded PNG of this exact revision, never synthesized pixels.
    /// Insert uncompressed iTXt before image data, without altering the captured pixel stream.
    pub fn tag_png(&self, rendered_identity: &str, encoded: &[u8]) -> Option<Vec<u8>> {
        let (keyword, id) = &self.png_identity;
        if rendered_identity != id || !encoded.starts_with(b"\x89PNG\r\n\x1a\n") {
            return None;
        }
        let mut pos = 8usize;
        let mut data = false;
        let at = loop {
            let bytes = encoded.get(pos..)?;
            let length = u32::from_be_bytes(bytes.get(..4)?.try_into().ok()?) as usize;
            let kind = bytes.get(4..8)?;
            let last = 8usize.checked_add(length)?;
            let chunk = bytes.get(4..last)?;
            let crc = u32::from_be_bytes(bytes.get(last..last.checked_add(4)?)?.try_into().ok()?);
            if png_crc(chunk) != crc {
                return None;
            }
            if (pos == 8) != (kind == b"IHDR") || (pos == 8 && length != 13) {
                return None;
            }
            if matches!(kind, b"iTXt" | b"tEXt" | b"zTXt")
                && chunk[4..].split(|&b| b == 0).next() == Some(keyword.as_bytes())
            {
                return None;
            }
            if kind == b"IDAT" {
                data = true;
            }
            if kind == b"IEND" {
                if !data || length != 0 || bytes.len() != 12 {
                    return None;
                }
                break 33;
            }
            pos = pos.checked_add(length)?.checked_add(12)?;
        };
        let mut chunk = b"iTXt".to_vec();
        chunk.extend_from_slice(keyword.as_bytes());
        chunk.extend_from_slice(&[0; 5]);
        chunk.extend_from_slice(id.as_bytes());
        let mut output = encoded[..at].to_vec();
        output.extend_from_slice(&u32::try_from(chunk.len() - 4).ok()?.to_be_bytes());
        output.extend_from_slice(&chunk);
        output.extend_from_slice(&png_crc(&chunk).to_be_bytes());
        output.extend_from_slice(&encoded[at..]);
        Some(output)
    }
}
