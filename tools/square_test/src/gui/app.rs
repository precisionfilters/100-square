//! The main window: connection bar, scan list, board tabs, raw register tool
//! and traffic log.

use std::collections::{HashMap, VecDeque};
use std::time::{Duration, Instant};

use eframe::egui::{self, Align2, Color32, ComboBox, RichText, TextStyle, Ui};

use square_test::boards::{self, BoardType};
use square_test::comms::{Command, Comms, Event, Origin, Settings, Target};
use square_test::modbus::{Direction, Request, Response, Stats, Table, hex};
use square_test::transport::list_serial_ports;

use super::tabs::{self, TabCtx};
use super::widgets::*;
use super::{Action, BoardEntry, Confirm, Pending};

const MAX_TRAFFIC_LINES: usize = 5000;

struct TrafficLine {
    t: f64,
    dir: Direction,
    hex: String,
    note: String,
    error: bool,
}

struct RawTool {
    slave: u8,
    table: Table,
    start: u16,
    count: u16,
    write_addr: u16,
    write_values: String,
    result: Option<(Request, Result<Response, String>)>,
}

impl Default for RawTool {
    fn default() -> Self {
        RawTool {
            slave: 1,
            table: Table::InputRegisters,
            start: 100,
            count: 4,
            write_addr: 0,
            write_values: String::new(),
            result: None,
        }
    }
}

pub struct App {
    comms: Comms,
    // connection
    use_tcp: bool,
    ports: Vec<(String, String)>,
    port: String,
    baud: u32,
    tcp_addr: String,
    connected: Option<String>,
    connecting: bool,
    settings: Settings,
    sent_settings: Option<Settings>,
    stats: Stats,
    // boards
    scan_from: u8,
    scan_to: u8,
    scan_progress: Option<(u8, u8, u8)>,
    boards: Vec<BoardEntry>,
    selected: Option<u8>,
    add_addr: u8,
    add_type: BoardType,
    // traffic
    show_traffic: bool,
    traffic_paused: bool,
    traffic: VecDeque<TrafficLine>,
    t0: Instant,
    // raw tool
    raw: RawTool,
    // bookkeeping
    next_tag: u64,
    pending: HashMap<u64, (u8, Pending)>,
    confirm: Option<Confirm>,
    status: Option<(String, bool)>,
    sent_poll: Vec<(u8, Request)>,
}

impl App {
    pub fn new(cc: &eframe::CreationContext<'_>) -> Self {
        let ctx = cc.egui_ctx.clone();
        let comms = Comms::start(Box::new(move || ctx.request_repaint()));
        let ports = list_serial_ports();
        let port = ports.first().map(|p| p.0.clone()).unwrap_or_default();
        App {
            comms,
            use_tcp: false,
            ports,
            port,
            baud: boards::DEFAULT_BAUD,
            tcp_addr: "127.0.0.1:5020".into(),
            connected: None,
            connecting: false,
            settings: Settings::default(),
            sent_settings: None,
            stats: Stats::default(),
            scan_from: 1,
            scan_to: 10,
            scan_progress: None,
            boards: Vec::new(),
            selected: None,
            add_addr: 1,
            add_type: BoardType::Io16,
            show_traffic: false,
            traffic_paused: false,
            traffic: VecDeque::new(),
            t0: Instant::now(),
            raw: RawTool::default(),
            next_tag: 1,
            pending: HashMap::new(),
            confirm: None,
            status: None,
            sent_poll: Vec::new(),
        }
    }

    fn set_status(&mut self, s: impl Into<String>, error: bool) {
        self.status = Some((s.into(), error));
    }

    fn board_mut(&mut self, addr: u8) -> Option<&mut BoardEntry> {
        self.boards.iter_mut().find(|b| b.address == addr)
    }

    // ---- events from the comms thread ---------------------------------------

    fn drain_events(&mut self) {
        while let Some(ev) = self.comms.try_recv() {
            self.on_event(ev);
        }
    }

    fn on_event(&mut self, ev: Event) {
        match ev {
            Event::Connected(d) => {
                self.connecting = false;
                self.set_status(format!("connected: {}", d), false);
                self.connected = Some(d);
                self.sent_poll.clear();
                for b in &mut self.boards {
                    b.ui.text_requested = false;
                }
            }
            Event::ConnectFailed(e) => {
                self.connecting = false;
                self.set_status(format!("connect failed: {}", e), true);
            }
            Event::Disconnected(reason) => {
                self.connected = None;
                self.connecting = false;
                self.scan_progress = None;
                match reason {
                    Some(r) => self.set_status(format!("disconnected: {}", r), true),
                    None => self.set_status("disconnected", false),
                }
                for b in &mut self.boards {
                    if let Some(st) = b.ui.selftest.as_mut() {
                        st.running = false;
                    }
                }
            }
            Event::Reply { origin, slave, req, result } => self.on_reply(origin, slave, req, result),
            Event::ScanProgress { address, from, to } => self.scan_progress = Some((address, from, to)),
            Event::ScanFound(f) => {
                let code = f.info.board_code;
                match self.board_mut(f.address) {
                    Some(b) if b.code == code => b.scan_info = Some(f.info),
                    Some(b) => *b = BoardEntry::new(f.address, code, Some(f.info)),
                    None => {
                        self.boards.push(BoardEntry::new(f.address, code, Some(f.info)));
                        self.boards.sort_by_key(|b| b.address);
                    }
                }
            }
            Event::ScanDone { cancelled } => {
                self.scan_progress = None;
                let n = self.boards.len();
                self.set_status(
                    format!("scan {}: {} board{} known", if cancelled { "cancelled" } else { "done" }, n, if n == 1 { "" } else { "s" }),
                    false,
                );
                if self.selected.is_none()
                    && let Some(b) = self.boards.first()
                {
                    self.selected = Some(b.address);
                }
            }
            Event::SelfTestStep { slave, check } => {
                if let Some(st) = self.board_mut(slave).and_then(|b| b.ui.selftest.as_mut()) {
                    st.checks.push(check);
                }
            }
            Event::SelfTestDone { slave, checks } => {
                let passed = checks.iter().filter(|c| c.passed).count();
                let all = checks.len();
                if let Some(b) = self.board_mut(slave) {
                    b.ui.selftest = Some(super::SelfTestView { running: false, checks });
                }
                self.set_status(format!("self test at {}: {} of {} passed", slave, passed, all), passed != all);
            }
            Event::Traffic(entries) => {
                if !self.traffic_paused {
                    for e in entries {
                        let error = e.dir == Direction::Rx && e.note != "ok";
                        self.traffic.push_back(TrafficLine {
                            t: e.time.saturating_duration_since(self.t0).as_secs_f64(),
                            dir: e.dir,
                            hex: hex(&e.bytes),
                            note: e.note,
                            error,
                        });
                    }
                    while self.traffic.len() > MAX_TRAFFIC_LINES {
                        self.traffic.pop_front();
                    }
                }
            }
            Event::Stats(s) => self.stats = s,
            Event::BaudChanged(b) => {
                self.baud = b;
                self.set_status(format!("this program now talks at {} baud", b), false);
            }
        }
    }

    fn on_reply(&mut self, origin: Origin, slave: u8, req: Request, result: Result<Response, square_test::modbus::ModbusError>) {
        if let Some(b) = self.board_mut(slave) {
            match &result {
                Ok(r) => {
                    b.cache.apply(&req, r);
                    b.last_ok = Some(Instant::now());
                    b.last_error = None;
                }
                Err(e) => b.last_error = Some(format!("{}: {}", req, e)),
            }
        }
        let Origin::User(tag) = origin else { return };
        let Some((_, kind)) = self.pending.remove(&tag) else { return };
        match kind {
            Pending::Write(what) => match &result {
                Ok(_) => self.set_status(format!("{} at {}: written", what, slave), false),
                Err(e) => self.set_status(format!("{} at {}: {}", what, slave, e), true),
            },
            Pending::Read => {
                if let Err(e) = &result {
                    self.set_status(format!("{} at {}: {}", req, slave, e), true);
                }
            }
            Pending::AddressChange { old, new } => match &result {
                Ok(_) => {
                    if let Some(b) = self.board_mut(old) {
                        b.address = new;
                        b.ui.new_address = if new < 247 { new + 1 } else { 1 };
                        b.cache.holding.clear();
                    }
                    self.boards.sort_by_key(|b| b.address);
                    if self.selected == Some(old) {
                        self.selected = Some(new);
                    }
                    if self.raw.slave == old {
                        self.raw.slave = new;
                    }
                    self.set_status(format!("board moved from address {} to {}", old, new), false);
                }
                Err(e) => self.set_status(format!("address change at {}: {}", old, e), true),
            },
            Pending::BaudChange { baud } => match &result {
                Ok(_) => {
                    self.set_status(
                        format!("board {} now at {} baud; this program follows (other boards keep their rate)", slave, baud),
                        false,
                    );
                }
                Err(e) => self.set_status(format!("baud change at {}: {}", slave, e), true),
            },
            Pending::Raw => {
                self.raw.result = Some((req, result.map_err(|e| e.to_string())));
            }
            Pending::UiText { display } => match result {
                Ok(Response::Registers(r)) => {
                    if let Some(b) = self.board_mut(slave) {
                        let lines = boards::ui2::unpack_display(&r);
                        b.ui.text[display] =
                            lines.iter().map(|l| l.trim_end().to_string()).collect::<Vec<_>>().join("\n");
                    }
                }
                Ok(_) => {}
                Err(e) => self.set_status(format!("reading display {} text: {}", display + 1, e), true),
            },
        }
    }

    // ---- actions from the UI -------------------------------------------------

    fn run_actions(&mut self, acts: Vec<Action>) {
        for a in acts {
            match a {
                Action::Request { slave, req, kind } => {
                    if self.connected.is_none() {
                        self.set_status("not connected", true);
                        continue;
                    }
                    let tag = self.next_tag;
                    self.next_tag += 1;
                    self.pending.insert(tag, (slave, kind));
                    self.comms.send(Command::Request { origin: Origin::User(tag), slave, req });
                }
                Action::SelfTest { slave, board } => {
                    self.comms.send(Command::SelfTest { slave, board });
                }
                Action::Confirm(c) => self.confirm = Some(c),
                Action::Forget(addr) => {
                    self.boards.retain(|b| b.address != addr);
                    if self.selected == Some(addr) {
                        self.selected = self.boards.first().map(|b| b.address);
                    }
                }
                Action::Status(s, e) => self.set_status(s, e),
            }
        }
    }

    /// Keep the comms thread's settings and poll list in step with the UI.
    fn sync_comms(&mut self) {
        self.settings.capture_traffic = self.show_traffic && !self.traffic_paused;
        if self.sent_settings != Some(self.settings) {
            self.comms.send(Command::Configure(self.settings));
            self.sent_settings = Some(self.settings);
        }
        let poll = match (self.connected.is_some(), self.scan_progress, self.selected) {
            (true, None, Some(a)) => self.boards.iter().find(|b| b.address == a).map(|b| b.poll_list()).unwrap_or_default(),
            _ => Vec::new(),
        };
        if poll != self.sent_poll {
            self.comms.send(Command::SetPoll(poll.clone()));
            self.sent_poll = poll;
        }
    }

    // ---- panels -------------------------------------------------------------------

    fn connection_bar(&mut self, ui: &mut Ui) {
        ui.add_space(4.0);
        ui.horizontal_wrapped(|ui| {
            let busy = self.connected.is_some() || self.connecting;
            ui.add_enabled_ui(!busy, |ui| {
                ui.radio_value(&mut self.use_tcp, false, "Serial");
                ui.radio_value(&mut self.use_tcp, true, "TCP");
                if self.use_tcp {
                    ui.label("host:port");
                    ui.add(egui::TextEdit::singleline(&mut self.tcp_addr).desired_width(150.0));
                } else {
                    let sel = if self.port.is_empty() { "(no port)".to_string() } else { self.port.clone() };
                    ComboBox::from_id_salt("port").selected_text(sel).width(110.0).show_ui(ui, |ui| {
                        for (name, desc) in &self.ports {
                            let label = if desc.is_empty() { name.clone() } else { format!("{}  {}", name, desc) };
                            ui.selectable_value(&mut self.port, name.clone(), label);
                        }
                    });
                    if ui.button("Refresh").on_hover_text("list the serial ports again").clicked() {
                        self.ports = list_serial_ports();
                        if !self.ports.iter().any(|p| p.0 == self.port) {
                            self.port = self.ports.first().map(|p| p.0.clone()).unwrap_or_default();
                        }
                    }
                }
            });
            ui.label("Baud");
            ui.add_enabled_ui(!busy, |ui| {
                ComboBox::from_id_salt("baud").selected_text(self.baud.to_string()).width(80.0).show_ui(ui, |ui| {
                    for b in boards::BAUDS {
                        ui.selectable_value(&mut self.baud, b, b.to_string());
                    }
                });
            })
            .response
            .on_hover_text("8N1. Over TCP the baud rate only sets the timing.");
            if self.connected.is_some() {
                if ui.button("Disconnect").clicked() {
                    self.comms.send(Command::Disconnect);
                }
                ui.colored_label(GREEN, format!("connected: {}", self.connected.as_deref().unwrap_or("")));
            } else if self.connecting {
                ui.spinner();
                ui.label("connecting...");
            } else {
                let can = self.use_tcp || !self.port.is_empty();
                if ui.add_enabled(can, egui::Button::new("Connect")).clicked() {
                    let target = if self.use_tcp {
                        Target::Tcp { host_port: self.tcp_addr.trim().to_string(), baud: self.baud }
                    } else {
                        Target::Serial { port: self.port.clone(), baud: self.baud }
                    };
                    self.connecting = true;
                    self.comms.send(Command::Connect(target));
                }
                ui.weak("not connected");
            }
        });
        ui.horizontal_wrapped(|ui| {
            ui.label("Response timeout");
            let mut ms = self.settings.timeout.as_millis() as u64;
            if ui.add(egui::DragValue::new(&mut ms).range(20..=5000).speed(5).suffix(" ms")).changed() {
                self.settings.timeout = Duration::from_millis(ms);
            }
            ui.label("Retries");
            ui.add(egui::DragValue::new(&mut self.settings.retries).range(0..=5));
            ui.separator();
            ui.checkbox(&mut self.settings.polling, "Poll every");
            let mut ms = self.settings.poll_period.as_millis() as u64;
            if ui.add(egui::DragValue::new(&mut ms).range(50..=10000).speed(10).suffix(" ms")).changed() {
                self.settings.poll_period = Duration::from_millis(ms);
            }
            ui.weak("(the selected board's tab)");
            ui.separator();
            ui.toggle_value(&mut self.show_traffic, "Traffic log");
        });
        ui.add_space(2.0);
    }

    fn status_bar(&mut self, ui: &mut Ui) {
        ui.horizontal_wrapped(|ui| {
            let s = self.stats;
            ui.label(format!("sent {}", s.sent));
            ui.label(format!("ok {}", s.ok));
            ui.colored_label(if s.timeouts > 0 { AMBER } else { GREY }, format!("timeouts {}", s.timeouts));
            ui.colored_label(if s.crc_errors > 0 { RED } else { GREY }, format!("CRC errors {}", s.crc_errors));
            ui.colored_label(if s.exceptions > 0 { AMBER } else { GREY }, format!("exceptions {}", s.exceptions));
            ui.colored_label(if s.bad_frames > 0 { RED } else { GREY }, format!("bad frames {}", s.bad_frames))
                .on_hover_text("wrong address, function, length or echo");
            ui.label(format!("retries {}", s.retries));
            if ui.small_button("reset").clicked() {
                self.comms.send(Command::ResetStats);
            }
            ui.separator();
            if let Some((msg, err)) = &self.status {
                ui.colored_label(if *err { RED } else { ui.visuals().text_color() }, msg);
            }
        });
    }

    fn traffic_pane(&mut self, ui: &mut Ui) {
        ui.horizontal(|ui| {
            ui.strong("Traffic");
            ui.toggle_value(&mut self.traffic_paused, "Pause");
            if ui.button("Clear").clicked() {
                self.traffic.clear();
            }
            ui.weak(format!("{} lines (last {} kept); time in s since start", self.traffic.len(), MAX_TRAFFIC_LINES));
        });
        let row_h = ui.text_style_height(&TextStyle::Monospace);
        egui::ScrollArea::vertical().auto_shrink([false, false]).stick_to_bottom(true).show_rows(
            ui,
            row_h,
            self.traffic.len(),
            |ui, range| {
                for i in range {
                    let l = &self.traffic[i];
                    let (tag, col) = match l.dir {
                        Direction::Tx => ("TX", BLUE),
                        Direction::Rx if l.error => ("RX", RED),
                        Direction::Rx => ("RX", GREEN),
                    };
                    ui.horizontal(|ui| {
                        ui.label(RichText::new(format!("{:10.3}", l.t)).monospace().weak());
                        ui.label(RichText::new(tag).monospace().color(col).strong());
                        ui.label(RichText::new(format!("{:<60}", l.hex)).monospace());
                        ui.label(RichText::new(&l.note).monospace().color(if l.error { RED } else { GREY }));
                    });
                }
            },
        );
    }

    fn scan_panel(&mut self, ui: &mut Ui) {
        ui.add_space(4.0);
        ui.heading("Boards");
        ui.horizontal(|ui| {
            ui.label("Scan");
            ui.add(egui::DragValue::new(&mut self.scan_from).range(1..=247));
            ui.label("to");
            ui.add(egui::DragValue::new(&mut self.scan_to).range(1..=247));
        });
        ui.horizontal(|ui| {
            if let Some((a, from, to)) = self.scan_progress {
                if ui.button("Cancel").clicked() {
                    self.comms.send(Command::Cancel);
                }
                let f = if to > from { (a - from) as f32 / (to - from) as f32 } else { 1.0 };
                ui.add(egui::ProgressBar::new(f).text(format!("address {}", a)).desired_width(160.0));
            } else {
                let ok = self.connected.is_some() && self.scan_from <= self.scan_to;
                if ui
                    .add_enabled(ok, egui::Button::new("Scan"))
                    .on_hover_text("reads input registers 100-103 at each address")
                    .clicked()
                {
                    let (from, to) = (self.scan_from, self.scan_to);
                    self.boards.retain(|b| b.address < from || b.address > to);
                    if self.selected.is_some_and(|s| s >= from && s <= to) {
                        self.selected = None;
                    }
                    self.scan_progress = Some((from, from, to));
                    self.comms.send(Command::Scan { from, to });
                }
                if self.scan_to > 50 {
                    ui.weak("each silent address costs one timeout");
                }
            }
        });
        ui.separator();
        if self.boards.is_empty() {
            ui.weak("No boards yet. Connect, then scan.");
        }
        egui::Grid::new("board_list").striped(true).num_columns(5).show(ui, |ui| {
            ui.strong("Addr");
            ui.strong("Type");
            ui.strong("FW");
            ui.strong("Good");
            ui.strong("Bad CRC");
            ui.end_row();
            let mut clicked = None;
            for b in &self.boards {
                let sel = self.selected == Some(b.address);
                if ui.selectable_label(sel, b.address.to_string()).clicked() {
                    clicked = Some(b.address);
                }
                if ui.selectable_label(sel, b.type_name()).clicked() {
                    clicked = Some(b.address);
                }
                let info = b.info();
                ui.label(info.map_or("--".into(), |i| i.version.to_string()));
                ui.label(info.map_or("--".into(), |i| i.good_frames.to_string()));
                ui.label(info.map_or("--".into(), |i| i.bad_crc_frames.to_string()));
                ui.end_row();
            }
            if let Some(a) = clicked {
                self.selected = Some(a);
            }
        });
        ui.separator();
        ui.collapsing("Add a board by hand", |ui| {
            ui.horizontal(|ui| {
                ui.label("Address");
                ui.add(egui::DragValue::new(&mut self.add_addr).range(1..=247));
                ComboBox::from_id_salt("add_type").selected_text(self.add_type.name()).show_ui(ui, |ui| {
                    for t in BoardType::ALL {
                        ui.selectable_value(&mut self.add_type, t, t.name());
                    }
                });
                if ui.button("Add").clicked() {
                    let a = self.add_addr;
                    self.boards.retain(|b| b.address != a);
                    self.boards.push(BoardEntry::new(a, self.add_type.code(), None));
                    self.boards.sort_by_key(|b| b.address);
                    self.selected = Some(a);
                }
            });
        });
    }

    fn central(&mut self, ui: &mut Ui, acts: &mut Vec<Action>) {
        ui.horizontal_wrapped(|ui| {
            if ui.selectable_label(self.selected.is_none(), "Raw registers").clicked() {
                self.selected = None;
            }
            for b in &self.boards {
                if ui.selectable_label(self.selected == Some(b.address), b.title()).clicked() {
                    self.selected = Some(b.address);
                }
            }
        });
        ui.separator();
        egui::ScrollArea::vertical().auto_shrink([false, false]).show(ui, |ui| match self.selected {
            None => self.raw_tool(ui, acts),
            Some(a) => {
                let cx = TabCtx {
                    connected: self.connected.is_some(),
                    other_addresses: self.boards.iter().filter(|b| b.address != a).map(|b| b.address).collect(),
                };
                match self.boards.iter_mut().find(|b| b.address == a) {
                    Some(b) => tabs::show_board(ui, b, &cx, acts),
                    None => {
                        ui.label("That board is no longer in the list.");
                    }
                }
            }
        });
    }

    fn raw_tool(&mut self, ui: &mut Ui, acts: &mut Vec<Action>) {
        let r = &mut self.raw;
        ui.heading("Raw register tool");
        ui.horizontal_wrapped(|ui| {
            ui.label("Slave");
            ui.add(egui::DragValue::new(&mut r.slave).range(0..=247)).on_hover_text("0 = broadcast (writes only, no reply)");
            ui.label("Table");
            ComboBox::from_id_salt("raw_table").selected_text(r.table.name()).show_ui(ui, |ui| {
                for t in Table::ALL {
                    ui.selectable_value(&mut r.table, t, format!("{} (FC {:02})", t.name(), t.read_function()));
                }
            });
            ui.label("Start");
            ui.add(egui::DragValue::new(&mut r.start).range(0..=65535));
            ui.label("Count");
            let max = r.table.max_read();
            ui.add(egui::DragValue::new(&mut r.count).range(1..=max));
            if ui.add_enabled(r.slave != 0, egui::Button::new("Read")).clicked() {
                acts.push(Action::read(r.slave, r.table, r.start, r.count, Pending::Raw));
            }
        });
        ui.horizontal_wrapped(|ui| {
            ui.weak("Shortcuts:");
            if ui.small_button("shared input 100-103").clicked() {
                r.table = Table::InputRegisters;
                r.start = 100;
                r.count = 4;
            }
            if ui.small_button("address/baud holding 100-101").clicked() {
                r.table = Table::HoldingRegisters;
                r.start = 100;
                r.count = 2;
            }
        });

        ui.add_space(6.0);
        ui.strong("Write");
        if r.table.is_writable() {
            let fc = if r.table == Table::Coils { (5, 15) } else { (6, 16) };
            ui.horizontal_wrapped(|ui| {
                ui.label("Address");
                ui.add(egui::DragValue::new(&mut r.write_addr).range(0..=65535));
                ui.label("Values");
                let hint = if r.table == Table::Coils { "1 0 1 or on off" } else { "123, 0x1F, -5" };
                ui.add(egui::TextEdit::singleline(&mut r.write_values).hint_text(hint).desired_width(260.0));
            });
            ui.horizontal(|ui| {
                let parsed = parse_values(&r.write_values, r.table);
                match &parsed {
                    Err(e) if !r.write_values.trim().is_empty() => {
                        ui.colored_label(RED, e);
                    }
                    _ => {}
                }
                let vals = parsed.unwrap_or_default();
                if ui.add_enabled(vals.len() == 1, egui::Button::new(format!("Write single (FC {:02})", fc.0))).clicked() {
                    let req = if r.table == Table::Coils {
                        Request::WriteCoil { addr: r.write_addr, on: vals[0] != 0 }
                    } else {
                        Request::WriteRegister { addr: r.write_addr, value: vals[0] }
                    };
                    acts.push(Action::Request { slave: r.slave, req, kind: Pending::Raw });
                }
                if ui.add_enabled(!vals.is_empty(), egui::Button::new(format!("Write multiple (FC {:02})", fc.1))).clicked() {
                    let req = if r.table == Table::Coils {
                        Request::WriteCoils { start: r.write_addr, values: vals.iter().map(|&v| v != 0).collect() }
                    } else {
                        Request::WriteRegisters { start: r.write_addr, values: vals.clone() }
                    };
                    acts.push(Action::Request { slave: r.slave, req, kind: Pending::Raw });
                }
            });
            ui.label(
                RichText::new("Holding 100/101 change the board's address/baud rate; use the board tab for that.")
                    .small()
                    .color(AMBER),
            );
        } else {
            ui.weak("Only coils and holding registers can be written.");
        }

        ui.add_space(6.0);
        ui.strong("Result");
        match &r.result {
            None => {
                ui.weak("nothing yet");
            }
            Some((req, Err(e))) => {
                ui.label(req.to_string());
                ui.colored_label(RED, e);
            }
            Some((req, Ok(resp))) => {
                ui.label(req.to_string());
                let (_, start, _) = req.span();
                match resp {
                    Response::WriteOk => {
                        ui.colored_label(GREEN, "written");
                    }
                    Response::Bits(bits) => {
                        egui::Grid::new("raw_bits").striped(true).show(ui, |ui| {
                            for (i, &b) in bits.iter().enumerate() {
                                ui.monospace(format!("{}", start as usize + i));
                                led(ui, Some(b), GREEN);
                                ui.monospace(if b { "1" } else { "0" });
                                ui.end_row();
                            }
                        });
                    }
                    Response::Registers(regs) => {
                        egui::Grid::new("raw_regs").striped(true).show(ui, |ui| {
                            ui.strong("Address");
                            ui.strong("Unsigned");
                            ui.strong("Signed");
                            ui.strong("Hex");
                            ui.strong("Binary");
                            ui.strong("Text");
                            ui.end_row();
                            for (i, &v) in regs.iter().enumerate() {
                                ui.monospace(format!("{}", start as usize + i));
                                ui.monospace(format!("{}", v));
                                ui.monospace(format!("{}", v as i16));
                                ui.monospace(format!("0x{:04X}", v));
                                ui.monospace(format!("{:08b} {:08b}", v >> 8, v & 0xFF));
                                ui.monospace(format!("\"{}\"", boards::ui2::unpack_line(&[v])));
                                ui.end_row();
                            }
                        });
                    }
                }
            }
        }
    }

    fn confirm_window(&mut self, ctx: &egui::Context, acts: &mut Vec<Action>) {
        let Some(c) = &self.confirm else { return };
        let mut ok = false;
        let mut cancel = false;
        egui::Window::new(c.title.clone())
            .collapsible(false)
            .resizable(false)
            .anchor(Align2::CENTER_CENTER, [0.0, 0.0])
            .show(ctx, |ui| {
                ui.label(&c.text);
                ui.add_space(8.0);
                ui.horizontal(|ui| {
                    if ui.add(egui::Button::new(RichText::new(&c.ok_label).color(Color32::BLACK)).fill(AMBER)).clicked() {
                        ok = true;
                    }
                    if ui.button("Cancel").clicked() {
                        cancel = true;
                    }
                });
            });
        if ok && let Some(c) = self.confirm.take() {
            acts.extend(c.actions);
        }
        if cancel {
            self.confirm = None;
        }
    }
}

/// Parse "1, 0x1F -5" (registers) or "1 0 on off" (coils).
fn parse_values(s: &str, table: Table) -> Result<Vec<u16>, String> {
    let mut out = Vec::new();
    for tok in s.split(|c: char| c == ',' || c == ';' || c.is_whitespace()).filter(|t| !t.is_empty()) {
        let t = tok.to_lowercase();
        let v: Option<i64> = if table == Table::Coils {
            match t.as_str() {
                "1" | "on" | "true" => Some(1),
                "0" | "off" | "false" => Some(0),
                _ => None,
            }
        } else if let Some(h) = t.strip_prefix("0x") {
            i64::from_str_radix(h, 16).ok()
        } else if let Some(b) = t.strip_prefix("0b") {
            i64::from_str_radix(b, 2).ok()
        } else {
            t.parse::<i64>().ok()
        };
        match v {
            Some(v) if (-32768..=65535).contains(&v) => out.push(v as i32 as u16),
            _ => return Err(format!("cannot use '{}'", tok)),
        }
    }
    let max = if table == Table::Coils { 1968 } else { 123 };
    if out.len() > max {
        return Err(format!("at most {} values", max));
    }
    Ok(out)
}

impl eframe::App for App {
    fn ui(&mut self, ui: &mut egui::Ui, _frame: &mut eframe::Frame) {
        self.drain_events();
        let mut acts = Vec::new();
        egui::Panel::top("connection").show(ui, |ui| self.connection_bar(ui));
        egui::Panel::bottom("status").show(ui, |ui| self.status_bar(ui));
        if self.show_traffic {
            egui::Panel::bottom("traffic").resizable(true).default_size(220.0).show(ui, |ui| self.traffic_pane(ui));
        }
        egui::Panel::left("boards").resizable(true).default_size(300.0).show(ui, |ui| self.scan_panel(ui));
        egui::CentralPanel::default().show(ui, |ui| self.central(ui, &mut acts));
        let ctx = ui.ctx().clone();
        self.confirm_window(&ctx, &mut acts);
        self.run_actions(acts);
        self.sync_comms();
        if self.connected.is_some() {
            ctx.request_repaint_after(Duration::from_millis(250));
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_register_values() {
        assert_eq!(parse_values("1, 0x1F -5 0b101", Table::HoldingRegisters).unwrap(), vec![1, 31, 0xFFFB, 5]);
        assert!(parse_values("70000", Table::HoldingRegisters).is_err());
        assert!(parse_values("abc", Table::HoldingRegisters).is_err());
        assert_eq!(parse_values("", Table::HoldingRegisters).unwrap(), Vec::<u16>::new());
    }

    #[test]
    fn parses_coil_values() {
        assert_eq!(parse_values("1 0 on OFF true", Table::Coils).unwrap(), vec![1, 0, 1, 0, 1]);
        assert!(parse_values("2", Table::Coils).is_err());
    }
}
