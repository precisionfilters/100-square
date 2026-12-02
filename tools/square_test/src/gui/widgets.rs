//! Small drawing helpers: indicator lamps, output buttons, bars, editable values.

use std::collections::HashMap;
use std::ops::RangeInclusive;

use eframe::egui::{self, Button, Color32, DragValue, RichText, Sense, Stroke, StrokeKind, Ui, vec2};

pub const GREEN: Color32 = Color32::from_rgb(60, 200, 90);
pub const RED: Color32 = Color32::from_rgb(230, 70, 60);
pub const AMBER: Color32 = Color32::from_rgb(240, 170, 40);
pub const BLUE: Color32 = Color32::from_rgb(70, 150, 240);
pub const GREY: Color32 = Color32::from_rgb(110, 110, 110);

pub fn ok_color(ok: bool) -> Color32 {
    if ok { GREEN } else { RED }
}

/// A round lamp: lit, dark, or hollow when unknown.
pub fn led(ui: &mut Ui, state: Option<bool>, on: Color32) -> egui::Response {
    let (rect, resp) = ui.allocate_exact_size(vec2(16.0, 16.0), Sense::hover());
    let c = rect.center();
    let p = ui.painter();
    match state {
        Some(true) => {
            p.circle_filled(c, 6.5, on);
        }
        Some(false) => {
            p.circle_filled(c, 6.5, Color32::from_gray(60));
            p.circle_stroke(c, 6.5, Stroke::new(1.0, GREY));
        }
        None => {
            p.circle_stroke(c, 6.0, Stroke::new(1.0, GREY));
        }
    }
    resp
}

/// Lamp followed by a label.
pub fn led_label(ui: &mut Ui, state: Option<bool>, on: Color32, text: impl Into<String>) {
    ui.horizontal(|ui| {
        led(ui, state, on);
        ui.label(text.into());
    });
}

/// A toggle button for an output; green while on.
pub fn output_button(ui: &mut Ui, label: &str, state: Option<bool>) -> egui::Response {
    let on = state == Some(true);
    let text = if on { RichText::new(label).color(Color32::BLACK).strong() } else { RichText::new(label) };
    let mut b = Button::new(text).min_size(vec2(58.0, 26.0));
    if on {
        b = b.fill(GREEN);
    }
    let r = ui.add(b);
    match state {
        None => r.on_hover_text("state not read yet"),
        Some(true) => r.on_hover_text("on - click to switch off"),
        Some(false) => r.on_hover_text("off - click to switch on"),
    }
}

/// Probe swing bar: value, wet threshold (red line) and dry threshold (amber line).
pub fn swing_bar(ui: &mut Ui, value: Option<u16>, threshold: Option<u16>, dry: Option<u16>, wet: bool, max: u16) {
    let (rect, resp) = ui.allocate_exact_size(vec2(240.0, 16.0), Sense::hover());
    let p = ui.painter();
    p.rect_filled(rect, 2.0, Color32::from_gray(45));
    let x = |v: u16| rect.left() + rect.width() * (v.min(max) as f32 / max as f32);
    if let Some(v) = value {
        let mut r = rect;
        r.set_right(x(v));
        p.rect_filled(r, 2.0, if wet { BLUE } else { GREY });
    }
    if let Some(d) = dry {
        let xx = x(d);
        p.line_segment([egui::pos2(xx, rect.top()), egui::pos2(xx, rect.bottom())], Stroke::new(1.5, AMBER));
    }
    if let Some(t) = threshold {
        let xx = x(t);
        p.line_segment([egui::pos2(xx, rect.top() - 2.0), egui::pos2(xx, rect.bottom() + 2.0)], Stroke::new(2.0, RED));
    }
    p.rect_stroke(rect, 2.0, Stroke::new(1.0, GREY), StrokeKind::Inside);
    resp.on_hover_text(format!(
        "swing {} counts; wet above {} (red), dry again below {} (amber)",
        value.map_or("?".into(), |v| v.to_string()),
        threshold.map_or("?".into(), |v| v.to_string()),
        dry.map_or("?".into(), |v| v.to_string())
    ));
}

/// Editable number for a holding register: a drag value seeded from the
/// board, a Write button that lights up once changed, and an undo.
/// Returns the value to write when Write is clicked.
#[allow(clippy::too_many_arguments)]
pub fn num_edit(
    ui: &mut Ui,
    edits: &mut HashMap<u16, f64>,
    key: u16,
    current: Option<f64>,
    range: RangeInclusive<f64>,
    decimals: usize,
    suffix: &str,
) -> Option<f64> {
    let mut out = None;
    ui.horizontal(|ui| {
        let mut v = edits.get(&key).copied().or(current).unwrap_or(*range.start());
        let speed = if decimals == 0 { 1.0 } else { 10f64.powi(-(decimals as i32)) };
        let r = ui.add(
            DragValue::new(&mut v)
                .range(range.clone())
                .clamp_existing_to_range(false)
                .speed(speed)
                .fixed_decimals(decimals)
                .suffix(suffix.to_string()),
        );
        if r.changed() {
            edits.insert(key, v);
        }
        let dirty = edits.contains_key(&key);
        let mut wb = Button::new("Write");
        if dirty {
            wb = wb.fill(AMBER.gamma_multiply(0.6));
        }
        if ui.add_enabled(dirty, wb).clicked() {
            out = Some(v);
            edits.remove(&key);
        }
        if dirty && ui.small_button("undo").on_hover_text("back to the board's value").clicked() {
            edits.remove(&key);
        }
    });
    out
}

/// "12.34" or "--" for missing values.
pub fn opt_num(v: Option<f64>, decimals: usize) -> String {
    match v {
        Some(x) => format!("{:.*}", decimals, x),
        None => "--".into(),
    }
}

/// A labelled value in large text.
pub fn big_value(ui: &mut Ui, label: &str, value: String, color: Option<Color32>) {
    ui.vertical(|ui| {
        ui.label(RichText::new(label).small().weak());
        let mut t = RichText::new(value).size(22.0).strong();
        if let Some(c) = color {
            t = t.color(c);
        }
        ui.label(t);
    });
}
