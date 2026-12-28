//! Wall-clock timestamps and session IDs for Record persistence.

/// ISO 8601（秒精度・UTC）。
pub(super) fn now_iso8601() -> String {
    chrono::Utc::now().format("%Y-%m-%dT%H:%M:%SZ").to_string()
}

/// ISO 8601 (`2026-04-17T14:32:08Z`) → local compact (`YYYYMMDDTHHMMSS`).
///
/// plugin_data の session_id は G-50-30 により local wall clock。ISO/RFC3339
/// 入力はローカルタイムゾーンへ変換してから compact 化する。書式が想定と違えば
/// 旧実装と同じ「非数字・非 T を除去」の安全側に倒す。
pub fn compact_wall_clock(iso: &str) -> String {
    if let Ok(dt) = chrono::DateTime::parse_from_rfc3339(iso) {
        return dt
            .with_timezone(&chrono::Local)
            .format("%Y%m%dT%H%M%S")
            .to_string();
    }

    iso.chars()
        .take_while(|c| c.is_ascii_digit() || matches!(*c, '-' | ':' | 'T'))
        .filter(|c| c.is_ascii_digit() || *c == 'T')
        .collect()
}
