//! 共通ウィジェット / フォーマットヘルパー。
//!
//! PRE / POST エディタ間で重複していたコードを集約。

use crate::palette::{COL_FLORA, COL_FLORA_BRIGHT, COL_MUTED, COL_NORMAL};
use nih_plug_egui::egui::{self, Color32, RichText, Stroke, Vec2};

#[cfg(target_os = "macos")]
const MACOS_PROPORTIONAL_FONT_PATH: &str = "/System/Library/Fonts/SFNS.ttf";
#[cfg(target_os = "macos")]
const MACOS_MONOSPACE_FONT_PATH: &str = "/System/Library/Fonts/SFNSMono.ttf";

/// Install the same native typefaces used by the JUCE AU shell. This runs once on the GUI
/// thread; missing platform fonts silently retain the normal egui fallback fonts.
pub fn install_native_font_contract(ctx: &egui::Context) {
    #[cfg(target_os = "macos")]
    {
        use nih_plug_egui::egui::{FontData, FontDefinitions, FontFamily};
        use std::sync::Arc;

        let proportional = std::fs::read(MACOS_PROPORTIONAL_FONT_PATH).ok();
        let monospace = std::fs::read(MACOS_MONOSPACE_FONT_PATH).ok();
        if proportional.is_none() && monospace.is_none() {
            return;
        }

        let mut fonts = FontDefinitions::default();
        if let Some(bytes) = proportional {
            let name = "Hypha System".to_owned();
            fonts
                .font_data
                .insert(name.clone(), Arc::new(FontData::from_owned(bytes)));
            fonts
                .families
                .entry(FontFamily::Proportional)
                .or_default()
                .insert(0, name);
        }
        if let Some(bytes) = monospace {
            let name = "Hypha System Mono".to_owned();
            fonts
                .font_data
                .insert(name.clone(), Arc::new(FontData::from_owned(bytes)));
            fonts
                .families
                .entry(FontFamily::Monospace)
                .or_default()
                .insert(0, name);
        }
        ctx.set_fonts(fonts);
    }

    #[cfg(not(target_os = "macos"))]
    let _ = ctx;
}

/// label | value | unit の 1 行をグリッドに流し込む。
pub fn value_row(ui: &mut egui::Ui, label: &str, value: String, unit: &str, color: Color32) {
    ui.label(RichText::new(label).size(13.0).color(COL_MUTED));
    ui.label(RichText::new(value).size(16.0).color(color).monospace());
    ui.label(RichText::new(unit).size(11.0).color(COL_MUTED));
    ui.end_row();
}

/// Display-only half-away from zero; never apply to saved or comparison values.
fn display_round(value: f64, places: i32) -> Option<f64> {
    if !value.is_finite() {
        return None;
    }
    let scale = 10_f64.powi(places);
    let magnitude = value.abs();
    let scaled = magnitude * scale;
    if !scaled.is_finite() || scaled >= 4503599627370496.0 {
        return Some(value);
    }
    let base = scaled.floor();
    let threshold = (base + 0.5) / scale;
    let r = (base + if magnitude >= threshold { 1.0 } else { 0.0 }) / scale;
    Some(if r == 0.0 { 0.0 } else { r.copysign(value) })
}

/// 通常値 → 小数1桁。欠け・非有限は `---`。
pub fn fmt_val(v: Option<f64>) -> String {
    v.and_then(|x| display_round(x, 1))
        .map_or_else(|| "---".to_owned(), |x| format!("{x:.1}"))
}

/// Δ値 → 符号付き小数1桁、表示0の負符号なし。
pub fn fmt_delta(v: Option<f64>) -> String {
    v.and_then(|x| display_round(x, 1))
        .map_or_else(|| "---".to_owned(), |x| format!("{x:+.1}"))
}

/// 通常値の色: 値あり=通常、None=muted。
pub fn val_color(v: Option<f64>) -> Color32 {
    if v.is_some() {
        COL_NORMAL
    } else {
        COL_MUTED
    }
}

/// True Peak の色: > -1.0 dBTP → 琥珀輝度増（G-54-16 修正）。
///
/// 赤系禁止（G-54-16）のため、色相は COL_FLORA と同一、明度のみ上げた
/// COL_FLORA_BRIGHT を使う。「光が強まった」環境型の表現。
/// 閾値は -1.0 dBTP（0 dBTP ではない）— 天井手前の警戒域を環境光で示す。
pub fn tp_color(tp: Option<f64>) -> Color32 {
    match tp {
        Some(x) if x > -1.0 => COL_FLORA_BRIGHT,
        Some(_) => COL_NORMAL,
        None => COL_MUTED,
    }
}

/// True Peak が警戒域（> -1.0 dBTP）かを判定する（Δ 表示時の色選択に使用）。
pub fn tp_over(tp: Option<f64>) -> bool {
    tp.map(|v| v > -1.0).unwrap_or(false)
}

/// flora_color の横線（菌糸の先端を示すアクセントライン）。
/// 幅は呼び出し元の ui.available_width() を使う。
pub fn flora_line(ui: &mut egui::Ui) {
    let w = ui.available_width();
    let (rect, _) = ui.allocate_exact_size(Vec2::new(w, 1.0), egui::Sense::hover());
    ui.painter().hline(
        rect.x_range(),
        rect.center().y,
        Stroke::new(1.0_f32, COL_FLORA),
    );
}

/// PRE/POST ペアリング表示。
///
/// `pair_label` は空文字なら `"---"` を描画。長い文字列は省略しない（300px 幅に収まる想定）。
pub fn pairing_label(ui: &mut egui::Ui, pair_label: &str) {
    let text = if pair_label.is_empty() {
        "---"
    } else {
        pair_label
    };
    ui.label(RichText::new(text).size(11.0).color(COL_MUTED).monospace());
}

#[cfg(test)]
mod n1818_decimal_tests {
    use super::*;
    #[test]
    fn decimal_ties_missing_and_negative_zero() {
        assert_eq!(fmt_val(Some(-0.04)), "0.0");
        assert_eq!(fmt_delta(Some(-0.04)), "+0.0");
        assert_eq!(fmt_delta(Some(-0.05)), "-0.1");
        assert_eq!(fmt_delta(Some(0.05)), "+0.1");
        assert_eq!(fmt_val(Some(9.95)), "10.0");
        assert_eq!(fmt_val(Some(99.95)), "100.0");
        assert_eq!(fmt_val(Some(-144.05)), "-144.1");
        assert_eq!(fmt_val(None), "---");
        assert_eq!(fmt_val(Some(f64::NAN)), "---");
        assert_eq!(fmt_delta(Some(f64::INFINITY)), "---");
    }
}
