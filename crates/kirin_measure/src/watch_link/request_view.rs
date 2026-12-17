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

pub(super) fn coordinates(page: &Page) -> Option<[u8; 4]> {
    let (d, p) = match (page.domain.as_str(), page.page.as_str()) {
        ("level", "summary") => (1, 1),
        ("level", "vu") => (1, 2),
        ("time", "history") => (2, 3),
        ("frequency", "spectrum") => (3, 8),
        _ => return None,
    };
    if page.target != "absolute" {
        return None;
    }
    let range = match (d, page.time_range.as_deref()) {
        (2, Some("30s")) => 1,
        (2, Some("2m")) => 2,
        (2, Some("10m")) => 3,
        (2, Some("2h")) => 4,
        (2, Some("24h")) => 5,
        (2, _) => return None,
        (_, None) => 0,
        _ => return None,
    };
    Some([d, p, 1, range])
}
