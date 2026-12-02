//! The egui front end. The comms thread does all bus work; the UI only sends
//! [`Command`](square_test::comms::Command)s and applies events to a cache.

pub mod app;
pub mod tabs;
pub mod widgets;

use std::collections::{BTreeMap, HashMap};
use std::time::Instant;

use square_test::boards::{self, BoardType, SharedInfo};
use square_test::modbus::{Request, Response, Table};
use square_test::selftest::Check;

/// Last known value of every register the UI has seen, per board.
#[derive(Debug, Default, Clone)]
pub struct RegCache {
    pub coils: BTreeMap<u16, bool>,
    pub discrete: BTreeMap<u16, bool>,
    pub input: BTreeMap<u16, u16>,
    pub holding: BTreeMap<u16, u16>,
}

impl RegCache {
    /// Record what a successful request tells us.
    pub fn apply(&mut self, req: &Request, resp: &Response) {
        match (req, resp) {
            (Request::Read { table, start, .. }, Response::Bits(bits)) => {
                let map = if *table == Table::Coils { &mut self.coils } else { &mut self.discrete };
                for (i, &b) in bits.iter().enumerate() {
                    map.insert(start + i as u16, b);
                }
            }
            (Request::Read { table, start, .. }, Response::Registers(regs)) => {
                let map = if *table == Table::HoldingRegisters { &mut self.holding } else { &mut self.input };
                for (i, &v) in regs.iter().enumerate() {
                    map.insert(start + i as u16, v);
                }
            }
            (Request::WriteCoil { addr, on }, Response::WriteOk) => {
                self.coils.insert(*addr, *on);
            }
            (Request::WriteRegister { addr, value }, Response::WriteOk) => {
                if *addr < boards::HOLD_ADDRESS {
                    self.holding.insert(*addr, *value);
                }
            }
            (Request::WriteCoils { start, values }, Response::WriteOk) => {
                for (i, &b) in values.iter().enumerate() {
                    self.coils.insert(start + i as u16, b);
                }
            }
            (Request::WriteRegisters { start, values }, Response::WriteOk) => {
                for (i, &v) in values.iter().enumerate() {
                    let a = start + i as u16;
                    if a < boards::HOLD_ADDRESS {
                        self.holding.insert(a, v);
                    }
                }
            }
            _ => {}
        }
    }

    pub fn h(&self, a: u16) -> Option<u16> {
        self.holding.get(&a).copied()
    }
    pub fn i(&self, a: u16) -> Option<u16> {
        self.input.get(&a).copied()
    }
    pub fn coil(&self, a: u16) -> Option<bool> {
        self.coils.get(&a).copied()
    }
    pub fn di(&self, a: u16) -> Option<bool> {
        self.discrete.get(&a).copied()
    }
    pub fn regs(&self, table: Table, start: u16, n: u16) -> Option<Vec<u16>> {
        let map = if table == Table::HoldingRegisters { &self.holding } else { &self.input };
        (start..start + n).map(|a| map.get(&a).copied()).collect()
    }
}

/// What a user request was for, so its reply can be acted on.
#[derive(Debug, Clone)]
pub enum Pending {
    /// A write; the text describes it for error messages.
    Write(String),
    /// A plain read (refreshes the cache).
    Read,
    AddressChange { old: u8, new: u8 },
    BaudChange { baud: u32 },
    /// Raw register tool.
    Raw,
    /// Fill the ui2 text editor of this display from the reply.
    UiText { display: usize },
}

/// Something the UI wants done; collected while drawing, carried out after.
pub enum Action {
    Request { slave: u8, req: Request, kind: Pending },
    SelfTest { slave: u8, board: BoardType },
    Confirm(Confirm),
    Forget(u8),
    Status(String, bool),
}

impl Action {
    pub fn write_reg(slave: u8, addr: u16, value: u16, what: impl Into<String>) -> Self {
        Action::Request { slave, req: Request::WriteRegister { addr, value }, kind: Pending::Write(what.into()) }
    }
    pub fn write_regs(slave: u8, start: u16, values: Vec<u16>, what: impl Into<String>) -> Self {
        Action::Request { slave, req: Request::WriteRegisters { start, values }, kind: Pending::Write(what.into()) }
    }
    pub fn write_coil(slave: u8, addr: u16, on: bool, what: impl Into<String>) -> Self {
        Action::Request { slave, req: Request::WriteCoil { addr, on }, kind: Pending::Write(what.into()) }
    }
    pub fn write_coils(slave: u8, start: u16, values: Vec<bool>, what: impl Into<String>) -> Self {
        Action::Request { slave, req: Request::WriteCoils { start, values }, kind: Pending::Write(what.into()) }
    }
    pub fn read(slave: u8, table: Table, start: u16, count: u16, kind: Pending) -> Self {
        Action::Request { slave, req: Request::Read { table, start, count }, kind }
    }
}

/// A question shown before a disruptive action.
pub struct Confirm {
    pub title: String,
    pub text: String,
    pub ok_label: String,
    pub actions: Vec<Action>,
}

#[derive(Debug, Clone, Default)]
pub struct SelfTestView {
    pub running: bool,
    pub checks: Vec<Check>,
}

/// Per-board UI state (edit buffers etc.).
#[derive(Debug, Clone)]
pub struct BoardUi {
    /// Holding register edits not written yet (value in display units).
    pub edits: HashMap<u16, f64>,
    pub new_address: u8,
    pub new_baud: u32,
    pub text: [String; 2],
    pub text_requested: bool,
    pub soc_set: f64,
    pub all_thresholds: f64,
    pub backlight: [Option<f64>; 2],
    pub selftest: Option<SelfTestView>,
}

impl Default for BoardUi {
    fn default() -> Self {
        BoardUi {
            edits: HashMap::new(),
            new_address: 2,
            new_baud: boards::DEFAULT_BAUD,
            text: Default::default(),
            text_requested: false,
            soc_set: 50.0,
            all_thresholds: 300.0,
            backlight: [None, None],
            selftest: None,
        }
    }
}

/// A board on the bus (found by a scan or added by hand).
#[derive(Debug, Clone)]
pub struct BoardEntry {
    pub address: u8,
    pub code: u16,
    pub kind: Option<BoardType>,
    pub scan_info: Option<SharedInfo>,
    pub cache: RegCache,
    pub ui: BoardUi,
    pub last_error: Option<String>,
    pub last_ok: Option<Instant>,
}

impl BoardEntry {
    pub fn new(address: u8, code: u16, scan_info: Option<SharedInfo>) -> Self {
        let mut ui = BoardUi { new_address: if address < 247 { address + 1 } else { 1 }, ..Default::default() };
        if let Some(BoardType::Bat1) = BoardType::from_code(code) {
            ui.soc_set = 100.0;
        }
        BoardEntry {
            address,
            code,
            kind: BoardType::from_code(code),
            scan_info,
            cache: RegCache::default(),
            ui,
            last_error: None,
            last_ok: None,
        }
    }

    /// Shared info from the latest poll, else from the scan.
    pub fn info(&self) -> Option<SharedInfo> {
        self.cache
            .regs(Table::InputRegisters, boards::INPUT_SHARED, boards::INPUT_SHARED_COUNT)
            .and_then(|r| SharedInfo::decode(&r))
            .or(self.scan_info)
    }

    pub fn type_name(&self) -> String {
        boards::board_type_name(self.code)
    }

    pub fn title(&self) -> String {
        format!("{}: {}", self.address, self.type_name())
    }

    /// Requests that keep this board's tab live.
    pub fn poll_list(&self) -> Vec<(u8, Request)> {
        let a = self.address;
        let mut v = vec![
            (a, Request::Read { table: Table::InputRegisters, start: boards::INPUT_SHARED, count: 4 }),
            (a, Request::Read { table: Table::HoldingRegisters, start: boards::HOLD_ADDRESS, count: 2 }),
        ];
        let Some(kind) = self.kind else { return v };
        let l = kind.layout();
        let holding = if kind == BoardType::Ui2 { 7 } else { l.holding };
        for (table, n) in [
            (Table::Coils, l.coils),
            (Table::DiscreteInputs, l.discrete),
            (Table::InputRegisters, l.input),
            (Table::HoldingRegisters, holding),
        ] {
            if n > 0 {
                v.push((a, Request::Read { table, start: 0, count: n }));
            }
        }
        v
    }
}
