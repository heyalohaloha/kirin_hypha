//! One open file per process module instead of thousands of small replacements a second.
//!
//! Sixty-four tracks are 128 instances. When each of them replaced its own files, a DAW opened
//! about 15,000 files a second with only eleven pairs, and the machine was full. Here every
//! instance hands its bytes to a `Seat`, and one thread rewrites one open file in place.
mod layout;
pub(crate) mod peer;
mod store;
mod want;
mod writer;

pub(crate) use layout::{Place, Role};
pub(crate) use want::Detail;
pub(crate) use writer::{Demand, Needle, NeedleRoute, NeedleSource, Seat};

use std::path::Path;
use uuid::Uuid;

/// The seat of the instance that publishes `file` (`<root>/<group>/<instance>/<role>.json`).
/// Folders that are not plain identities have no seat and keep to their files.
pub(crate) fn seat(file: &Path, owner: &str, role: Role) -> Option<Seat> {
    let folder = file.parent()?;
    let place = Place {
        role,
        owner: Uuid::parse_str(owner).ok()?,
        group: Uuid::parse_str(folder.parent()?.file_name()?.to_str()?).ok()?,
        instance: Uuid::parse_str(folder.file_name()?.to_str()?).ok()?,
    };
    Seat::take(folder.parent()?.parent()?, place)
}

#[cfg(test)]
mod tests;
