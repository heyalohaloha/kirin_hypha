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
        let mut clean = encoded[..8].to_vec();
        loop {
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
            let complete = last.checked_add(4)?;
            if !matches!(kind, b"iTXt" | b"tEXt" | b"zTXt" | b"eXIf") {
                clean.extend_from_slice(bytes.get(..complete)?);
            }
            if kind == b"IDAT" {
                data = true;
            }
            if kind == b"IEND" {
                if !data || length != 0 || bytes.len() != 12 {
                    return None;
                }
                break;
            }
            pos = pos.checked_add(length)?.checked_add(12)?;
        }
        let at = 33; // PNG signature and complete IHDR remain unchanged
        let mut chunk = b"iTXt".to_vec();
        chunk.extend_from_slice(keyword.as_bytes());
        chunk.extend_from_slice(&[0; 5]);
        chunk.extend_from_slice(id.as_bytes());
        let mut output = clean[..at].to_vec();
        output.extend_from_slice(&u32::try_from(chunk.len() - 4).ok()?.to_be_bytes());
        output.extend_from_slice(&chunk);
        output.extend_from_slice(&png_crc(&chunk).to_be_bytes());
        output.extend_from_slice(&clean[at..]);
        Some(output)
    }
}

#[cfg(test)]
mod privacy_tests {
    use super::*;

    fn chunk(kind: &[u8; 4], payload: &[u8]) -> Vec<u8> {
        let mut body = kind.to_vec();
        body.extend_from_slice(payload);
        let mut encoded = (payload.len() as u32).to_be_bytes().to_vec();
        encoded.extend_from_slice(&body);
        encoded.extend_from_slice(&png_crc(&body).to_be_bytes());
        encoded
    }

    #[test]
    fn share_png_drops_text_and_exif_but_keeps_pixels_and_identity() {
        let export = Export {
            json: vec![],
            csv: String::new(),
            png_identity: ("hypha.result", "fixture-id".into()),
        };
        let mut raw = b"\x89PNG\r\n\x1a\n".to_vec();
        raw.extend(chunk(b"IHDR", &[0, 0, 0, 1, 0, 0, 0, 1, 8, 2, 0, 0, 0]));
        for kind in [b"tEXt", b"iTXt", b"zTXt", b"eXIf"] {
            raw.extend(chunk(kind, b"comment\0/Volumes/TEST_ONLY/private"));
        }
        let data = chunk(b"IDAT", &[1, 2, 3]);
        raw.extend_from_slice(&data);
        raw.extend(chunk(b"IEND", &[]));
        let clean = export.tag_png("fixture-id", &raw).unwrap();
        assert!(!clean.windows(9).any(|x| x == b"TEST_ONLY"));
        assert!(clean.windows(data.len()).any(|x| x == data.as_slice()));
        assert!(clean.windows(10).any(|x| x == b"fixture-id"));
        assert!(export.tag_png("wrong", &raw).is_none());
    }
}
