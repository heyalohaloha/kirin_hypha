//! Keep complete local documents; only omit formatting if necessary.
use super::{ExportError, MeasureDocument, MAX_LOCAL_JSON_BYTES};
use std::io::{self, Write};

pub(super) fn encode(doc: &MeasureDocument) -> Result<Vec<u8>, ExportError> {
    match encode_bounded(doc, true) {
        // The same schema and exact values, including all curve points.
        Err(ExportError::TooLarge) => encode_bounded(doc, false),
        result => result,
    }
}

fn encode_bounded(doc: &MeasureDocument, pretty: bool) -> Result<Vec<u8>, ExportError> {
    let mut bounded = BoundedDocument {
        sink: Vec::new(),
        written: 0,
        exceeded: false,
    };
    let encoded = if pretty {
        serde_json::to_writer_pretty(&mut bounded, doc)
    } else {
        serde_json::to_writer(&mut bounded, doc)
    };
    if let Err(error) = encoded {
        return Err(if bounded.exceeded {
            ExportError::TooLarge
        } else {
            ExportError::Json(error)
        });
    }
    Ok(bounded.sink)
}
struct BoundedDocument<W> {
    sink: W,
    written: usize,
    exceeded: bool,
}
impl<W: Write> Write for BoundedDocument<W> {
    fn write(&mut self, bytes: &[u8]) -> io::Result<usize> {
        if bytes.len() > MAX_LOCAL_JSON_BYTES - self.written {
            self.exceeded = true;
            return Err(io::Error::new(
                io::ErrorKind::InvalidData,
                "measurement JSON size limit",
            ));
        }
        let n = self.sink.write(bytes)?;
        self.written += n;
        Ok(n)
    }
    fn flush(&mut self) -> io::Result<()> {
        self.sink.flush()
    }
}
