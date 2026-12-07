//! A Modbus RTU slave that behaves like the board firmware's `modbus_rtu.c`
//! (same function codes, limits, exceptions and shared registers 100+), backed
//! by plain register tables. Used for tests and for simulated boards.

use std::collections::HashMap;

use crate::boards::{self, BoardType, Layout};
use crate::modbus::{Table, append_crc, crc_ok, pack_bits, unpack_bits};

pub const EX_FUNCTION: u8 = 1;
pub const EX_ADDRESS: u8 = 2;
pub const EX_VALUE: u8 = 3;

/// A board's own registers (addresses below 100).
#[derive(Debug, Clone)]
pub struct RegisterBank {
    pub coils: Vec<bool>,
    pub discrete: Vec<bool>,
    pub input: Vec<u16>,
    pub holding: Vec<u16>,
    /// Allowed value range per holding register; others take any value.
    pub limits: HashMap<u16, (u16, u16)>,
    /// Holding registers that take only these values (commands).
    pub choices: HashMap<u16, Vec<u16>>,
    /// Holding registers that read as 0 (commands).
    pub write_only: Vec<u16>,
    /// Holding registers whose writes are ignored (reserved).
    pub ignored: Vec<u16>,
    /// Extra check of a holding write (register, value) against the bank as
    /// it is, for rules a range can't express (signed ranges, one setting
    /// against another, a command that can't run now): false = exception 03.
    pub accept: Option<fn(&RegisterBank, u16, u16) -> bool>,
    /// Holding 0 mirrors the coils as bits (io16, tc4, ui2, bat1).
    pub coils_in_holding0: bool,
    /// Called after every write so derived values can follow.
    pub after_write: Option<fn(&mut RegisterBank)>,
}

impl RegisterBank {
    pub fn new(layout: Layout) -> Self {
        RegisterBank {
            coils: vec![false; layout.coils as usize],
            discrete: vec![false; layout.discrete as usize],
            input: vec![0; layout.input as usize],
            holding: vec![0; layout.holding as usize],
            limits: HashMap::new(),
            choices: HashMap::new(),
            write_only: Vec::new(),
            ignored: Vec::new(),
            accept: None,
            coils_in_holding0: false,
            after_write: None,
        }
    }

    pub fn count(&self, table: Table) -> u16 {
        (match table {
            Table::Coils => self.coils.len(),
            Table::DiscreteInputs => self.discrete.len(),
            Table::InputRegisters => self.input.len(),
            Table::HoldingRegisters => self.holding.len(),
        }) as u16
    }

    fn sync_holding0(&mut self) {
        if self.coils_in_holding0 && !self.holding.is_empty() {
            self.holding[0] = self.coils.iter().enumerate().fold(0, |a, (i, &c)| a | ((c as u16) << i));
        }
    }

    fn set_coil(&mut self, addr: u16, on: bool) {
        self.coils[addr as usize] = on;
        self.sync_holding0();
    }

    fn get_holding(&self, addr: u16) -> u16 {
        if self.write_only.contains(&addr) { 0 } else { self.holding[addr as usize] }
    }

    fn set_holding(&mut self, addr: u16, value: u16) -> Result<(), u8> {
        if let Some(&(lo, hi)) = self.limits.get(&addr)
            && !(lo..=hi).contains(&value)
        {
            return Err(EX_VALUE);
        }
        if let Some(c) = self.choices.get(&addr)
            && !c.contains(&value)
        {
            return Err(EX_VALUE);
        }
        if let Some(f) = self.accept
            && !f(self, addr, value)
        {
            return Err(EX_VALUE);
        }
        if self.ignored.contains(&addr) {
            return Ok(());
        }
        if addr == 0 && self.coils_in_holding0 {
            if (value as u32) >> self.coils.len() != 0 {
                return Err(EX_VALUE);
            }
            for (i, c) in self.coils.iter_mut().enumerate() {
                *c = (value >> i) & 1 != 0;
            }
        }
        self.holding[addr as usize] = value;
        Ok(())
    }

    /// A bank shaped and filled like a freshly started board of `board`.
    pub fn for_board(board: BoardType) -> Self {
        let mut b = RegisterBank::new(board.layout());
        match board {
            BoardType::Io16 | BoardType::Tc4 => {
                b.coils_in_holding0 = true;
                b.holding[2] = 20;
                b.limits.insert(2, (0, boards::io16::DEBOUNCE_MAX));
                if board == BoardType::Tc4 {
                    // 21.5 C on TC1, TC2 open, cold junctions 20.00 C
                    b.input[1] = 215;
                    b.input[2] = boards::S16_FAULT;
                    b.input[6] = 1;
                    b.input[3] = (-50i16) as u16;
                    for i in 9..13 {
                        b.input[i] = 2000;
                    }
                }
            }
            BoardType::Ui2 => {
                b.coils_in_holding0 = true;
                b.holding[1] = 80;
                b.holding[3] = 60;
                b.holding[5] = 4;
                b.holding[6] = 20;
                b.limits.insert(1, (0, 100));
                b.limits.insert(4, (0, 100));
                b.limits.insert(5, (1, 4));
                b.limits.insert(7, (0, 3));
                b.ignored = vec![2, 8, 9];
                b.input[13] = 1;
                for (i, line) in ["ui2", "address 1", "no master yet", ""].iter().enumerate() {
                    let r = boards::ui2::line_reg(i) as usize;
                    b.holding[r..r + 10].copy_from_slice(&boards::ui2::pack_line(line));
                }
            }
            BoardType::Bat1 => {
                b.coils_in_holding0 = true;
                for d in boards::bat1::SETTINGS.iter() {
                    b.holding[d.addr as usize] = d.default as i16 as u16;
                }
                b.holding[27] = 800;
                b.limits.insert(26, (0, 4));
                b.limits.insert(27, (0, 1000));
                for a in 18..26 {
                    b.limits.insert(a, (0, 15));
                }
                b.write_only = vec![26];
                b.input[0] = 12850;
                b.input[1] = (-350i16) as u16;
                b.input[2] = (-45i16) as u16;
                b.input[3] = 800;
                b.input[4] = 8000;
                b.input[5] = 1371;
                b.input[6] = boards::U16_NONE;
                b.input[7] = 215;
                b.input[8] = boards::S16_FAULT;
                b.input[11] = 0b1001;
                b.input[13] = boards::U16_NONE;
                b.after_write = Some(bat1_after_write);
            }
            BoardType::Ac2 => {
                for s in boards::ac2::SETTINGS.iter() {
                    b.holding[s.def.addr as usize] = s.def.default as i16 as u16;
                    if !s.def.signed {
                        b.limits.insert(s.def.addr, (s.min as u16, s.max as u16));
                    }
                }
                b.write_only = vec![boards::ac2::HOLD_COMMAND];
                // 120/240 V shore power, air conditioner on L1, water heater on L2
                let input: [u16; 26] = [
                    0b11, 1205, 1198, 2281, 1395, 1088, 2545, 1669, 2749, 1671, 926, 999, 6001,
                    (-1800i16) as u16, 0, 12345, 0, 6789, 0, 19134, 1280, 42, 1180, 1221, 1175, 1210,
                ];
                b.input.copy_from_slice(&input);
                b.discrete[0] = true;
                b.discrete[1] = true;
                b.after_write = Some(ac2_after_write);
            }
            BoardType::Dc3 => {
                use boards::dc3;
                for ch in 0..dc3::CHANNELS {
                    for n in 0..dc3::CH_REGS as usize {
                        let s = dc3::setting(ch, n).expect("setting");
                        b.holding[s.def.addr as usize] = s.def.default as i16 as u16;
                        if !s.def.signed {
                            b.limits.insert(s.def.addr, (s.min as u16, s.max as u16));
                        }
                    }
                }
                b.holding[dc3::HOLD_AVG as usize] = dc3::AVG_DEFAULT;
                b.limits.insert(dc3::HOLD_AVG, (1, 1024));
                b.write_only = vec![dc3::HOLD_COMMAND];
                // CH1 a 12.8 V battery feed (4 A load), CH2 solar charging (reverse), CH3 idle
                let ch1: [u16; 16] = [0x11, 1280, 0, 4000, 0, 512, 0, 1234, 0, 0, 0, 0x8235, 0, 0, 2000, 0];
                let ma = (-5500i32) as u32;
                let dw = (-704i32) as u32;
                let ch2: [u16; 16] = [
                    0x21, 1280, (ma >> 16) as u16, ma as u16, (dw >> 16) as u16, dw as u16,
                    0, 0, 0, 2345, 0, 0, 0x0002, 0xDBBA, (-2750i16) as u16, 0,
                ];
                b.input[..16].copy_from_slice(&ch1);
                b.input[16..32].copy_from_slice(&ch2);
                b.input[32] = 0x01;
                b.input[33] = 1280;
                b.input[48] = 4321;
                for k in 0..3 {
                    for n in 0..8 {
                        b.discrete[8 * k + n] = (b.input[16 * k] >> n) & 1 != 0;
                    }
                }
                b.after_write = Some(dc3_after_write);
            }
            BoardType::Fresh2 => {
                use boards::fresh2::*;
                b.holding.copy_from_slice(&Settings::default().encode());
                b.accept = Some(fresh2_accept);
                b.write_only = vec![HOLD_COMMAND];
                fresh2_after_write(&mut b);
                b.after_write = Some(fresh2_after_write);
            }
            BoardType::Level16 => {
                use boards::level16::*;
                b.holding[..SETTINGS].copy_from_slice(&Settings::default().encode());
                for p in 0..PROBES as u16 {
                    b.limits.insert(HOLD_THRESHOLD + p, (THRESHOLD_MIN, ADC_MAX));
                    b.limits.insert(HOLD_TANK + p, (0, TANKS as u16));
                }
                b.limits.insert(HOLD_HYSTERESIS, (HYSTERESIS_MIN, HYSTERESIS_MAX));
                b.limits.insert(HOLD_DRIVE_HZ, (DRIVE_HZ_MIN, DRIVE_HZ_MAX));
                b.choices.insert(HOLD_COMMAND, vec![0, CMD_DEFAULTS]);
                b.write_only = vec![HOLD_COMMAND];
                level16_after_write(&mut b);
                b.after_write = Some(level16_after_write);
            }
        }
        b
    }
}

/// Raw swing each simulated level16 probe reads while it is in a tank, on the
/// default grouping: tank 1 fresh water 3 of 4 probes (about 2800 counts),
/// tank 2 grey water full (2000), tank 3 black water 1 probe (1500), tank 4
/// empty; dry probes about 20.
pub const LEVEL16_SWING: [u16; boards::level16::PROBES] =
    [2800, 2800, 2800, 20, 2000, 2000, 2000, 2000, 1500, 20, 20, 20, 20, 20, 20, 20];

fn level16_after_write(b: &mut RegisterBank) {
    // what the firmware's sweep reports for LEVEL16_SWING under the present
    // settings (no slosh delay: a change shows at once)
    use boards::level16::*;
    if b.holding[HOLD_COMMAND as usize] == CMD_DEFAULTS {
        b.holding[..SETTINGS].copy_from_slice(&Settings::default().encode());
    }
    b.holding[HOLD_COMMAND as usize] = 0;
    let s = Settings::decode(&b.holding).expect("level16 holding");
    let mut wet = [false; PROBES];
    for p in 0..PROBES {
        let used = s.tanks[p] != 0;
        let sw = if used { LEVEL16_SWING[p] } else { 0 };
        // wet above the threshold, dry below threshold x hysteresis, else as it was
        let hyst = (sw as u32) * 100 >= s.thresholds[p] as u32 * s.hysteresis_pct as u32 && b.discrete[p];
        wet[p] = used && (sw > s.thresholds[p] || hyst);
        b.input[(INPUT_SWING as usize) + p] = sw;
    }
    let bits = |v: &[bool; PROBES]| v.iter().enumerate().fold(0u16, |a, (i, &w)| a | ((w as u16) << i));
    let fault = order_suspects(&wet, &s.tanks);
    b.discrete.copy_from_slice(&wet);
    b.input[INPUT_WET as usize] = bits(&wet);
    b.input[INPUT_FAULT as usize] = fault;
    b.input[INPUT_CHANGING as usize] = 0;
    let mut tank_fault = 0u16;
    for k in 0..TANKS {
        let t = k as u16 + 1;
        b.input[INPUT_LEVEL as usize + k] = tank_level(&wet, &s.tanks, t);
        b.input[INPUT_COUNT as usize + k] = s.tank_count(t);
        if tank_probes(&s.tanks, t).iter().any(|&p| boards::bit(fault, p)) {
            tank_fault |= 1 << k;
        }
    }
    b.input[INPUT_TANK_FAULT as usize] = tank_fault;
}

/// What the simulated fresh2's sensors see. The ratios (SIG / S5V, 0.0001)
/// put about 90 mm of water over sensor 1 and 30 mm over sensor 2 with the
/// default zero and full scale (24.1 and 8.0 gal on the default fill table).
pub const FRESH2_RATIO: [u16; boards::fresh2::TANKS] = [2412, 1471];
/// SCL3300 angle X, Y, Z (0.01 deg): with the default axes and no zero, pitch
/// +1.52 deg (past the near band: OUT6 on) and roll -0.38 deg (between the
/// bands: OUT1 blinks). Command 1 makes both level (OUT2, OUT5).
pub const FRESH2_ANGLES: [i16; 3] = [152, -38, 8985];
pub const FRESH2_S5V_MV: u16 = 5020;
pub const FRESH2_AUX_MV: u16 = 1234;
/// SCL3300 temperature, 0.1 deg C, and motion, mg peak to peak.
pub const FRESH2_TEMP: i16 = 235;
pub const FRESH2_MOTION: u16 = 3;
/// Sensor readings so far (input +7), per tank.
pub const FRESH2_READINGS: [u16; boards::fresh2::TANKS] = [1234, 1233];

fn fresh2_accept(b: &RegisterBank, a: u16, v: u16) -> bool {
    use boards::fresh2::*;
    let s = Settings::decode(&b.holding).expect("fresh2 holding");
    if !s.accepts(a, v) {
        return false;
    }
    if a != HOLD_COMMAND {
        return true;
    }
    // a command that can't run now: zeroing a tank needs a reading (and a
    // ratio of 0.5 or less); the tilt zero always can here (never moving)
    match v {
        CMD_TILT_ZERO => FRESH2_ANGLES.iter().all(|x| x.abs() <= 9000),
        c if c >= CMD_ZERO_TANK && c < CMD_ZERO_TANK + TANKS as u16 => {
            let k = (c - CMD_ZERO_TANK) as usize;
            b.input[tank_input(k, TI_STATUS) as usize] & FS_OK != 0 && FRESH2_RATIO[k] <= 5000
        }
        _ => true,
    }
}

fn fresh2_after_write(b: &mut RegisterBank) {
    // run a command (holding 11), then work out every input as the firmware
    // would for the fixed sensor values above (never moving, pump off, the
    // LEDs never time out)
    use boards::fresh2::*;
    let cmd = b.holding[HOLD_COMMAND as usize];
    b.holding[HOLD_COMMAND as usize] = 0;
    match cmd {
        CMD_TILT_ZERO => {
            for (k, &x) in FRESH2_ANGLES.iter().enumerate() {
                b.holding[HOLD_ZERO as usize + k] = x as u16;
            }
        }
        CMD_DEFAULTS => b.holding.copy_from_slice(&Settings::default().encode()),
        c if c >= CMD_ZERO_TANK && c < CMD_ZERO_TANK + TANKS as u16 => {
            let k = (c - CMD_ZERO_TANK) as usize;
            b.holding[tank_reg(k, T_ZERO) as usize] = FRESH2_RATIO[k];
        }
        _ => {}
    }
    let s = Settings::decode(&b.holding).expect("fresh2 holding");
    let angle = FRESH2_ANGLES.map(|x| x as f64);
    let (p, r) = s.pitch_roll(angle);
    let (pitch, roll) = (s16_of(p) as i16, s16_of(r) as i16);
    let lim = s.tilt_limit as f64 * 10.0;
    let tilted = p.abs() > lim || r.abs() > lim;
    for k in 0..TANKS {
        let t = &s.tanks[k];
        let mut q = Tank { status: FS_UNUSED, ..Default::default() };
        if t.in_use != 0 {
            let ratio = FRESH2_RATIO[k] as f64 / 10000.0;
            let head = t.head_mm(ratio);
            let (depth, h) = t.tilt_correct(head, p / 100.0, r / 100.0);
            let mut st = FS_OK;
            if tilted {
                st |= FS_TILT;
            }
            if head < 1.0 && h > 1.0 {
                st |= FS_DRY_END;
            }
            let (vol, pct) = match t.table_volume(depth) {
                Some((v, pc, over)) => {
                    if over {
                        st |= FS_OVER;
                    }
                    (v, pc)
                }
                None => {
                    st |= FS_TABLE;
                    (0.0, 0.0)
                }
            };
            q = Tank {
                volume: u16_of(vol),
                percent: u16_of(pct.clamp(0.0, 1000.0)),
                depth: s16_of(depth * 10.0) as i16,
                head: s16_of(head * 10.0) as i16,
                ratio: FRESH2_RATIO[k],
                signal_mv: u16_of(ratio * FRESH2_S5V_MV as f64),
                status: st,
                readings: FRESH2_READINGS[k],
            };
        }
        let at = tank_input(k, 0) as usize;
        b.input[at..at + TANK_INPUTS as usize].copy_from_slice(&q.encode());
    }
    b.input[INPUT_STATUS as usize] = ST_MCP | ST_SCL | if tilted { ST_TILT } else { 0 };
    b.input[INPUT_AUX_MV as usize] = FRESH2_AUX_MV;
    b.input[INPUT_AUX_RATIO as usize] = u16_of(FRESH2_AUX_MV as f64 * 10000.0 / FRESH2_S5V_MV as f64);
    b.input[INPUT_S5V_MV as usize] = FRESH2_S5V_MV;
    b.input[INPUT_PITCH as usize] = pitch as u16;
    b.input[INPUT_ROLL as usize] = roll as u16;
    for (k, &x) in FRESH2_ANGLES.iter().enumerate() {
        b.input[INPUT_ANGLE as usize + k] = x as u16;
    }
    b.input[INPUT_TEMP as usize] = FRESH2_TEMP as u16;
    b.input[INPUT_SCL_STATUS as usize] = 0;
    b.input[INPUT_MOTION as usize] = FRESH2_MOTION;
    let (on, blink) = led_pattern(&s, pitch, roll, true, &mut [Zone::Level; 2]);
    let leds = led_bits(on, blink, false);
    b.input[INPUT_LEDS as usize] = leds;
    b.discrete[DISC_PUMP as usize] = false;
    b.discrete[DISC_MOVING as usize] = false;
    for n in 0..OUTS {
        b.discrete[DISC_OUT as usize + n] = boards::bit(leds, n);
    }
}

fn dc3_after_write(b: &mut RegisterBank) {
    // holding 31 is a command: act on it, then it reads 0 again
    use boards::dc3::{CH_INPUTS, Command, HOLD_COMMAND};
    let clear = |b: &mut RegisterBank, k: usize| {
        let s = k * CH_INPUTS as usize;
        b.input[s + 6..s + 14].fill(0);
    };
    match Command::from_code(b.holding[HOLD_COMMAND as usize]) {
        Some(Command::ResetAll) => (0..3).for_each(|k| clear(b, k)),
        Some(Command::Reset(k)) => clear(b, k as usize),
        Some(Command::ClearOverCurrent) => {
            for k in 0..3 {
                b.input[k * CH_INPUTS as usize] &= !boards::dc3::ST_OC;
                b.discrete[8 * k + 1] = false;
            }
        }
        _ => {}
    }
    b.holding[HOLD_COMMAND as usize] = 0;
}

fn ac2_after_write(b: &mut RegisterBank) {
    // holding 13 is a command: act on it, then it reads 0 again
    let cmd = b.holding[boards::ac2::HOLD_COMMAND as usize];
    if cmd == boards::ac2::Command::ResetEnergy.code() {
        b.input[14..20].fill(0);
    } else if cmd == boards::ac2::Command::ResetMinMax.code() {
        b.input[22..26].fill(0);
    }
    b.holding[boards::ac2::HOLD_COMMAND as usize] = 0;
}

fn bat1_after_write(b: &mut RegisterBank) {
    // Manual outputs follow their coil; the others follow their (absent) alarm.
    let mut out = 0u16;
    for i in 0..8 {
        let mode = boards::bat1::OutputMode::decode(b.holding[18 + i]);
        let on = match mode {
            boards::bat1::OutputMode::Manual => b.coils[i],
            boards::bat1::OutputMode::Follow { alarm, inverted } => ((b.input[9] >> alarm) & 1 != 0) != inverted,
            boards::bat1::OutputMode::Other(_) => false,
        };
        out |= (on as u16) << i;
    }
    b.input[10] = out;
    b.input[3] = b.holding[27];
}

/// A simulated slave node.
#[derive(Debug, Clone)]
pub struct SimSlave {
    pub bank: RegisterBank,
    pub address: u8,
    pub baud: u32,
    pub version: u16,
    pub board_code: u16,
    pub frames_ok: u16,
    pub frames_bad_crc: u16,
    /// Holding 100/101 writes take effect (address change etc.).
    pub allow_config: bool,
}

impl SimSlave {
    pub fn new(board: BoardType, address: u8) -> Self {
        let version = match board {
            BoardType::Io16 => 0x0201,
            BoardType::Tc4 => 0x0202,
            BoardType::Ui2 => 0x0200,
            BoardType::Bat1 | BoardType::Ac2 => 0x0101,
            _ => 0x0100,
        };
        SimSlave {
            bank: RegisterBank::for_board(board),
            address,
            baud: boards::DEFAULT_BAUD,
            version,
            board_code: board.code(),
            frames_ok: 0,
            frames_bad_crc: 0,
            allow_config: true,
        }
    }

    fn reg_exists(&self, table: Table, a: u16) -> bool {
        if a < self.bank.count(table) {
            return true;
        }
        match table {
            Table::HoldingRegisters => a == 100 || a == 101,
            Table::InputRegisters => (100..=103).contains(&a),
            _ => false,
        }
    }

    fn range_ok(&self, table: Table, start: u16, n: u16) -> bool {
        (start as u32..start as u32 + n as u32).all(|a| a <= 0xFFFF && self.reg_exists(table, a as u16))
    }

    fn reg_read(&self, table: Table, a: u16) -> u16 {
        if a < self.bank.count(table) {
            return match table {
                Table::HoldingRegisters => self.bank.get_holding(a),
                _ => self.bank.input[a as usize],
            };
        }
        match (table, a) {
            (Table::HoldingRegisters, 100) => self.address as u16,
            (Table::HoldingRegisters, _) => (self.baud / 100) as u16,
            (_, 100) => self.version,
            (_, 101) => self.frames_ok,
            (_, 102) => self.frames_bad_crc,
            _ => self.board_code,
        }
    }

    fn reg_write(&mut self, a: u16, v: u16) -> Result<(), u8> {
        if a < self.bank.count(Table::HoldingRegisters) {
            return self.bank.set_holding(a, v);
        }
        if a == 100 {
            if !(1..=247).contains(&v) {
                return Err(EX_VALUE);
            }
            if self.allow_config {
                self.address = v as u8;
            }
            return Ok(());
        }
        match boards::reg_to_baud(v) {
            Some(b) => {
                if self.allow_config {
                    self.baud = b;
                }
                Ok(())
            }
            None => Err(EX_VALUE),
        }
    }

    /// Handle one complete request frame; returns the reply, if any.
    pub fn handle(&mut self, f: &[u8]) -> Option<Vec<u8>> {
        if f.len() < 4 {
            return None;
        }
        if !crc_ok(f) {
            self.frames_bad_crc = self.frames_bad_crc.wrapping_add(1);
            return None;
        }
        let broadcast = f[0] == 0;
        if f[0] != self.address && !broadcast {
            return None;
        }
        self.frames_ok = self.frames_ok.wrapping_add(1);
        let p = &f[1..f.len() - 2];
        let fc = p[0];
        let be = |i: usize| u16::from_be_bytes([p[i], p[i + 1]]);
        let mut out = vec![self.address, fc];
        let result: Result<(), u8> = (|| {
            match fc {
                1 | 2 => {
                    let table = if fc == 1 { Table::Coils } else { Table::DiscreteInputs };
                    if p.len() != 5 {
                        return Err(EX_VALUE);
                    }
                    let (start, cnt) = (be(1), be(3));
                    if !(1..=2000).contains(&cnt) {
                        return Err(EX_VALUE);
                    }
                    if start as u32 + cnt as u32 > self.bank.count(table) as u32 {
                        return Err(EX_ADDRESS);
                    }
                    let src = if fc == 1 { &self.bank.coils } else { &self.bank.discrete };
                    let bits = &src[start as usize..(start + cnt) as usize];
                    let packed = pack_bits(bits);
                    out.push(packed.len() as u8);
                    out.extend_from_slice(&packed);
                }
                3 | 4 => {
                    let table = if fc == 3 { Table::HoldingRegisters } else { Table::InputRegisters };
                    if p.len() != 5 {
                        return Err(EX_VALUE);
                    }
                    let (start, cnt) = (be(1), be(3));
                    if !(1..=125).contains(&cnt) {
                        return Err(EX_VALUE);
                    }
                    if !self.range_ok(table, start, cnt) {
                        return Err(EX_ADDRESS);
                    }
                    out.push((cnt * 2) as u8);
                    for i in 0..cnt {
                        out.extend_from_slice(&self.reg_read(table, start + i).to_be_bytes());
                    }
                }
                5 => {
                    if p.len() != 5 {
                        return Err(EX_VALUE);
                    }
                    let (a, v) = (be(1), be(3));
                    if v != 0xFF00 && v != 0 {
                        return Err(EX_VALUE);
                    }
                    if a >= self.bank.count(Table::Coils) {
                        return Err(EX_ADDRESS);
                    }
                    self.bank.set_coil(a, v == 0xFF00);
                    out.extend_from_slice(&p[1..5]);
                }
                6 => {
                    if p.len() != 5 {
                        return Err(EX_VALUE);
                    }
                    let a = be(1);
                    if !self.reg_exists(Table::HoldingRegisters, a) {
                        return Err(EX_ADDRESS);
                    }
                    self.reg_write(a, be(3))?;
                    out.extend_from_slice(&p[1..5]);
                }
                15 => {
                    if p.len() < 6 {
                        return Err(EX_VALUE);
                    }
                    let (start, cnt, nb) = (be(1), be(3), p[5] as usize);
                    if !(1..=1968).contains(&cnt) || nb != (cnt as usize).div_ceil(8) || p.len() != 6 + nb {
                        return Err(EX_VALUE);
                    }
                    if start as u32 + cnt as u32 > self.bank.count(Table::Coils) as u32 {
                        return Err(EX_ADDRESS);
                    }
                    let bits = unpack_bits(&p[6..], cnt as usize);
                    for (i, b) in bits.into_iter().enumerate() {
                        self.bank.set_coil(start + i as u16, b);
                    }
                    out.extend_from_slice(&p[1..5]);
                }
                16 => {
                    if p.len() < 6 {
                        return Err(EX_VALUE);
                    }
                    let (start, cnt, nb) = (be(1), be(3), p[5] as usize);
                    if !(1..=123).contains(&cnt) || nb != cnt as usize * 2 || p.len() != 6 + nb {
                        return Err(EX_VALUE);
                    }
                    if !self.range_ok(Table::HoldingRegisters, start, cnt) {
                        return Err(EX_ADDRESS);
                    }
                    // all or nothing, as the firmware (modbus_rtu.c): a refused value
                    // puts back the registers already written, last first
                    let mut was = Vec::with_capacity(cnt as usize);
                    for i in 0..cnt as usize {
                        let a = start + i as u16;
                        let old = self.reg_read(Table::HoldingRegisters, a);
                        if let Err(ex) = self.reg_write(a, be(6 + 2 * i)) {
                            for (j, v) in was.iter().enumerate().rev() {
                                let _ = self.reg_write(start + j as u16, *v);
                            }
                            return Err(ex);
                        }
                        was.push(old);
                    }
                    out.extend_from_slice(&p[1..5]);
                }
                _ => return Err(EX_FUNCTION),
            }
            Ok(())
        })();
        if fc != 1 && fc != 2 && fc != 3 && fc != 4
            && let Some(f) = self.bank.after_write
        {
            f(&mut self.bank);
        }
        if broadcast {
            return None;
        }
        if let Err(ex) = result {
            out = vec![out[0], fc | 0x80, ex];
        }
        append_crc(&mut out);
        Some(out)
    }
}

/// Several simulated slaves on one bus (each answers its own address).
#[derive(Debug, Clone, Default)]
pub struct SimBus {
    pub slaves: Vec<SimSlave>,
}

impl SimBus {
    pub fn handle(&mut self, frame: &[u8]) -> Option<Vec<u8>> {
        let mut reply = None;
        for s in self.slaves.iter_mut() {
            if let Some(r) = s.handle(frame) {
                reply = Some(r);
            }
        }
        reply
    }
}

/// Length of a request frame judging from its first bytes (`None` until known).
pub fn request_len(partial: &[u8]) -> Option<usize> {
    let fc = *partial.get(1)?;
    match fc {
        1..=6 => Some(8),
        15 | 16 => partial.get(6).map(|&n| 7 + n as usize + 2),
        // unknown function: take what has arrived (the slave answers exception 01)
        _ => Some(partial.len().max(4)),
    }
}

/// Serve a simulated bus over TCP, raw RTU frames in both directions (what
/// [`crate::transport::TcpTransport`] speaks). Handles one client at a time
/// and returns when the listener fails.
pub fn serve_tcp(listener: std::net::TcpListener, bus: std::sync::Arc<std::sync::Mutex<SimBus>>) {
    use std::io::{Read, Write};
    for stream in listener.incoming() {
        let Ok(mut s) = stream else { return };
        let _ = s.set_nodelay(true);
        let mut buf: Vec<u8> = Vec::new();
        let mut chunk = [0u8; 512];
        loop {
            let n = match s.read(&mut chunk) {
                Ok(0) | Err(_) => break,
                Ok(n) => n,
            };
            buf.extend_from_slice(&chunk[..n]);
            while let Some(len) = request_len(&buf) {
                if buf.len() < len {
                    break;
                }
                let frame: Vec<u8> = buf.drain(..len).collect();
                let reply = bus.lock().map(|mut b| b.handle(&frame)).unwrap_or(None);
                if let Some(r) = reply
                    && s.write_all(&r).is_err()
                {
                    break;
                }
            }
        }
    }
}
