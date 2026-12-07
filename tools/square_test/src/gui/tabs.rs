//! One tab per board: live values and friendly controls.

use eframe::egui::{self, Color32, ComboBox, ProgressBar, RichText, TextEdit, TextStyle, Ui};

use square_test::boards::{self, BoardType, ac2, bat1, dc3, fresh2, level16, tc4, ui2};
use square_test::modbus::{Request, Table};

use super::widgets::*;
use super::{Action, BoardEntry, Confirm, Pending, SelfTestView};

/// Things a tab needs to know about the rest of the app.
pub struct TabCtx {
    pub connected: bool,
    /// Addresses of the other known boards.
    pub other_addresses: Vec<u8>,
}

pub fn show_board(ui: &mut Ui, b: &mut BoardEntry, cx: &TabCtx, acts: &mut Vec<Action>) {
    common(ui, b, cx, acts);
    ui.separator();
    match b.kind {
        Some(BoardType::Io16) => io16(ui, b, acts),
        Some(BoardType::Tc4) => tc4_tab(ui, b, acts),
        Some(BoardType::Ui2) => ui2_tab(ui, b, cx, acts),
        Some(BoardType::Bat1) => bat1_tab(ui, b, acts),
        Some(BoardType::Ac2) => ac2_tab(ui, b, acts),
        Some(BoardType::Dc3) => dc3_tab(ui, b, acts),
        Some(BoardType::Fresh2) => fresh2_tab(ui, b, acts),
        Some(BoardType::Level16) => level16_tab(ui, b, acts),
        None => {
            ui.label(format!(
                "Board type code {} is not known to this program (it knows {}). \
                 Use the raw register tool.",
                b.code,
                BoardType::ALL.map(|t| format!("{} {}", t.code(), t.name())).join(", ")
            ));
        }
    }
}

// ---- common section ---------------------------------------------------------

fn common(ui: &mut Ui, b: &mut BoardEntry, cx: &TabCtx, acts: &mut Vec<Action>) {
    let a = b.address;
    ui.horizontal_wrapped(|ui| {
        ui.heading(format!("{} at address {}", b.type_name(), a));
        if let Some(info) = b.info() {
            ui.label(format!("firmware {}", info.version));
            ui.label(format!("good frames {}", info.good_frames));
            ui.label(format!("bad-CRC frames {}", info.bad_crc_frames))
                .on_hover_text("frames with a bad CRC seen by this board, for any address");
        }
        if let (Some(ad), Some(bd)) = (b.cache.h(boards::HOLD_ADDRESS), b.cache.h(boards::HOLD_BAUD)) {
            let baud = boards::reg_to_baud(bd).map_or(format!("? ({})", bd), |x| x.to_string());
            ui.label(format!("holding 100 = {}, 101 = {} baud", ad, baud));
        }
    });
    ui.horizontal(|ui| {
        match &b.last_error {
            Some(e) => {
                ui.colored_label(RED, format!("last error: {}", e));
            }
            None if b.last_ok.is_some() => {
                ui.colored_label(GREEN, "answering");
            }
            None => {
                ui.weak("no reply yet");
            }
        }
        if let Some(t) = b.last_ok {
            ui.weak(format!("(last good reply {:.1} s ago)", t.elapsed().as_secs_f32()));
        }
        if ui
            .add_enabled(cx.connected, egui::Button::new("Read all now"))
            .on_hover_text("read every range of this board once (also works with polling off)")
            .clicked()
        {
            for (slave, req) in b.poll_list() {
                acts.push(Action::Request { slave, req, kind: Pending::Read });
            }
        }
    });

    ui.horizontal(|ui| {
        let running = b.ui.selftest.as_ref().is_some_and(|s| s.running);
        if let Some(kind) = b.kind
            && ui
                .add_enabled(cx.connected && !running, egui::Button::new("Run self test"))
                .on_hover_text(
                    "Reads every range, writes a setting and reads it back (then restores it), \
                     toggles each output, and for ui2 writes and reads back text. \
                     Never changes the address, baud rate, bat1, ac2 or dc3 calibration, \
                     or fresh2 zeros and fill tables.",
                )
                .clicked()
        {
            b.ui.selftest = Some(SelfTestView { running: true, checks: Vec::new() });
            acts.push(Action::SelfTest { slave: a, board: kind });
        }
        if running {
            ui.spinner();
            ui.label("self test running...");
        }
        if b.ui.selftest.as_ref().is_some_and(|s| !s.running) && ui.small_button("clear results").clicked() {
            b.ui.selftest = None;
        }
    });
    if let Some(st) = &b.ui.selftest
        && !st.checks.is_empty()
    {
        let passed = st.checks.iter().filter(|c| c.passed).count();
        let all = st.checks.len();
        ui.label(
            RichText::new(format!("Self test: {} of {} checks passed", passed, all))
                .strong()
                .color(ok_color(passed == all)),
        );
        egui::Grid::new(("selftest", a)).striped(true).show(ui, |ui| {
            for c in &st.checks {
                ui.label(RichText::new(if c.passed { "PASS" } else { "FAIL" }).strong().color(ok_color(c.passed)));
                ui.label(&c.name);
                ui.label(&c.detail);
                ui.end_row();
            }
        });
    }

    ui.collapsing("Change address / baud rate", |ui| {
        ui.label(
            RichText::new(
                "The board stores the new value in flash and answers at the new address or \
                 baud rate from the next frame on. This program follows it once the board has \
                 acknowledged the write. Other boards on the bus keep their own settings.",
            )
            .color(AMBER),
        );
        ui.horizontal(|ui| {
            ui.label("New address");
            ui.add(egui::DragValue::new(&mut b.ui.new_address).range(1..=247));
            let new = b.ui.new_address;
            let clash = cx.other_addresses.contains(&new);
            let ok = cx.connected && new != a && !clash;
            if ui.add_enabled(ok, egui::Button::new("Change address...")).clicked() {
                acts.push(Action::Confirm(Confirm {
                    title: "Change Modbus address".into(),
                    text: format!(
                        "Move the {} at address {} to address {}?\nThe board answers at {} from now on.",
                        b.type_name(),
                        a,
                        new,
                        new
                    ),
                    ok_label: format!("Move to {}", new),
                    actions: vec![Action::Request {
                        slave: a,
                        req: Request::WriteRegister { addr: boards::HOLD_ADDRESS, value: new as u16 },
                        kind: Pending::AddressChange { old: a, new },
                    }],
                }));
            }
            if clash {
                ui.colored_label(RED, format!("address {} is already used by another board", new));
            }
        });
        ui.horizontal(|ui| {
            ui.label("New baud rate");
            ComboBox::from_id_salt(("newbaud", a)).selected_text(b.ui.new_baud.to_string()).show_ui(ui, |ui| {
                for bd in boards::BAUDS {
                    ui.selectable_value(&mut b.ui.new_baud, bd, bd.to_string());
                }
            });
            let nb = b.ui.new_baud;
            if ui.add_enabled(cx.connected, egui::Button::new("Change baud...")).clicked() {
                acts.push(Action::Confirm(Confirm {
                    title: "Change baud rate".into(),
                    text: format!(
                        "Switch the {} at address {} to {} baud?\nThis program switches the port to {} baud \
                         after the board acknowledges. Boards still at the old rate will stop answering \
                         until you switch back.",
                        b.type_name(),
                        a,
                        nb,
                        nb
                    ),
                    ok_label: format!("Switch to {}", nb),
                    actions: vec![Action::Request {
                        slave: a,
                        req: Request::WriteRegister {
                            addr: boards::HOLD_BAUD,
                            value: boards::baud_to_reg(nb).unwrap_or(192),
                        },
                        kind: Pending::BaudChange { baud: nb },
                    }],
                }));
            }
        });
        if ui.button("Forget this board").on_hover_text("remove it from the list (no bus traffic)").clicked() {
            acts.push(Action::Forget(a));
        }
    });
}

// ---- shared blocks ------------------------------------------------------------

fn outputs_block(ui: &mut Ui, b: &BoardEntry, n: u16, prefix: &str, acts: &mut Vec<Action>) {
    let a = b.address;
    ui.horizontal_wrapped(|ui| {
        for i in 0..n {
            let st = b.cache.coil(i);
            let name = format!("{}{}", prefix, i + 1);
            if output_button(ui, &name, st).clicked() {
                acts.push(Action::write_coil(a, i, !st.unwrap_or(false), name));
            }
        }
    });
    ui.horizontal(|ui| {
        if ui.button("All on").clicked() {
            acts.push(Action::write_coils(a, 0, vec![true; n as usize], format!("all {} on", prefix)));
        }
        if ui.button("All off").clicked() {
            acts.push(Action::write_coils(a, 0, vec![false; n as usize], format!("all {} off", prefix)));
        }
        if let Some(h0) = b.cache.h(0) {
            ui.weak(format!("holding 0 = {:#06x}", h0));
        }
    });
}

fn inputs_block(ui: &mut Ui, b: &BoardEntry, n: u16, prefix: &str) {
    ui.horizontal_wrapped(|ui| {
        for i in 0..n {
            let st = b.cache.di(i).or_else(|| b.cache.i(0).map(|v| boards::bit(v, i as usize)));
            led_label(ui, st, GREEN, format!("{}{}", prefix, i + 1));
            ui.add_space(6.0);
        }
    });
}

/// Watchdog (holding 1) and debounce (holding 2) of io16 / tc4.
fn watchdog_debounce(ui: &mut Ui, b: &mut BoardEntry, acts: &mut Vec<Action>, debounce_max: f64) {
    let a = b.address;
    egui::Grid::new(("wd_db", a)).num_columns(3).show(ui, |ui| {
        ui.label("Comms watchdog").on_hover_text(
            "All outputs switch off if no command arrives for this long. 0 = off. Holding 1, 0.1 s steps.",
        );
        let cur = b.cache.h(1).map(|v| v as f64 / 10.0);
        ui.label(match b.cache.h(1) {
            Some(0) => "off".to_string(),
            Some(v) => format!("{:.1} s", v as f64 / 10.0),
            None => "--".into(),
        });
        if let Some(v) = num_edit(ui, &mut b.ui.edits, 1, cur, 0.0..=6553.5, 1, " s") {
            acts.push(Action::write_reg(a, 1, boards::io16::watchdog_reg(v), "comms watchdog"));
        }
        ui.end_row();
        ui.label("Input debounce").on_hover_text("Holding 2, ms");
        let cur = b.cache.h(2).map(|v| v as f64);
        ui.label(opt_num(cur, 0) + " ms");
        if let Some(v) = num_edit(ui, &mut b.ui.edits, 2, cur, 0.0..=debounce_max, 0, " ms") {
            acts.push(Action::write_reg(a, 2, v.round() as u16, "input debounce"));
        }
        ui.end_row();
    });
}

// ---- io16 -------------------------------------------------------------------

fn io16(ui: &mut Ui, b: &mut BoardEntry, acts: &mut Vec<Action>) {
    ui.strong("Outputs (coils 0-15)");
    outputs_block(ui, b, 16, "OUT", acts);
    ui.add_space(6.0);
    ui.strong("Inputs (discrete inputs 0-6)");
    inputs_block(ui, b, 7, "IN");
    ui.add_space(6.0);
    ui.strong("Settings");
    watchdog_debounce(ui, b, acts, boards::io16::DEBOUNCE_MAX as f64);
}

// ---- tc4 --------------------------------------------------------------------

fn tc4_tab(ui: &mut Ui, b: &mut BoardEntry, acts: &mut Vec<Action>) {
    ui.strong("Outputs (coils 0-7)");
    outputs_block(ui, b, 8, "OUT", acts);
    ui.add_space(6.0);
    ui.strong("Inputs (discrete inputs 0-7)");
    inputs_block(ui, b, 8, "IN");
    ui.add_space(6.0);
    ui.strong("Thermocouples");
    let inputs = b.cache.regs(Table::InputRegisters, 0, 13).and_then(|r| tc4::Inputs::decode(&r));
    egui::Grid::new(("tc4_temps", b.address)).striped(true).num_columns(4).show(ui, |ui| {
        ui.label("Channel");
        ui.label("Temperature");
        ui.label("Fault");
        ui.label("Cold junction");
        ui.end_row();
        for ch in 0..tc4::CHANNELS {
            ui.label(format!("TC{}", ch + 1));
            match &inputs {
                Some(i) => {
                    match i.temps[ch] {
                        Some(t) => ui.label(RichText::new(format!("{:.1} \u{b0}C", t)).size(18.0).strong()),
                        None => ui.label(RichText::new("fault").size(18.0).color(RED)),
                    };
                    if i.faults[ch] == 0 {
                        ui.colored_label(GREEN, "OK");
                    } else {
                        ui.colored_label(RED, format!("{} ({})", tc4::fault_text(i.faults[ch]), i.faults[ch]));
                    }
                    ui.label(match i.cold_junction[ch] {
                        Some(c) => format!("{:.2} \u{b0}C", c),
                        None => "not available".into(),
                    });
                }
                None => {
                    ui.label("--");
                    ui.label("--");
                    ui.label("--");
                }
            }
            ui.end_row();
        }
    });
    ui.add_space(6.0);
    ui.strong("Settings");
    watchdog_debounce(ui, b, acts, 10000.0);
}

// ---- ui2 --------------------------------------------------------------------

fn ui2_tab(ui: &mut Ui, b: &mut BoardEntry, cx: &TabCtx, acts: &mut Vec<Action>) {
    let a = b.address;
    if cx.connected && !b.ui.text_requested {
        b.ui.text_requested = true;
        acts.push(Action::read(a, Table::HoldingRegisters, ui2::HOLD_TEXT, ui2::TEXT_REGS, Pending::UiText));
    }

    ui.strong("LEDs (coils 0-7)");
    outputs_block(ui, b, 8, "LED", acts);
    ui.add_space(6.0);

    let inputs = b.cache.regs(Table::InputRegisters, 0, 14).and_then(|r| ui2::Inputs::decode(&r));
    ui.columns(2, |cols| {
        let ui = &mut cols[0];
        ui.strong("Buttons");
        egui::Grid::new(("ui2_buttons", a)).num_columns(3).show(ui, |ui| {
            for i in 0..ui2::BUTTONS {
                let st = b.cache.di(i as u16).or(inputs.as_ref().map(|x| x.buttons[i]));
                led(ui, st, GREEN);
                ui.label(format!("Button {}", i + 1));
                ui.label(inputs.as_ref().map_or("--".into(), |x| format!("{} presses", x.button_presses[i])));
                ui.end_row();
            }
        });
        let ui = &mut cols[1];
        ui.strong("Encoders");
        egui::Grid::new(("ui2_enc", a)).num_columns(4).show(ui, |ui| {
            for e in 0..ui2::ENCODERS {
                let st = b.cache.di(ui2::DISC_ENC_SWITCH + e as u16).or(inputs.as_ref().map(|x| x.encoder_switch[e]));
                led(ui, st, GREEN);
                ui.label(format!("Encoder {}", e + 1));
                ui.label(
                    RichText::new(inputs.as_ref().map_or("--".into(), |x| format!("position {}", x.encoder_pos[e])))
                        .strong(),
                );
                ui.label(
                    inputs.as_ref().map_or("--".into(), |x| format!("switch {} presses", x.encoder_switch_presses[e])),
                );
                ui.end_row();
            }
        });
        ui.add_space(6.0);
        ui.strong("Status (input 13)");
        led_label(ui, inputs.as_ref().map(|x| x.mcp_ok()), GREEN, "MCP23017 answering");
        led_label(ui, inputs.as_ref().map(|x| x.backlight_idle()), AMBER, "backlight idle (timed out)");
    });

    ui.add_space(6.0);
    ui.strong("Display, backlight and input settings");
    egui::Grid::new(("ui2_settings", a)).num_columns(3).show(ui, |ui| {
        ui.label("Display size");
        let cur = b.cache.h(ui2::HOLD_SIZE);
        let shown = cur.map_or("--".to_string(), ui2::size_name);
        let mut pick = cur;
        ComboBox::from_id_salt(("ui2_size", a)).selected_text(shown).show_ui(ui, |ui| {
            for (i, (name, _, _)) in ui2::SIZES.iter().enumerate() {
                ui.selectable_value(&mut pick, Some(i as u16), *name);
            }
        });
        if pick != cur
            && let Some(v) = pick
        {
            acts.push(Action::write_reg(a, ui2::HOLD_SIZE, v, format!("display size {}", ui2::size_name(v))));
        }
        ui.weak("holding 7");
        ui.end_row();

        let reg = ui2::HOLD_BACKLIGHT;
        ui.label("Backlight");
        let cur = b.cache.h(reg).map(|v| v as f64);
        let mut v = b.ui.backlight.or(cur).unwrap_or(0.0);
        let r = ui.add(egui::Slider::new(&mut v, 0.0..=100.0).suffix(" %").fixed_decimals(0));
        if r.changed() {
            b.ui.backlight = Some(v);
        }
        if r.drag_stopped() || (r.changed() && !r.dragged()) {
            acts.push(Action::write_reg(a, reg, v.round() as u16, "backlight".to_string()));
            b.ui.backlight = None;
        }
        ui.weak("written when you let go");
        ui.end_row();
        let rows: [(u16, &str, &str, f64, f64, &str); 4] = [
            (ui2::HOLD_IDLE_TIMEOUT, "Idle timeout", "0 = never", 0.0, 65535.0, " s"),
            (ui2::HOLD_IDLE_LEVEL, "Idle level", "backlight level when idle", 0.0, 100.0, " %"),
            (ui2::HOLD_EDGES, "Encoder edges per detent", "1-4", 1.0, 4.0, ""),
            (ui2::HOLD_DEBOUNCE, "Button debounce", "", 0.0, 65535.0, " ms"),
        ];
        for (reg, name, hint, lo, hi, unit) in rows {
            let l = ui.label(name);
            if !hint.is_empty() {
                l.on_hover_text(hint);
            }
            let cur = b.cache.h(reg).map(|v| v as f64);
            if let Some(v) = num_edit(ui, &mut b.ui.edits, reg, cur, lo..=hi, 0, unit) {
                acts.push(Action::write_reg(a, reg, v.round() as u16, name.to_lowercase()));
            }
            ui.weak(format!("holding {}", reg));
            ui.end_row();
        }
    });

    ui.add_space(6.0);
    let (size, cols, rows) = b.cache.h(ui2::HOLD_SIZE).and_then(|v| ui2::SIZES.get(v as usize)).copied().unwrap_or(ui2::SIZES[0]);
    ui.strong("Display text (holding 10-49: always 4 lines x 20 characters)");
    if (cols, rows) != (20, 4) {
        ui.weak(format!("the {} display shows lines 1-{}, columns 1-{}", size, rows, cols));
    }
    let font_id = TextStyle::Monospace.resolve(ui.style());
    let char_w = ui.ctx().fonts_mut(|f| f.glyph_width(&font_id, 'M'));
    ui.add(
        TextEdit::multiline(&mut b.ui.text)
            .font(TextStyle::Monospace)
            .desired_rows(4)
            .desired_width(char_w * 21.0 + 12.0)
            .id_salt(("ui2text", a)),
    );
    let lines: Vec<&str> = b.ui.text.lines().collect();
    if lines.len() > 4 {
        ui.colored_label(AMBER, "only the first 4 lines are sent");
    }
    for (i, l) in lines.iter().take(4).enumerate() {
        let n = l.chars().count();
        if n > 20 {
            ui.colored_label(AMBER, format!("line {} has {} characters; cut at 20", i + 1, n));
        } else if n > cols || i >= rows {
            ui.colored_label(AMBER, format!("line {} is partly off the {} display", i + 1, size));
        }
        if l.chars().any(|c| !(' '..='~').contains(&c)) {
            ui.colored_label(AMBER, format!("line {}: non-ASCII characters are sent as '?'", i + 1));
        }
    }
    ui.horizontal(|ui| {
        if ui.button("Send").on_hover_text("function 16, 40 registers").clicked() {
            acts.push(send_text(a, &b.ui.text));
        }
        if ui.button("Read").on_hover_text("load the text the board holds").clicked() {
            acts.push(Action::read(a, Table::HoldingRegisters, ui2::HOLD_TEXT, ui2::TEXT_REGS, Pending::UiText));
        }
        if ui.button("Test pattern").clicked() {
            b.ui.text = ui2::test_pattern().join("\n");
            acts.push(send_text(a, &b.ui.text));
        }
        if ui.button("Clear").clicked() {
            b.ui.text.clear();
            acts.push(send_text(a, ""));
        }
    });
}

fn send_text(slave: u8, text: &str) -> Action {
    let lines = ui2::editor_lines(text);
    let refs: Vec<&str> = lines.iter().map(|s| s.as_str()).collect();
    Action::write_regs(slave, ui2::HOLD_TEXT, ui2::pack_display(&refs), "display text".to_string())
}

// ---- bat1 -------------------------------------------------------------------

fn bat1_tab(ui: &mut Ui, b: &mut BoardEntry, acts: &mut Vec<Action>) {
    let a = b.address;
    let inp = b.cache.regs(Table::InputRegisters, 0, 14).and_then(|r| bat1::Inputs::decode(&r));
    let i = inp.as_ref();

    ui.horizontal_wrapped(|ui| {
        big_value(ui, "Voltage", i.map_or("--".into(), |x| format!("{:.3} V", x.volts())), None);
        ui.add_space(10.0);
        let col = i.map(|x| if x.current_ca > 0 { GREEN } else if x.current_ca < 0 { AMBER } else { GREY });
        big_value(ui, "Current (+ = charging)", i.map_or("--".into(), |x| format!("{:+.2} A", x.amps())), col);
        ui.add_space(10.0);
        big_value(ui, "Power", i.map_or("--".into(), |x| format!("{:+} W", x.power_w)), None);
        ui.add_space(10.0);
        big_value(ui, "Remaining", i.map_or("--".into(), |x| format!("{:.2} Ah", x.remaining_ah())), None);
        ui.add_space(10.0);
        big_value(ui, "Time to empty", bat1::minutes_text(i.and_then(|x| x.time_to_empty_min)), None);
        ui.add_space(10.0);
        big_value(ui, "Time to full", bat1::minutes_text(i.and_then(|x| x.time_to_full_min)), None);
    });
    ui.horizontal(|ui| {
        ui.label("State of charge");
        let soc = i.map(|x| x.soc_percent());
        let col = match soc {
            Some(s) if s < 20.0 => RED,
            Some(s) if s < 50.0 => AMBER,
            _ => GREEN,
        };
        ui.add(
            ProgressBar::new(soc.map_or(0.0, |s| (s / 100.0) as f32))
                .desired_width(320.0)
                .fill(col)
                .text(soc.map_or("--".into(), |s| format!("{:.1} %", s))),
        );
    });
    ui.horizontal_wrapped(|ui| {
        for (n, t) in ["NTC1", "NTC2"].iter().enumerate() {
            let s = match i {
                None => "--".into(),
                Some(x) => match x.ntc[n] {
                    Some(c) => format!("{:.1} \u{b0}C", c),
                    None => "open or shorted".into(),
                },
            };
            ui.label(format!("{}: {}", t, s));
            ui.separator();
        }
        ui.label(format!("Shunt: {}", i.map_or("--".into(), |x| format!("{:+.2} mV", x.shunt_mv()))))
            .on_hover_text("after the offset; input 12, 0.01 mV");
        ui.separator();
        ui.label(format!(
            "Hours since full: {}",
            match i {
                None => "--".into(),
                Some(x) => x.hours_since_full.map_or("never".into(), |h| h.to_string()),
            }
        ));
    });

    ui.add_space(6.0);
    ui.columns(2, |cols| {
        let ui = &mut cols[0];
        ui.strong("Alarms (discrete inputs 0-6)");
        for (n, name) in bat1::ALARM_NAMES.iter().enumerate() {
            let st = b.cache.di(n as u16).or(i.map(|x| x.alarm(n)));
            led_label(ui, st, RED, format!("{}: {}", n, name));
        }
        let ui = &mut cols[1];
        ui.strong("Status (input 11)");
        for (n, name) in bat1::STATUS_NAMES.iter().enumerate() {
            led_label(ui, i.map(|x| x.status_bit(n)), GREEN, *name);
        }
    });

    ui.add_space(6.0);
    ui.strong("Outputs");
    egui::Grid::new(("bat1_outputs", a)).striped(true).num_columns(4).show(ui, |ui| {
        ui.label("Coil (manual)");
        ui.label("Driven");
        ui.label("Mode (holding 18-25)");
        ui.label("");
        ui.end_row();
        for n in 0..bat1::OUTPUTS {
            let name = format!("OUT{}", n + 1);
            let st = b.cache.coil(n as u16);
            if output_button(ui, &name, st).clicked() {
                acts.push(Action::write_coil(a, n as u16, !st.unwrap_or(false), name.clone()));
            }
            led(ui, i.map(|x| x.output(n)), GREEN).on_hover_text("input 10: output as driven");
            let reg = bat1::HOLD_OUT_MODE + n as u16;
            let cur = b.cache.h(reg).map(bat1::OutputMode::decode);
            let text = cur.map_or("--".into(), |m| format!("{} ({})", m.label(), m.encode()));
            ComboBox::from_id_salt(("bat1_mode", a, n)).width(300.0).selected_text(text).show_ui(ui, |ui| {
                for m in bat1::OutputMode::all() {
                    if ui.selectable_label(cur == Some(m), format!("{} ({})", m.label(), m.encode())).clicked() {
                        acts.push(Action::write_reg(a, reg, m.encode(), format!("{} mode", name)));
                    }
                }
            });
            if cur.is_some_and(|m| m != bat1::OutputMode::Manual) {
                ui.weak("follows its alarm; the coil has no effect");
            } else {
                ui.label("");
            }
            ui.end_row();
        }
    });

    ui.add_space(6.0);
    ui.strong("Settings (holding 1-17, saved in flash)");
    egui::Grid::new(("bat1_settings", a)).striped(true).num_columns(5).show(ui, |ui| {
        ui.label("Setting");
        ui.label("Board value");
        ui.label("New value");
        ui.label("Default");
        ui.label("");
        ui.end_row();
        for d in bat1::SETTINGS.iter() {
            let label = ui.label(d.name);
            label.on_hover_text(format!("holding {}", d.addr));
            let cur = b.cache.h(d.addr).map(|r| d.to_value(r));
            let dec = d.decimals();
            ui.label(format!("{} {}", opt_num(cur, dec), d.unit));
            let (lo, hi) = if d.signed {
                (-32768.0 * d.scale, 32767.0 * d.scale)
            } else {
                (0.0, 65535.0 * d.scale)
            };
            let suffix = format!(" {}", d.unit);
            if let Some(v) = num_edit(ui, &mut b.ui.edits, d.addr, cur, lo..=hi, dec, &suffix) {
                match d.to_raw(v) {
                    Some(raw) if d.calibration => acts.push(Action::Confirm(Confirm {
                        title: "Change calibration".into(),
                        text: format!(
                            "{} is a calibration value.\nWrite {:.*} {} (raw {}) to holding {}?",
                            d.name, dec, v, d.unit, raw as i16, d.addr
                        ),
                        ok_label: "Write".into(),
                        actions: vec![Action::write_reg(a, d.addr, raw, d.name)],
                    })),
                    Some(raw) => acts.push(Action::write_reg(a, d.addr, raw, d.name)),
                    None => acts.push(Action::Status(format!("{}: value out of range", d.name), true)),
                }
            }
            ui.weak(format!("{:.*} {}", dec, d.default_value(), d.unit));
            if d.calibration {
                ui.colored_label(AMBER, "calibration");
            } else {
                ui.label("");
            }
            ui.end_row();
        }
    });

    ui.add_space(6.0);
    ui.strong("Commands (holding 26) and state of charge (holding 27)");
    ui.horizontal_wrapped(|ui| {
        for c in [bat1::Command::ZeroCurrent, bat1::Command::SetFull, bat1::Command::SaveSoc, bat1::Command::LoadDefaults] {
            let r = ui.button(c.label()).on_hover_text(c.warning());
            if r.clicked() {
                let act = Action::write_reg(a, bat1::HOLD_COMMAND, c.code(), c.label());
                if c.is_destructive() {
                    acts.push(Action::Confirm(Confirm {
                        title: c.label().into(),
                        text: c.warning().into(),
                        ok_label: c.label().into(),
                        actions: vec![act],
                    }));
                } else {
                    acts.push(act);
                }
            }
        }
    });
    ui.horizontal(|ui| {
        ui.label("Set state of charge to");
        ui.add(egui::DragValue::new(&mut b.ui.soc_set).range(0.0..=100.0).speed(0.1).fixed_decimals(1).suffix(" %"));
        if ui.button("Set SoC...").clicked() {
            match bat1::soc_reg(b.ui.soc_set) {
                Some(raw) => acts.push(Action::Confirm(Confirm {
                    title: "Set state of charge".into(),
                    text: format!("Overwrite the state of charge with {:.1} %?", b.ui.soc_set),
                    ok_label: "Set".into(),
                    actions: vec![Action::write_reg(a, bat1::HOLD_SOC, raw, "state of charge")],
                })),
                None => acts.push(Action::Status("state of charge must be 0-100 %".into(), true)),
            }
        }
        if let Some(s) = b.cache.h(bat1::HOLD_SOC) {
            ui.weak(format!("holding 27 = {:.1} %", s as f64 / 10.0));
        }
    });
}

// ---- ac2 --------------------------------------------------------------------

fn ac2_tab(ui: &mut Ui, b: &mut BoardEntry, acts: &mut Vec<Action>) {
    let a = b.address;
    let inp = b.cache.regs(Table::InputRegisters, 0, ac2::INPUTS).and_then(|r| ac2::Inputs::decode(&r));
    let i = inp.as_ref();
    let flags: Vec<Option<bool>> =
        (0..ac2::FLAGS).map(|n| b.cache.di(n as u16).or(i.map(|x| x.flag(n)))).collect();
    let flag = |n: usize| flags[n];

    ui.horizontal_wrapped(|ui| {
        let f = i.map_or("--".into(), |x| if x.freq_x100 == 0 { "--".into() } else { format!("{:.2} Hz", x.freq_hz()) });
        big_value(ui, "Frequency", f, if flag(11) == Some(true) { Some(RED) } else { None });
        ui.add_space(10.0);
        let ph = i.map_or("--".into(), |x| {
            if x.present(0) && x.present(1) { format!("{:+.1}\u{b0}", x.phase_deg()) } else { "--".into() }
        });
        big_value(ui, "Phase of L2 against L1", ph, if flag(6) == Some(true) { Some(AMBER) } else { None });
        ui.add_space(10.0);
        big_value(ui, "Neutral current", i.map_or("--".into(), |x| format!("{:.2} A", x.neutral_amps())), None);
        ui.add_space(10.0);
        let p = i.map(|x| x.power_w[0] as i32 + x.power_w[1] as i32);
        big_value(ui, "Total power", p.map_or("--".into(), |p| format!("{} W", p)), None);
        ui.add_space(10.0);
        big_value(ui, "Total energy", i.map_or("--".into(), |x| format!("{:.3} kWh", x.kwh(2))), Some(BLUE));
        ui.add_space(10.0);
        big_value(ui, "12 V supply", i.map_or("--".into(), |x| format!("{:.2} V", x.supply_volts())), None);
    });

    ui.add_space(6.0);
    // voltage colour: grey = absent, amber = under/over-voltage or over-current, green = fine
    let leg_color = |leg: usize| -> Option<Color32> {
        let x = i?;
        if !x.present(leg) {
            return Some(GREY);
        }
        let bad = [2 + 2 * leg, 3 + 2 * leg, 12 + leg].iter().any(|&n| x.flag(n));
        Some(if bad { AMBER } else { GREEN })
    };
    let big = |t: String, c: Option<Color32>| {
        let r = RichText::new(t).size(18.0).strong();
        match c {
            Some(c) => r.color(c),
            None => r,
        }
    };
    let red_if = |n: usize| if flag(n) == Some(true) { Some(RED) } else { None };
    egui::Grid::new(("ac2_legs", a)).striped(true).num_columns(3).min_col_width(140.0).show(ui, |ui| {
        ui.label("");
        ui.strong("L1");
        ui.strong("L2");
        ui.end_row();
        ui.label("Present (20 V or more)");
        for leg in 0..2 {
            led(ui, flag(leg), GREEN);
        }
        ui.end_row();
        ui.label("Voltage");
        for leg in 0..2 {
            ui.label(big(i.map_or("--".into(), |x| format!("{:.1} V", x.volts(leg))), leg_color(leg)));
        }
        ui.end_row();
        ui.label("Current");
        for leg in 0..2 {
            ui.label(big(i.map_or("--".into(), |x| format!("{:.2} A", x.amps(leg))), red_if(12 + leg)));
        }
        ui.end_row();
        ui.label("Real power").on_hover_text("+ = taken from the line; negative = fed back, or the CT is on backwards");
        for leg in 0..2 {
            ui.label(big(i.map_or("--".into(), |x| format!("{} W", x.power_w[leg])), red_if(14 + leg)));
        }
        ui.end_row();
        ui.label("Apparent power");
        for leg in 0..2 {
            ui.label(i.map_or("--".into(), |x| format!("{} VA", x.apparent_va[leg])));
        }
        ui.end_row();
        ui.label("Power factor").on_hover_text("sign = direction of the real power; 0 below 5 VA");
        for leg in 0..2 {
            ui.label(i.map_or("--".into(), |x| format!("{:+.3}", x.pf(leg))));
        }
        ui.end_row();
        ui.label("Energy (imported)");
        for leg in 0..2 {
            ui.label(i.map_or("--".into(), |x| format!("{:.3} kWh ({} Wh)", x.kwh(leg), x.energy_wh[leg])));
        }
        ui.end_row();
        ui.label("Min / max voltage").on_hover_text("since power-up or the last reset, while the leg is present");
        for leg in 0..2 {
            ui.label(i.map_or("--".into(), |x| format!("{} / {} V", opt_num(x.v_min(leg), 1), opt_num(x.v_max(leg), 1))));
        }
        ui.end_row();
    });
    if let Some(x) = i {
        ui.weak(format!("measurement windows completed: {} (input 21, wraps)", x.windows));
    }

    ui.add_space(6.0);
    ui.strong("Status (input 0, discrete inputs 0-15)");
    ui.columns(2, |cols| {
        for (n, name) in ac2::FLAG_NAMES.iter().enumerate() {
            let col = match ac2::flag_kind(n) {
                ac2::FlagKind::Good => GREEN,
                ac2::FlagKind::Warning => AMBER,
                ac2::FlagKind::Fault => RED,
            };
            led_label(&mut cols[n / 8], flag(n), col, format!("{}: {}", n, name));
        }
    });

    ui.add_space(6.0);
    ui.strong("Settings (holding 0-12, saved in flash)");
    egui::Grid::new(("ac2_settings", a)).striped(true).num_columns(5).show(ui, |ui| {
        ui.label("Setting");
        ui.label("Board value");
        ui.label("New value");
        ui.label("Default");
        ui.label("");
        ui.end_row();
        for s in ac2::SETTINGS.iter() {
            let d = &s.def;
            let dec = d.decimals();
            ui.label(d.name).on_hover_text(format!(
                "holding {}, {:.*} to {:.*} {}",
                d.addr,
                dec,
                s.min_value(),
                dec,
                s.max_value(),
                d.unit
            ));
            let cur = b.cache.h(d.addr).map(|r| d.to_value(r));
            ui.label(format!("{} {}", opt_num(cur, dec), d.unit));
            let suffix = format!(" {}", d.unit);
            if let Some(v) = num_edit(ui, &mut b.ui.edits, d.addr, cur, s.min_value()..=s.max_value(), dec, &suffix) {
                match s.to_raw(v) {
                    Some(raw) if d.calibration => acts.push(Action::Confirm(Confirm {
                        title: "Change calibration".into(),
                        text: format!(
                            "{} is a calibration value.\nWrite {:.*} {} (raw {}) to holding {}?",
                            d.name,
                            dec,
                            v,
                            d.unit,
                            if d.signed { boards::s16(raw) as i32 } else { raw as i32 },
                            d.addr
                        ),
                        ok_label: "Write".into(),
                        actions: vec![Action::write_reg(a, d.addr, raw, d.name)],
                    })),
                    Some(raw) => acts.push(Action::write_reg(a, d.addr, raw, d.name)),
                    None => acts.push(Action::Status(format!("{}: value out of range", d.name), true)),
                }
            }
            ui.weak(format!("{:.*} {}", dec, d.default_value(), d.unit));
            if d.calibration {
                ui.colored_label(AMBER, "calibration");
            } else {
                ui.label("");
            }
            ui.end_row();
        }
    });

    ui.add_space(6.0);
    ui.strong("Commands (holding 13)");
    ui.horizontal_wrapped(|ui| {
        for c in [ac2::Command::ResetEnergy, ac2::Command::ResetMinMax] {
            if ui.button(c.label()).on_hover_text(c.warning()).clicked() {
                let act = Action::write_reg(a, ac2::HOLD_COMMAND, c.code(), c.label());
                if c.is_destructive() {
                    acts.push(Action::Confirm(Confirm {
                        title: c.label().into(),
                        text: c.warning().into(),
                        ok_label: c.label().into(),
                        actions: vec![act],
                    }));
                } else {
                    acts.push(act);
                }
            }
        }
    });
}

// ---- dc3 --------------------------------------------------------------------

fn dc3_tab(ui: &mut Ui, b: &mut BoardEntry, acts: &mut Vec<Action>) {
    let a = b.address;
    let inp = b.cache.regs(Table::InputRegisters, 0, dc3::INPUTS).and_then(|r| dc3::Inputs::decode(&r));
    let i = inp.as_ref();
    // status bits from the discrete inputs when read, else from the input registers
    let flags: Vec<Vec<Option<bool>>> = (0..dc3::CHANNELS)
        .map(|k| {
            (0..dc3::STATUS_BITS)
                .map(|n| b.cache.di((8 * k + n) as u16).or(i.map(|x| x.ch[k].flag(n))))
                .collect()
        })
        .collect();

    let avg = b.cache.h(dc3::HOLD_AVG);
    ui.horizontal_wrapped(|ui| {
        let total = i.map(|x| x.ch.iter().map(|c| c.watts()).sum::<f64>());
        big_value(ui, "Sum of the powers", total.map_or("--".into(), |p| format!("{:.1} W", p)), None);
        ui.add_space(10.0);
        big_value(ui, "Readings completed", i.map_or("--".into(), |x| x.readings.to_string()), None);
        ui.add_space(10.0);
        let rate = avg.map_or("--".into(), |v| format!("{} averages, {:.0} ms a reading", v, dc3::reading_ms(v)));
        big_value(ui, "Averaging", rate, None);
    });

    ui.add_space(6.0);
    let big = |t: String, c: Option<Color32>| {
        let r = RichText::new(t).size(18.0).strong();
        match c {
            Some(c) => r.color(c),
            None => r,
        }
    };
    // a channel's value: "--" when not read, "off" when not in use, "no chip" when not answering
    let val = |k: usize, f: &dyn Fn(&dc3::Channel) -> String| -> String {
        match i {
            None => "--".into(),
            Some(x) if !x.ch[k].in_use() => "off".into(),
            Some(x) if !x.ch[k].answering() => "no chip".into(),
            Some(x) => f(&x.ch[k]),
        }
    };
    let flag = |k: usize, n: usize| flags[k][n] == Some(true);
    egui::Grid::new(("dc3_channels", a)).striped(true).num_columns(4).min_col_width(140.0).show(ui, |ui| {
        ui.label("");
        for k in 0..dc3::CHANNELS {
            ui.strong(format!("CH{}", k + 1));
        }
        ui.end_row();
        ui.label("INA228").on_hover_text("CH1 0x40, CH2 0x41, CH3 0x44");
        for k in 0..dc3::CHANNELS {
            match i.map(|x| &x.ch[k]) {
                None => {
                    ui.label("--");
                }
                Some(c) if !c.in_use() => {
                    ui.colored_label(GREY, "not in use");
                }
                Some(c) if !c.answering() => {
                    ui.colored_label(RED, "not answering");
                }
                Some(_) => {
                    ui.colored_label(GREEN, "answering");
                }
            }
        }
        ui.end_row();
        ui.label("Voltage (IN)").on_hover_text("reads about 0 V with the shunt in the negative wire");
        for k in 0..dc3::CHANNELS {
            let c = if flag(k, 2) || flag(k, 3) { Some(AMBER) } else { None };
            ui.label(big(val(k, &|c| format!("{:.2} V", c.volts())), c));
        }
        ui.end_row();
        ui.label("Current").on_hover_text("+ = IN to OUT (forward)");
        for k in 0..dc3::CHANNELS {
            let c = if flag(k, 7) { Some(RED) } else { None };
            ui.label(big(val(k, &|c| format!("{:+.3} A", c.amps())), c));
        }
        ui.end_row();
        ui.label("Power").on_hover_text("voltage (own, or the channel set in 'Voltage for power') x current");
        for k in 0..dc3::CHANNELS {
            ui.label(big(val(k, &|c| format!("{:+.1} W", c.watts())), None));
        }
        ui.end_row();
        ui.label("Energy forward / reverse");
        for k in 0..dc3::CHANNELS {
            ui.label(i.map_or("--".into(), |x| format!("{} / {} Wh", x.ch[k].energy_wh[0], x.ch[k].energy_wh[1])));
        }
        ui.end_row();
        ui.label("Charge forward / reverse");
        for k in 0..dc3::CHANNELS {
            ui.label(i.map_or("--".into(), |x| format!("{:.3} / {:.3} Ah", x.ch[k].ah(0), x.ch[k].ah(1))));
        }
        ui.end_row();
        ui.label("Shunt voltage").on_hover_text("after the offset; +/-163.84 mV full scale");
        for k in 0..dc3::CHANNELS {
            ui.label(val(k, &|c| format!("{:+.2} mV", c.shunt_mv())));
        }
        ui.end_row();
        ui.label("Over-current events").on_hover_text("counted by the INA228's own limit, on single 1 ms conversions");
        for k in 0..dc3::CHANNELS {
            let c = if flag(k, 1) { RED } else { ui.visuals().text_color() };
            ui.colored_label(c, i.map_or("--".into(), |x| x.ch[k].oc_events.to_string()));
        }
        ui.end_row();
    });

    ui.add_space(6.0);
    ui.strong("Status (inputs 0 / 16 / 32, discrete inputs 0-23)");
    ui.columns(dc3::CHANNELS, |cols| {
        for (k, col) in cols.iter_mut().enumerate() {
            col.label(format!("CH{}", k + 1));
            for (n, name) in dc3::STATUS_NAMES.iter().enumerate() {
                let c = match dc3::status_kind(n) {
                    dc3::StatusKind::Good => GREEN,
                    dc3::StatusKind::Info => BLUE,
                    dc3::StatusKind::Warning => AMBER,
                    dc3::StatusKind::Fault => RED,
                };
                led_label(col, flags[k][n], c, format!("{}: {}", 8 * k + n, name));
            }
        }
    });

    ui.add_space(6.0);
    ui.strong("Settings (holding 0-30, saved in flash)");
    ui.horizontal(|ui| {
        ui.label("Averages per reading (holding 30, all channels)");
        let cur = avg.map_or("--".to_string(), |v| v.to_string());
        ComboBox::from_id_salt(("dc3_avg", a)).selected_text(cur).show_ui(ui, |ui| {
            for v in dc3::AVERAGES {
                let text = format!("{} ({:.0} ms)", v, dc3::reading_ms(v));
                if ui.selectable_label(avg == Some(v), text).clicked() && avg != Some(v) {
                    acts.push(Action::write_reg(a, dc3::HOLD_AVG, v, "averages"));
                }
            }
        });
        ui.weak(format!("default {}", dc3::AVG_DEFAULT));
    });
    for k in 0..dc3::CHANNELS {
        let base = k as u16 * dc3::CH_REGS;
        egui::CollapsingHeader::new(format!("CH{} settings (holding {}-{})", k + 1, base, base + 9))
            .id_salt(("dc3_set", a, k))
            .show(ui, |ui| {
                egui::Grid::new(("dc3_settings", a, k)).striped(true).num_columns(5).show(ui, |ui| {
                    ui.label("Setting");
                    ui.label("Board value");
                    ui.label("New value");
                    ui.label("Default");
                    ui.label("");
                    ui.end_row();
                    for n in 0..dc3::CH_REGS as usize {
                        let s = dc3::setting(k, n).expect("setting");
                        let d = &s.def;
                        let dec = d.decimals();
                        ui.label(d.name).on_hover_text(format!(
                            "holding {}, {:.*} to {:.*} {}",
                            d.addr,
                            dec,
                            s.min_value(),
                            dec,
                            s.max_value(),
                            d.unit
                        ));
                        let cur = b.cache.h(d.addr).map(|r| d.to_value(r));
                        ui.label(format!("{} {}", opt_num(cur, dec), d.unit));
                        let suffix = format!(" {}", d.unit);
                        if let Some(v) =
                            num_edit(ui, &mut b.ui.edits, d.addr, cur, s.min_value()..=s.max_value(), dec, &suffix)
                        {
                            let what = format!("CH{} {}", k + 1, d.name);
                            match s.to_raw(v) {
                                Some(raw) if d.calibration => acts.push(Action::Confirm(Confirm {
                                    title: "Change calibration".into(),
                                    text: format!(
                                        "CH{} {} is a calibration value.\nWrite {:.*} {} (raw {}) to holding {}?",
                                        k + 1,
                                        d.name,
                                        dec,
                                        v,
                                        d.unit,
                                        if d.signed { boards::s16(raw) as i32 } else { raw as i32 },
                                        d.addr
                                    ),
                                    ok_label: "Write".into(),
                                    actions: vec![Action::write_reg(a, d.addr, raw, what)],
                                })),
                                Some(raw) => acts.push(Action::write_reg(a, d.addr, raw, what)),
                                None => acts.push(Action::Status(format!("{}: value out of range", what), true)),
                            }
                        }
                        ui.weak(format!("{:.*} {}", dec, d.default_value(), d.unit));
                        if d.calibration {
                            ui.colored_label(AMBER, "calibration");
                        } else {
                            ui.label("");
                        }
                        ui.end_row();
                    }
                });
            });
    }

    ui.add_space(6.0);
    ui.strong("Commands (holding 31)");
    let mut command = |ui: &mut Ui, c: dc3::Command| {
        if ui.button(c.label()).on_hover_text(c.warning()).clicked() {
            let act = Action::write_reg(a, dc3::HOLD_COMMAND, c.code(), c.label());
            if c.is_destructive() {
                acts.push(Action::Confirm(Confirm {
                    title: c.label(),
                    text: c.warning(),
                    ok_label: c.label(),
                    actions: vec![act],
                }));
            } else {
                acts.push(act);
            }
        }
    };
    ui.horizontal_wrapped(|ui| {
        for k in 0..dc3::CHANNELS as u8 {
            command(ui, dc3::Command::Zero(k));
        }
    });
    ui.horizontal_wrapped(|ui| {
        for k in 0..dc3::CHANNELS as u8 {
            command(ui, dc3::Command::Reset(k));
        }
        command(ui, dc3::Command::ResetAll);
    });
    ui.horizontal_wrapped(|ui| {
        command(ui, dc3::Command::ClearOverCurrent);
        command(ui, dc3::Command::Defaults);
    });
}

// ---- level16 ----------------------------------------------------------------

fn tank_text(t: u16) -> String {
    if t == 0 { "none".into() } else { format!("tank {}", t) }
}

fn level16_tab(ui: &mut Ui, b: &mut BoardEntry, acts: &mut Vec<Action>) {
    let a = b.address;
    let inputs = b.cache.regs(Table::InputRegisters, 0, level16::INPUTS).and_then(|r| level16::Inputs::decode(&r));
    let settings = b
        .cache
        .regs(Table::HoldingRegisters, 0, level16::SETTINGS as u16)
        .and_then(|r| level16::Settings::decode(&r));
    let i = inputs.as_ref();

    ui.horizontal_wrapped(|ui| {
        for k in 0..level16::TANKS {
            let level = i.map(|x| x.level[k]);
            let count = i.map(|x| x.count[k]);
            let fault = i.is_some_and(|x| x.tank_fault[k]);
            ui.vertical(|ui| {
                let text = match (level, count) {
                    (_, Some(0)) => "no probes".into(),
                    (Some(l), Some(n)) => format!("{} / {}", l, n),
                    _ => "--".into(),
                };
                big_value(ui, &format!("Tank {} (input {} / {})", k + 1, 3 + k, 7 + k), text, Some(if fault { RED } else { BLUE }));
                let frac = match (level, count) {
                    (Some(l), Some(n)) if n > 0 => l as f32 / n as f32,
                    _ => 0.0,
                };
                ui.add(ProgressBar::new(frac).desired_width(150.0).fill(if fault { RED } else { BLUE }));
                if fault {
                    ui.colored_label(RED, "probe-order fault");
                } else {
                    ui.label("");
                }
            });
            ui.add_space(14.0);
        }
    });
    ui.add_space(4.0);
    ui.weak(
        "In a tank the lowest-numbered probe is the bottom one; level = its probes wet from the bottom \
         without a gap. Fault = wet above a dry probe of its tank for longer than the slosh delay. \
         Bar: raw swing; red line = wet threshold, amber line = dry again (hysteresis).",
    );
    egui::Grid::new(("level16_probes", a)).striped(true).num_columns(8).show(ui, |ui| {
        ui.label("Probe");
        ui.label("Tank (holding 16-31)");
        ui.label("Wet");
        ui.label("Changing");
        ui.label("Fault");
        ui.label("Raw swing (input 12-27)");
        ui.label("Counts");
        ui.label("Threshold (holding 0-15)");
        ui.end_row();
        for p in 0..level16::PROBES {
            let tank = settings.map(|s| s.tanks[p]);
            let used = tank.is_none_or(|t| t != 0);
            let name = RichText::new(format!("{}", p + 1));
            ui.label(if used { name.strong() } else { name.weak() });
            let reg = level16::HOLD_TANK + p as u16;
            ComboBox::from_id_salt(("level16_tank", a, p))
                .selected_text(tank.map_or("--".into(), tank_text))
                .show_ui(ui, |ui| {
                    for t in 0..=level16::TANKS as u16 {
                        if ui.selectable_label(tank == Some(t), tank_text(t)).clicked() && tank != Some(t) {
                            acts.push(Action::write_reg(a, reg, t, format!("tank of probe {}", p + 1)));
                        }
                    }
                });
            led(ui, i.map(|x| x.wet[p]), BLUE);
            led(ui, i.map(|x| x.changing[p]), AMBER);
            led(ui, i.map(|x| x.fault[p]), RED);
            let thr = settings.map(|s| s.thresholds[p]);
            let dry = settings.map(|s| s.dry_threshold(p));
            swing_bar(ui, i.map(|x| x.swing[p]), thr, dry, i.is_some_and(|x| x.wet[p]), level16::ADC_MAX);
            ui.label(if !used {
                "not sampled".into()
            } else {
                i.map_or("--".into(), |x| format!("{:4} ({:.2} Vpp)", x.swing[p], level16::counts_to_vpp(x.swing[p])))
            });
            let reg = level16::HOLD_THRESHOLD + p as u16;
            let range = level16::THRESHOLD_MIN as f64..=level16::ADC_MAX as f64;
            if let Some(v) = num_edit(ui, &mut b.ui.edits, reg, thr.map(|t| t as f64), range, 0, "") {
                acts.push(Action::write_reg(a, reg, v.round() as u16, format!("threshold {}", p + 1)));
            }
            ui.end_row();
        }
    });
    ui.horizontal(|ui| {
        ui.label("Set all thresholds to");
        ui.add(
            egui::DragValue::new(&mut b.ui.all_thresholds)
                .range(level16::THRESHOLD_MIN as f64..=level16::ADC_MAX as f64)
                .speed(1.0)
                .fixed_decimals(0),
        );
        if ui.button("Write all 16").on_hover_text("function 16, holding 0-15").clicked() {
            let v = b.ui.all_thresholds.round() as u16;
            acts.push(Action::write_regs(a, level16::HOLD_THRESHOLD, vec![v; level16::PROBES], "all thresholds"));
        }
    });

    ui.add_space(6.0);
    ui.strong("Settings");
    egui::Grid::new(("level16_settings", a)).num_columns(5).show(ui, |ui| {
        use level16::*;
        let rows = [
            (HOLD_HYSTERESIS, "Hysteresis (dry again below this % of the threshold)", HYSTERESIS_MIN, HYSTERESIS_MAX, 0, " %", 1.0, DEFAULT_HYSTERESIS),
            (HOLD_SLOSH, "Slosh delay", 0, u16::MAX, 1, " s", 0.1, DEFAULT_SLOSH),
            (HOLD_DRIVE_HZ, "Drive frequency", DRIVE_HZ_MIN, DRIVE_HZ_MAX, 0, " Hz", 1.0, DEFAULT_DRIVE_HZ),
        ];
        for (reg, name, lo, hi, dec, unit, scale, default) in rows {
            ui.label(name);
            let cur = b.cache.h(reg).map(|v| v as f64 * scale);
            ui.label(opt_num(cur, dec) + unit);
            let range = lo as f64 * scale..=hi as f64 * scale;
            if let Some(v) = num_edit(ui, &mut b.ui.edits, reg, cur, range, dec, unit) {
                acts.push(Action::write_reg(a, reg, (v / scale).round() as u16, name.to_lowercase()));
            }
            ui.weak(format!("default {:.*}{}", dec, default as f64 * scale, unit));
            ui.weak(format!("holding {}", reg));
            ui.end_row();
        }
    });
    ui.weak("Holding 0-34 are saved in flash 2 s after the last change.");

    ui.add_space(6.0);
    ui.strong("Command (holding 35)");
    let warning = "Every setting back to its default: thresholds 300, probes 1-4 tank 1, 5-8 tank 2, \
                   9-12 tank 3, 13-16 tank 4, hysteresis 70 %, slosh delay 2 s, drive 1000 Hz (saved).";
    if ui.button("Load default settings").on_hover_text(warning).clicked() {
        acts.push(Action::Confirm(Confirm {
            title: "Load default settings".into(),
            text: warning.into(),
            ok_label: "Load default settings".into(),
            actions: vec![Action::write_reg(a, level16::HOLD_COMMAND, level16::CMD_DEFAULTS, "load default settings")],
        }));
    }
}

// ---- fresh2 -----------------------------------------------------------------

fn kind_color(k: dc3::StatusKind) -> Color32 {
    match k {
        dc3::StatusKind::Good => GREEN,
        dc3::StatusKind::Info => BLUE,
        dc3::StatusKind::Warning => AMBER,
        dc3::StatusKind::Fault => RED,
    }
}

/// One row of a settings grid (name, board value, editor, default, calibration
/// mark), as on ac2 / dc3. Calibration rows ask before writing.
fn setting_row(ui: &mut Ui, b: &mut BoardEntry, s: &fresh2::Setting, what: &str, acts: &mut Vec<Action>) {
    let a = b.address;
    let d = &s.def;
    let dec = d.decimals();
    ui.label(d.name).on_hover_text(format!(
        "holding {}, {:.*} to {:.*} {}",
        d.addr,
        dec,
        s.min_value(),
        dec,
        s.max_value(),
        d.unit
    ));
    let cur = b.cache.h(d.addr).map(|r| d.to_value(r));
    ui.label(format!("{} {}", opt_num(cur, dec), d.unit));
    let suffix = if d.unit.is_empty() { String::new() } else { format!(" {}", d.unit) };
    if let Some(v) = num_edit(ui, &mut b.ui.edits, d.addr, cur, s.min_value()..=s.max_value(), dec, &suffix) {
        match s.to_raw(v) {
            Some(raw) if d.calibration => acts.push(Action::Confirm(Confirm {
                title: "Change calibration".into(),
                text: format!(
                    "{} is a calibration value.\nWrite {:.*} {} (raw {}) to holding {}?",
                    what,
                    dec,
                    v,
                    d.unit,
                    if d.signed { boards::s16(raw) as i32 } else { raw as i32 },
                    d.addr
                ),
                ok_label: "Write".into(),
                actions: vec![Action::write_reg(a, d.addr, raw, what)],
            })),
            Some(raw) => acts.push(Action::write_reg(a, d.addr, raw, what)),
            None => acts.push(Action::Status(format!("{}: value out of range", what), true)),
        }
    }
    ui.weak(format!("{:.*} {}", dec, d.default_value(), d.unit));
    if d.calibration {
        ui.colored_label(AMBER, "calibration");
    } else {
        ui.label("");
    }
    ui.end_row();
}

/// A settings-grid row for a register that takes one of a few values.
#[allow(clippy::too_many_arguments)]
fn choice_row(
    ui: &mut Ui,
    b: &BoardEntry,
    reg: u16,
    name: &str,
    hint: &str,
    options: &[(u16, String)],
    default: u16,
    acts: &mut Vec<Action>,
) {
    let a = b.address;
    let text = |v: u16| options.iter().find(|o| o.0 == v).map_or(format!("? ({})", v), |o| o.1.clone());
    let l = ui.label(name);
    l.on_hover_text(format!("holding {}{}{}", reg, if hint.is_empty() { "" } else { ": " }, hint));
    let cur = b.cache.h(reg);
    ui.label(cur.map_or("--".into(), text));
    ComboBox::from_id_salt(("fresh2_choice", a, reg)).selected_text(cur.map_or("--".into(), text)).show_ui(ui, |ui| {
        for (v, label) in options {
            if ui.selectable_label(cur == Some(*v), label).clicked() && cur != Some(*v) {
                acts.push(Action::write_reg(a, reg, *v, format!("{}: {}", name.to_lowercase(), label)));
            }
        }
    });
    ui.weak(text(default));
    ui.label("");
    ui.end_row();
}

fn settings_header(ui: &mut Ui) {
    ui.label("Setting");
    ui.label("Board value");
    ui.label("New value");
    ui.label("Default");
    ui.label("");
    ui.end_row();
}

/// A level-panel lamp: steady, blinking (drawn flashing) or off.
fn out_lamp(ui: &mut Ui, driven: Option<bool>, blinking: bool, color: Color32) -> egui::Response {
    let lit = match driven {
        Some(true) if blinking => {
            ui.ctx().request_repaint_after(std::time::Duration::from_millis(100));
            Some(ui.input(|i| i.time) % 1.0 < 0.5)
        }
        other => other,
    };
    led(ui, lit, color)
}

fn fresh2_tab(ui: &mut Ui, b: &mut BoardEntry, acts: &mut Vec<Action>) {
    use fresh2::{Inputs, Settings, TANKS};
    let a = b.address;
    let inp = b.cache.regs(Table::InputRegisters, 0, fresh2::INPUTS).and_then(|r| Inputs::decode(&r));
    let i = inp.as_ref();
    let set = b.cache.regs(Table::HoldingRegisters, 0, fresh2::HOLDING).and_then(|r| Settings::decode(&r));
    let flag = |n: usize| i.map(|x| x.flag(n));
    let scl_ok = flag(1);

    // -- on top: the two tanks, pitch and roll --------------------------------
    ui.horizontal_wrapped(|ui| {
        for k in 0..TANKS {
            let t = i.map(|x| x.tanks[k]);
            ui.vertical(|ui| {
                let (text, col) = match t {
                    None => ("--".to_string(), BLUE),
                    Some(t) if !t.in_use() => ("not in use".into(), GREY),
                    Some(t) if !t.ok() => ("no reading".into(), RED),
                    Some(t) if t.flag(6) => (format!("{:.1}", t.volume_units()), RED),
                    Some(t) if (1..=5).any(|n| t.flag(n)) => (format!("{:.1}", t.volume_units()), AMBER),
                    Some(t) => (format!("{:.1}", t.volume_units()), BLUE),
                };
                big_value(ui, &format!("Fresh tank {} (input {})", k + 1, fresh2::tank_input(k, 0)), text, Some(col));
                let pct = t.filter(|t| t.ok()).map(|t| t.percent_value());
                ui.add(
                    ProgressBar::new(pct.map_or(0.0, |p| (p / 100.0) as f32))
                        .desired_width(170.0)
                        .fill(col)
                        .text(pct.map_or("--".into(), |p| format!("{:.1} %", p))),
                );
                match t {
                    Some(t) if t.ok() && t.flag(1) => ui.colored_label(AMBER, "held (moving or pumping)"),
                    Some(t) if t.ok() => ui.label(format!("depth {:.1} mm", t.depth_mm())),
                    _ => ui.label(""),
                };
            });
            ui.add_space(14.0);
        }
        let tilted = flag(4) == Some(true);
        let angle = |v: Option<i16>| match (v, scl_ok) {
            (_, Some(false)) => "no sensor".to_string(),
            (Some(x), _) => format!("{:+.2}\u{b0}", x as f64 / 100.0),
            (None, _) => "--".into(),
        };
        let col = if scl_ok == Some(false) { Some(RED) } else if tilted { Some(AMBER) } else { None };
        big_value(ui, "Pitch (length axis, input 20)", angle(i.map(|x| x.pitch)), col);
        ui.add_space(10.0);
        big_value(ui, "Roll (width axis, input 21)", angle(i.map(|x| x.roll)), col);
    });
    ui.weak(
        "Volume in the fill table's unit (default table: gallons), percent of the table's top point. \
         Depth, volume and percent hold while the RV moves (and the still time after), and while the \
         pump runs if 'hold while pumping' is set. + angle = that axis' + end up.",
    );

    // -- tanks ------------------------------------------------------------------
    ui.add_space(6.0);
    ui.strong("Fresh tanks (inputs 1-16)");
    let big = |t: String| RichText::new(t).size(18.0).strong();
    // a tank's value: "--" when not read, "off" when not in use, "no reading" without a reading
    let val = |k: usize, f: &dyn Fn(&fresh2::Tank) -> String| -> String {
        match i {
            None => "--".into(),
            Some(x) if !x.tanks[k].in_use() => "off".into(),
            Some(x) if !x.tanks[k].ok() => "no reading".into(),
            Some(x) => f(&x.tanks[k]),
        }
    };
    egui::Grid::new(("fresh2_tanks", a)).striped(true).num_columns(3).min_col_width(140.0).show(ui, |ui| {
        ui.label("");
        for k in 0..TANKS {
            ui.strong(format!("Tank {} (J{})", k + 1, k + 3));
        }
        ui.end_row();
        ui.label("Reading");
        for k in 0..TANKS {
            match i.map(|x| x.tanks[k]) {
                None => ui.label("--"),
                Some(t) if !t.in_use() => ui.colored_label(GREY, "not in use"),
                Some(t) if !t.ok() => ui.colored_label(RED, "no reading (sensor, S5V or ADC)"),
                Some(_) => ui.colored_label(GREEN, "OK"),
            };
        }
        ui.end_row();
        ui.label("Volume").on_hover_text("0.1 of the fill table's unit; input +0");
        for k in 0..TANKS {
            ui.label(big(val(k, &|t| format!("{:.1}", t.volume_units()))));
        }
        ui.end_row();
        ui.label("Percent").on_hover_text("of the fill table's top point; input +1");
        for k in 0..TANKS {
            ui.label(big(val(k, &|t| format!("{:.1} %", t.percent_value()))));
        }
        ui.end_row();
        ui.label("Depth at the floor's centre").on_hover_text("tilt-corrected, held while moving; input +2");
        for k in 0..TANKS {
            ui.label(val(k, &|t| format!("{:.1} mm", t.depth_mm())));
        }
        ui.end_row();
        ui.label("Head at the sensor").on_hover_text("live: neither held nor corrected; input +3");
        for k in 0..TANKS {
            ui.label(val(k, &|t| format!("{:.1} mm", t.head_mm())));
        }
        ui.end_row();
        ui.label("Sensor ratio SIG / S5V").on_hover_text(
            "averaged; 0.1 = 0.5 V on 5 V (empty, for a 0.5-4.5 V sensor); a sensor reads as missing below 0.05 or above 0.95; input +4",
        );
        for k in 0..TANKS {
            let z = set.map(|s| s.tanks[k].zero_ratio());
            ui.label(val(k, &|t| format!("{:.4} (zero {})", t.ratio_value(), opt_num(z, 4))));
        }
        ui.end_row();
        ui.label("Sensor signal").on_hover_text("mV at the connector, shown even without a reading; input +5");
        for k in 0..TANKS {
            ui.label(i.map_or("--".into(), |x| format!("{} mV", x.tanks[k].signal_mv)));
        }
        ui.end_row();
        ui.label("Readings").on_hover_text("sensor readings so far, about one every 1.07 s (wraps); input +7");
        for k in 0..TANKS {
            ui.label(i.map_or("--".into(), |x| x.tanks[k].readings.to_string()));
        }
        ui.end_row();
    });
    ui.add_space(4.0);
    ui.label("Tank status (input 7 / 15)");
    ui.columns(TANKS, |cols| {
        for (k, col) in cols.iter_mut().enumerate() {
            col.label(format!("Tank {}", k + 1));
            for (n, name) in fresh2::TANK_STATUS_NAMES.iter().enumerate() {
                let st = i.map(|x| x.tanks[k].flag(n));
                led_label(col, st, kind_color(fresh2::tank_status_kind(n)), format!("{}: {}", n, name));
            }
        }
    });

    // -- tilt ---------------------------------------------------------------------
    ui.add_space(6.0);
    ui.strong("Tilt (SCL3300, inputs 20-27)");
    egui::Grid::new(("fresh2_tilt", a)).striped(true).num_columns(2).min_col_width(140.0).show(ui, |ui| {
        let axis = |reg: u16| b.cache.h(reg).map_or("--".into(), fresh2::axis_name);
        ui.label("Pitch / roll");
        ui.label(match i {
            Some(x) => format!(
                "{:+.2}\u{b0} (axis {}) / {:+.2}\u{b0} (axis {}); tilt limit {}",
                x.pitch_deg(),
                axis(fresh2::HOLD_AXIS_LENGTH),
                x.roll_deg(),
                axis(fresh2::HOLD_AXIS_WIDTH),
                set.map_or("--".into(), |s| format!("{:.1}\u{b0}", s.tilt_limit_deg()))
            ),
            None => "--".into(),
        });
        ui.end_row();
        ui.label("Angle X / Y / Z").on_hover_text("0.5 s means before the zero (inputs 22-24); the zero is holding 2-4");
        ui.label(match i {
            Some(x) => {
                let z = |k: usize| set.map_or("--".into(), |s| format!("{:+.2}", s.zero[k] as f64 / 100.0));
                format!(
                    "{:+.2} / {:+.2} / {:+.2}\u{b0} (zero {} / {} / {}\u{b0})",
                    x.angle_deg(0),
                    x.angle_deg(1),
                    x.angle_deg(2),
                    z(0),
                    z(1),
                    z(2)
                )
            }
            None => "--".into(),
        });
        ui.end_row();
        ui.label("Motion").on_hover_text("largest peak-to-peak acceleration of any axis in the last 0.5 s (input 27)");
        ui.label(match i {
            Some(x) => format!(
                "{} mg (moving above {} mg)",
                x.motion_mg,
                set.map_or("--".into(), |s| s.motion_mg.to_string())
            ),
            None => "--".into(),
        });
        ui.end_row();
        ui.label("Temperature");
        ui.label(i.map_or("--".into(), |x| format!("{:.1} \u{b0}C", x.temp_c())));
        ui.end_row();
        ui.label("STATUS").on_hover_text("the SCL3300's STATUS register, last read (input 26)");
        ui.label(match i {
            Some(x) => {
                let set_bits: Vec<&str> =
                    (0..10).filter(|&n| boards::bit(x.scl_status, n)).map(|n| fresh2::SCL_STATUS_NAMES[n]).collect();
                format!("{:#06x} {}", x.scl_status, if set_bits.is_empty() { String::new() } else { set_bits.join(" ") })
            }
            None => "--".into(),
        });
        ui.end_row();
        ui.label("AUX (J8)").on_hover_text("spare input: mV at the connector (input 17) and AUX / S5V (input 18)");
        ui.label(i.map_or("--".into(), |x| format!("{} mV, ratio {:.4}", x.aux_mv, x.aux_ratio_value())));
        ui.end_row();
        ui.label("S5V (sensor supply)").on_hover_text("input 19; should be 4.5-5.5 V");
        let s5v = i.map_or("--".into(), |x| format!("{:.3} V", x.s5v_mv as f64 / 1000.0));
        if flag(5) == Some(true) {
            ui.colored_label(RED, s5v);
        } else {
            ui.label(s5v);
        }
        ui.end_row();
    });

    ui.add_space(6.0);
    ui.strong("Status (input 0, discrete inputs 0-1)");
    ui.columns(2, |cols| {
        for (n, name) in fresh2::STATUS_NAMES.iter().enumerate() {
            // pump and moving also as discrete 0 / 1
            let st = match n {
                2 => b.cache.di(fresh2::DISC_MOVING).or(flag(2)),
                3 => b.cache.di(fresh2::DISC_PUMP).or(flag(3)),
                _ => flag(n),
            };
            led_label(&mut cols[n / 4], st, kind_color(fresh2::status_kind(n)), format!("{}: {}", n, name));
        }
    });

    // -- level panel ------------------------------------------------------------
    ui.add_space(6.0);
    ui.strong("Level panel (J1 OUT1-8, input 28, discrete inputs 2-9)");
    let driven = |n: usize| b.cache.di(fresh2::DISC_OUT + n as u16).or(i.map(|x| x.driven(n)));
    let blinking = |n: usize| i.is_some_and(|x| x.blinking(n));
    let man = b.cache.h(fresh2::HOLD_LED_MANUAL);
    let colors = [RED, GREEN, RED, RED, GREEN, RED, AMBER, AMBER];
    ui.horizontal(|ui| {
        // tilt6: D4 on the top arm, D1 / D3 left / right, the greens in the middle, D6 at the bottom
        ui.group(|ui| {
            let lamp = |ui: &mut Ui, n: usize, where_: &str| {
                out_lamp(ui, driven(n), blinking(n), colors[n]).on_hover_text(format!("OUT{}: {} ({})", n + 1, fresh2::OUT_ROLES[n], where_));
            };
            egui::Grid::new(("fresh2_panel", a)).show(ui, |ui| {
                ui.label("");
                lamp(ui, 3, "top arm: front low");
                ui.label("");
                ui.end_row();
                lamp(ui, 0, "left arm: left low");
                ui.horizontal(|ui| {
                    lamp(ui, 1, "centre: level side to side");
                    lamp(ui, 4, "centre: level front to back");
                });
                lamp(ui, 2, "right arm: right low");
                ui.end_row();
                ui.label("");
                lamp(ui, 5, "bottom arm: rear low");
                ui.label("");
                ui.end_row();
            });
            ui.weak("tilt6 panel");
        });
        egui::Grid::new(("fresh2_outs", a)).striped(true).num_columns(4).show(ui, |ui| {
            ui.label("Output");
            ui.label("On the panel");
            ui.label("Now");
            ui.label("Manual bit (holding 13)");
            ui.end_row();
            for (n, &color) in colors.iter().enumerate() {
                ui.label(format!("OUT{}", n + 1));
                ui.label(fresh2::OUT_ROLES[n]);
                ui.horizontal(|ui| {
                    out_lamp(ui, driven(n), blinking(n), color);
                    ui.label(match driven(n) {
                        None => "--",
                        Some(true) if blinking(n) => "blinking",
                        Some(true) => "on",
                        Some(false) => "off",
                    });
                });
                let bit = man.map(|m| boards::bit(m, n));
                if output_button(ui, &format!("bit {}", n), bit).clicked()
                    && let Some(m) = man
                {
                    acts.push(Action::write_reg(a, fresh2::HOLD_LED_MANUAL, m ^ (1 << n), format!("manual bit {}", n)));
                }
                ui.end_row();
            }
        });
    });
    ui.weak(
        "Level indicator, per axis: the green within the level band; between the bands the low end's red \
         blinks (1 Hz); beyond the near band it is on. Both greens blinking fast: no tilt reading. In manual \
         mode OUT1-6 follow holding 13 bits 0-5; OUT7 / OUT8 follow bits 6 / 7 in every mode. Any write to \
         holding 12-17 lights the LEDs again after an auto-off.",
    );
    egui::Grid::new(("fresh2_led_settings", a)).striped(true).num_columns(5).show(ui, |ui| {
        settings_header(ui);
        let modes: Vec<(u16, String)> =
            fresh2::LED_MODE_NAMES.iter().enumerate().map(|(v, n)| (v as u16, format!("{}: {}", v, n))).collect();
        choice_row(ui, b, fresh2::HOLD_LED_MODE, "LED mode", "", &modes, fresh2::LED_LEVEL, acts);
        for reg in [fresh2::HOLD_LEVEL_BAND, fresh2::HOLD_NEAR_BAND, fresh2::HOLD_BRIGHTNESS, fresh2::HOLD_AUTO_OFF] {
            let s = fresh2::setting(reg).expect("LED setting");
            setting_row(ui, b, s, s.def.name, acts);
        }
    });
    if let Some(s) = set
        && s.near_band <= s.level_band
    {
        ui.colored_label(RED, "the level band is not below the near band");
    }
    ui.weak("The level band must stay below the near band: to widen both past the present near band, write the near band first.");

    // -- settings ---------------------------------------------------------------
    ui.add_space(6.0);
    ui.strong("Tilt and tank settings (holding 0-10, saved in flash)");
    egui::Grid::new(("fresh2_settings", a)).striped(true).num_columns(5).show(ui, |ui| {
        settings_header(ui);
        let axes: Vec<(u16, String)> =
            fresh2::AXIS_NAMES.iter().enumerate().map(|(v, n)| (v as u16, format!("{}: {}", v, n))).collect();
        let hint = "the SCL3300 axis along / across the RV; board flat: +X along, +Y across. \
                    Flip the sign (0 <-> 3, 1 <-> 4, 2 <-> 5) if the panel's red lights on the wrong side";
        choice_row(ui, b, fresh2::HOLD_AXIS_LENGTH, "Length axis (pitch)", hint, &axes, 0, acts);
        choice_row(ui, b, fresh2::HOLD_AXIS_WIDTH, "Width axis (roll)", hint, &axes, 1, acts);
        let modes: Vec<(u16, String)> =
            fresh2::MODE_NAMES.iter().enumerate().map(|(v, n)| (v as u16 + 1, n.to_string())).collect();
        choice_row(
            ui,
            b,
            fresh2::HOLD_MODE,
            "SCL3300 mode",
            "modes 3 and 4 only within 10 degrees of the board lying flat: a board mounted on edge needs mode 1. \
             A change restarts the sensor",
            &modes,
            4,
            acts,
        );
        for reg in [2, 3, 4, 5, 6, 7] {
            let s = fresh2::setting(reg).expect("setting");
            setting_row(ui, b, s, s.def.name, acts);
        }
        let hold = [(0, "no".to_string()), (1, "yes (a sensor on the pump's suction line)".to_string())];
        choice_row(
            ui,
            b,
            fresh2::HOLD_PUMP_HOLD,
            "Hold the readings while the pump runs",
            "depth, volume and percent hold while J9 sees the pump running",
            &hold,
            0,
            acts,
        );
        let s = fresh2::setting(fresh2::HOLD_AVERAGING).expect("setting");
        setting_row(ui, b, s, s.def.name, acts);
    });

    for k in 0..TANKS {
        let base = fresh2::tank_reg(k, 0);
        egui::CollapsingHeader::new(format!(
            "Fresh tank {} settings and fill table (holding {}-{})",
            k + 1,
            base,
            base + fresh2::TANK_REGS - 1
        ))
        .id_salt(("fresh2_tank_set", a, k))
        .show(ui, |ui| {
            egui::Grid::new(("fresh2_tank_settings", a, k)).striped(true).num_columns(5).show(ui, |ui| {
                settings_header(ui);
                let use_opts = [(0, "no".to_string()), (1, "yes".to_string())];
                choice_row(ui, b, base + fresh2::T_IN_USE, "In use", "a tank not in use reads 0", &use_opts, 1, acts);
                for off in fresh2::T_FULL_SCALE..=fresh2::T_POINTS {
                    let s = fresh2::tank_setting(k, off).expect("tank setting");
                    setting_row(ui, b, &s, &format!("tank {} {}", k + 1, s.def.name.to_lowercase()), acts);
                }
            });
            let ts = set.map(|s| s.tanks[k]);
            let t = i.map(|x| x.tanks[k]);
            // the depth now, for "use the depth now" (as USB CAL): needs a reading that isn't held
            let depth_now = t.filter(|t| t.ok() && !t.flag(1)).map(|t| t.depth.max(0) as u16);
            ui.add_space(4.0);
            ui.label(
                "Fill table: depth at the floor's centre -> volume (straight lines between points; \
                 depths must increase, volumes not decrease). Fill a known amount at a time and store \
                 the depth now with its volume.",
            );
            egui::Grid::new(("fresh2_table", a, k)).striped(true).num_columns(4).show(ui, |ui| {
                ui.label("Point");
                ui.label("Depth at the centre");
                ui.label("Volume");
                ui.label("");
                ui.end_row();
                for p in 0..fresh2::POINTS {
                    let used = ts.is_none_or(|s| p < s.n());
                    let name = RichText::new(format!("{}", p + 1));
                    ui.label(if used { name.strong() } else { name.weak() });
                    let dreg = base + fresh2::T_DEPTH + p as u16;
                    let vreg = base + fresh2::T_VOLUME + p as u16;
                    let cur = b.cache.h(dreg).map(|v| v as f64 / 10.0);
                    ui.horizontal(|ui| {
                        if let Some(v) = num_edit(ui, &mut b.ui.edits, dreg, cur, 0.0..=6553.5, 1, " mm") {
                            acts.push(Action::write_reg(a, dreg, (v * 10.0).round() as u16, format!("tank {} point {} depth", k + 1, p + 1)));
                        }
                        let r = ui
                            .add_enabled(depth_now.is_some(), egui::Button::new("depth now").small())
                            .on_hover_text("write the tank's present depth (input +2) as this point's depth, as USB 'CAL'");
                        if r.clicked()
                            && let Some(d) = depth_now
                        {
                            acts.push(Action::write_reg(a, dreg, d, format!("tank {} point {} depth (now)", k + 1, p + 1)));
                        }
                    });
                    let cur = b.cache.h(vreg).map(|v| v as f64 / 10.0);
                    if let Some(v) = num_edit(ui, &mut b.ui.edits, vreg, cur, 0.0..=6553.5, 1, "") {
                        acts.push(Action::write_reg(a, vreg, (v * 10.0).round() as u16, format!("tank {} point {} volume", k + 1, p + 1)));
                    }
                    if used {
                        ui.label("");
                    } else {
                        ui.weak("not used (past the points count)");
                    }
                    ui.end_row();
                }
            });
            if let Some(p) = ts.and_then(|s| s.table_fault()) {
                ui.colored_label(
                    RED,
                    format!("point {}: the table isn't increasing (or its top volume equals the first): volume reads 0", p),
                );
            }
        });
    }
    ui.weak("Holding 0-10 and 12-69 are saved in flash 2 s after the last change.");

    // -- commands ---------------------------------------------------------------
    ui.add_space(6.0);
    ui.strong("Commands (holding 11)");
    let mut command = |ui: &mut Ui, code: u16, label: &str, warning: &str| {
        if ui.button(label).on_hover_text(warning).clicked() {
            acts.push(Action::Confirm(Confirm {
                title: label.into(),
                text: warning.into(),
                ok_label: label.into(),
                actions: vec![Action::write_reg(a, fresh2::HOLD_COMMAND, code, label.to_lowercase())],
            }));
        }
    };
    ui.horizontal_wrapped(|ui| {
        command(
            ui,
            fresh2::CMD_TILT_ZERO,
            "Learn tilt zero",
            "Stores the present angles X, Y, Z as the zero (holding 2-4, saved): pitch and roll read 0 \
             and the level panel shows level from now on.\nOnly with the RV parked level and not moving. \
             The board refuses it (exception 03) while moving or without a tilt reading.",
        );
        for k in 0..TANKS {
            command(
                ui,
                fresh2::cmd_zero(k),
                &format!("Zero tank {} (empty)", k + 1),
                &format!(
                    "Stores tank {}'s present sensor ratio as its zero (holding {}, saved): the head at the \
                     sensor reads 0 from now on.\nOnly with the tank drained. The board refuses it \
                     (exception 03) without a reading or above a ratio of 0.5.",
                    k + 1,
                    fresh2::tank_reg(k, fresh2::T_ZERO)
                ),
            );
        }
        command(
            ui,
            fresh2::CMD_DEFAULTS,
            "Load default settings",
            "Every setting back to its default (saved): axes +X / +Y, tilt and tank zeros, fill tables \
             (0 mm = 0, 127 mm = 34.0), LED mode and bands, both tanks in use with 0-5 kPa sensors.",
        );
    });
}
