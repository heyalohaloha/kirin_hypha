//! Keep optional Reference keys stable only for this visible Watch session.
use sha2::{Digest, Sha256};

pub(super) fn key(opened: u64, local_key: u64) -> Option<String> {
    if local_key == 0 {
        return None;
    }
    // The producer already gives us an opaque, process-secret key, never a
    // library identifier. Bind that intermediate to the shared window opening.
    let mut hash = Sha256::new();
    hash.update(b"hypha-watch-reference-window-v1");
    hash.update(opened.to_be_bytes());
    hash.update(local_key.to_be_bytes());
    let digest = hash.finalize();
    let mut compact = [0u8; 8];
    compact.copy_from_slice(&digest[..8]);
    Some(format!("{:016x}", u64::from_be_bytes(compact)))
}
