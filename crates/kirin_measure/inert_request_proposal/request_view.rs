use super::request::{KindDecoder, Page};
use serde_json::{Map, Value};

pub const REGISTRATION: (&str, KindDecoder) = ("view/1", decode);

// Match only the currently admitted shared exact combinations. Unknown or missing
// values cannot nominate a neighbouring page, pair, or DAW action.
fn decode(fields: &Map<String, Value>) -> Option<Page> {
    let value = fields.get("view")?.as_object()?;
    let domain = value.get("domain")?.as_str()?;
    let page = value.get("page")?.as_str()?;
    let target = value.get("target")?.as_str()?;
    let range = value.get("time_range")?;
    if target != "absolute" {
        return None;
    }
    if !(matches!(
        (domain, page),
        ("level", "summary" | "vu") | ("frequency", "spectrum")
    ) && range.is_null()
        || (domain, page) == ("time", "history")
            && matches!(range.as_str(), Some("30s" | "2m" | "10m" | "2h" | "24h")))
    {
        return None;
    }
    Some(Page {
        domain: domain.into(),
        page: page.into(),
        target: target.into(),
        time_range: range.as_str().map(str::to_owned),
    })
}
