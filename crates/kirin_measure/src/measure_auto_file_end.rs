// Included by measure_auto_file.rs.
/// The first reason a partial list stopped: a fixed code, the item it stopped
/// at, the seconds since the press that started it and, when known, the longest
/// wait between two audio callbacks of the take that ended.
#[derive(Clone, Serialize)]
pub struct EndNote {
    code: String,
    item: u32,
    seconds: u32,
    #[serde(skip_serializing_if = "Option::is_none")]
    widest_callback_ms: Option<u32>,
}

impl EndNote {
    fn write_widest(&self, csv: &mut String, identity: &str) -> Option<()> {
        let Some(ms) = self.widest_callback_ms else {
            return Some(());
        };
        write!(
            csv,
            "{identity},{},,,,,,,control,end_widest_callback,ms,{ms},,,,,,,,,,,,,\r\n",
            self.item
        )
        .ok()
    }
}

impl Journal {
    /// Fixed lower-case codes only: the code is also a CSV field.
    pub fn set_end(&mut self, code: &str, item: u32, seconds: u32, widest_ms: u32) -> bool {
        if code.is_empty()
            || code.len() > 40
            || !code.bytes().all(|b| b.is_ascii_lowercase() || b == b'_')
        {
            return false;
        }
        self.end = Some(EndNote {
            code: code.to_owned(),
            item,
            seconds,
            widest_callback_ms: (widest_ms > 0).then_some(widest_ms),
        });
        true
    }
}
