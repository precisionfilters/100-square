//! Typed views of each board's registers, following
//! `lib/firmware/REGISTERS.md` (the contract with the firmware).

use std::fmt;

use crate::modbus::Table;

// ---- shared registers -------------------------------------------------------

/// Holding register: Modbus address 1-247.
pub const HOLD_ADDRESS: u16 = 100;
/// Holding register: baud rate / 100.
pub const HOLD_BAUD: u16 = 101;
/// Input registers 100-103: version, good frames, bad-CRC frames, board type.
pub const INPUT_SHARED: u16 = 100;
pub const INPUT_SHARED_COUNT: u16 = 4;

/// Baud rates a board accepts (holding 101 holds these / 100).
pub const BAUDS: [u32; 8] = [1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200];
pub const DEFAULT_BAUD: u32 = 19200;
pub const DEFAULT_ADDRESS: u8 = 1;

pub fn baud_to_reg(baud: u32) -> Option<u16> {
    BAUDS.contains(&baud).then_some((baud / 100) as u16)
}

pub fn reg_to_baud(reg: u16) -> Option<u32> {
    let b = reg as u32 * 100;
    BAUDS.contains(&b).then_some(b)
}

/// Reinterpret a register as s16.
pub fn s16(v: u16) -> i16 {
    v as i16
}

/// Fault / "not available" sentinel for s16 values.
pub const S16_FAULT: u16 = 0x8000;
/// "Never / not applicable" sentinel for unsigned counters and times.
pub const U16_NONE: u16 = 0xFFFF;

/// Scaled s16 with the -32768 fault sentinel: `None` when faulted.
pub fn scaled_s16(v: u16, scale: f64) -> Option<f64> {
    if v == S16_FAULT { None } else { Some(s16(v) as f64 * scale) }
}

/// Unsigned value with the 65535 "none" sentinel.
pub fn opt_u16(v: u16) -> Option<u16> {
    if v == U16_NONE { None } else { Some(v) }
}

pub fn bit(v: u16, n: usize) -> bool {
    (v >> n) & 1 != 0
}

pub fn bits_of(v: u16, n: usize) -> Vec<bool> {
    (0..n).map(|i| bit(v, i)).collect()
}

/// Board type (input register 103).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, PartialOrd, Ord)]
pub enum BoardType {
    Io16 = 1,
    Tc4 = 2,
    Ui2 = 3,
    Bat1 = 5,
    Ac2 = 6,
    Dc3 = 7,
    Fresh2 = 11,
    Level16 = 12,
}

impl BoardType {
    pub const ALL: [BoardType; 8] = [
        BoardType::Io16,
        BoardType::Tc4,
        BoardType::Ui2,
        BoardType::Bat1,
        BoardType::Ac2,
        BoardType::Dc3,
        BoardType::Fresh2,
        BoardType::Level16,
    ];

    pub fn from_code(code: u16) -> Option<Self> {
        match code {
            1 => Some(BoardType::Io16),
            2 => Some(BoardType::Tc4),
            3 => Some(BoardType::Ui2),
            5 => Some(BoardType::Bat1),
            6 => Some(BoardType::Ac2),
            7 => Some(BoardType::Dc3),
            11 => Some(BoardType::Fresh2),
            12 => Some(BoardType::Level16),
            _ => None,
        }
    }

    pub fn code(self) -> u16 {
        self as u16
    }

    pub fn name(self) -> &'static str {
        match self {
            BoardType::Io16 => "io16",
            BoardType::Tc4 => "tc4",
            BoardType::Ui2 => "ui2",
            BoardType::Bat1 => "bat1",
            BoardType::Ac2 => "ac2",
            BoardType::Dc3 => "dc3",
            BoardType::Fresh2 => "fresh2",
            BoardType::Level16 => "level16",
        }
    }

    /// Number of board items in each table (addresses 0 .. n-1).
    pub fn layout(self) -> Layout {
        match self {
            BoardType::Io16 => Layout { coils: 16, discrete: 7, input: 1, holding: 3 },
            BoardType::Tc4 => Layout { coils: 8, discrete: 8, input: 13, holding: 3 },
            BoardType::Ui2 => Layout { coils: 8, discrete: 10, input: 14, holding: 50 },
            BoardType::Bat1 => Layout { coils: 8, discrete: 7, input: 14, holding: 28 },
            BoardType::Ac2 => Layout { coils: 0, discrete: 16, input: 26, holding: 14 },
            BoardType::Dc3 => Layout { coils: 0, discrete: 24, input: 49, holding: 32 },
            BoardType::Fresh2 => Layout { coils: 0, discrete: 10, input: 29, holding: 70 },
            BoardType::Level16 => Layout { coils: 0, discrete: 16, input: 28, holding: 36 },
        }
    }
}

impl fmt::Display for BoardType {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(self.name())
    }
}

/// Name for a raw board type code, "unknown (7)" when not known.
pub fn board_type_name(code: u16) -> String {
    match BoardType::from_code(code) {
        Some(t) => t.name().to_string(),
        None if code == 0 => "not set (0)".to_string(),
        None => format!("unknown ({})", code),
    }
}

/// Item counts of a board's own tables.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Layout {
    pub coils: u16,
    pub discrete: u16,
    pub input: u16,
    pub holding: u16,
}

impl Layout {
    pub fn count(&self, table: Table) -> u16 {
        match table {
            Table::Coils => self.coils,
            Table::DiscreteInputs => self.discrete,
            Table::InputRegisters => self.input,
            Table::HoldingRegisters => self.holding,
        }
    }
}

/// Firmware version register: high byte major, low byte minor (0x0201 = 2.1).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Version(pub u16);

impl fmt::Display for Version {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "{}.{}", self.0 >> 8, self.0 & 0xFF)
    }
}

/// Input registers 100-103.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct SharedInfo {
    pub version: Version,
    pub good_frames: u16,
    pub bad_crc_frames: u16,
    pub board_code: u16,
}

impl SharedInfo {
    pub fn decode(r: &[u16]) -> Option<Self> {
        if r.len() < 4 {
            return None;
        }
        Some(SharedInfo { version: Version(r[0]), good_frames: r[1], bad_crc_frames: r[2], board_code: r[3] })
    }

    pub fn board_type(&self) -> Option<BoardType> {
        BoardType::from_code(self.board_code)
    }
}

// ---- io16 -------------------------------------------------------------------

pub mod io16 {
    use super::*;

    pub const OUTPUTS: usize = 16;
    pub const INPUTS: usize = 7;
    pub const HOLD_OUTPUTS: u16 = 0;
    pub const HOLD_WATCHDOG: u16 = 1;
    pub const HOLD_DEBOUNCE: u16 = 2;
    pub const DEBOUNCE_MAX: u16 = 10000;

    /// Input register 0: IN1-7 as bits.
    pub fn inputs(input0: u16) -> [bool; INPUTS] {
        std::array::from_fn(|i| bit(input0, i))
    }

    #[derive(Debug, Clone, Copy, PartialEq, Eq)]
    pub struct Settings {
        pub outputs: u16,
        /// 0.1 s steps, 0 = off.
        pub watchdog: u16,
        pub debounce_ms: u16,
    }

    impl Settings {
        pub fn decode(h: &[u16]) -> Option<Self> {
            (h.len() >= 3).then(|| Settings { outputs: h[0], watchdog: h[1], debounce_ms: h[2] })
        }
        pub fn watchdog_s(&self) -> Option<f64> {
            (self.watchdog != 0).then(|| self.watchdog as f64 / 10.0)
        }
    }

    /// Seconds -> watchdog register (0.1 s steps).
    pub fn watchdog_reg(seconds: f64) -> u16 {
        (seconds * 10.0).round().clamp(0.0, 65535.0) as u16
    }
}

// ---- tc4 --------------------------------------------------------------------

pub mod tc4 {
    use super::*;

    pub const OUTPUTS: usize = 8;
    pub const INPUTS: usize = 8;
    pub const CHANNELS: usize = 4;
    pub const HOLD_OUTPUTS: u16 = 0;
    pub const HOLD_WATCHDOG: u16 = 1;
    pub const HOLD_DEBOUNCE: u16 = 2;

    /// Fault text for input registers 5-8. Codes are bits; several may be set.
    pub fn fault_text(code: u16) -> String {
        if code == 0 {
            return "OK".into();
        }
        let mut parts = Vec::new();
        if code & 1 != 0 {
            parts.push("open circuit");
        }
        if code & 2 != 0 {
            parts.push("short to GND");
        }
        if code & 4 != 0 {
            parts.push("short to VCC");
        }
        if code & 8 != 0 {
            parts.push("converter not answering");
        }
        if code & !0x0F != 0 || parts.is_empty() {
            return format!("fault code {}", code);
        }
        parts.join(", ")
    }

    #[derive(Debug, Clone, PartialEq)]
    pub struct Inputs {
        pub inputs: [bool; INPUTS],
        /// TC1-4 in deg C; `None` = fault (register -32768).
        pub temps: [Option<f64>; CHANNELS],
        pub faults: [u16; CHANNELS],
        /// Cold junction of TC1-4 in deg C; `None` if -32768 (converter not answering).
        pub cold_junction: [Option<f64>; CHANNELS],
    }

    impl Inputs {
        /// Decode input registers 0-12.
        pub fn decode(r: &[u16]) -> Option<Self> {
            if r.len() < 13 {
                return None;
            }
            Some(Inputs {
                inputs: std::array::from_fn(|i| bit(r[0], i)),
                temps: std::array::from_fn(|i| scaled_s16(r[1 + i], 0.1)),
                faults: std::array::from_fn(|i| r[5 + i]),
                cold_junction: std::array::from_fn(|i| scaled_s16(r[9 + i], 0.01)),
            })
        }
    }

    pub use super::io16::{Settings, watchdog_reg};
}

// ---- ui2 --------------------------------------------------------------------

pub mod ui2 {
    use super::*;

    pub const LEDS: usize = 8;
    pub const BUTTONS: usize = 8;
    pub const ENCODERS: usize = 2;
    pub const LINES: usize = 4;
    pub const LINE_CHARS: usize = 20;
    pub const REGS_PER_LINE: u16 = 10;
    pub const DISC_ENC_SWITCH: u16 = 8;

    pub const HOLD_LEDS: u16 = 0;
    pub const HOLD_BACKLIGHT: u16 = 1;
    /// Holding 2 is reserved (was backlight 2 before firmware 2.0).
    pub const HOLD_IDLE_TIMEOUT: u16 = 3;
    pub const HOLD_IDLE_LEVEL: u16 = 4;
    pub const HOLD_EDGES: u16 = 5;
    pub const HOLD_DEBOUNCE: u16 = 6;
    pub const HOLD_SIZE: u16 = 7;
    pub const HOLD_TEXT: u16 = 10;
    pub const TEXT_REGS: u16 = 40;

    /// Display sizes, by holding 7 value: (name, columns, rows). The text
    /// registers are always 4 x 20; a smaller display shows the top-left part.
    pub const SIZES: [(&str, usize, usize); 4] = [("20x4", 20, 4), ("16x2", 16, 2), ("20x2", 20, 2), ("16x4", 16, 4)];

    /// Name of a holding 7 value ("size 9" if out of range).
    pub fn size_name(v: u16) -> String {
        SIZES.get(v as usize).map_or(format!("size {}", v), |s| s.0.to_string())
    }

    /// First holding register of a display line (0-3).
    pub fn line_reg(line: usize) -> u16 {
        HOLD_TEXT + (line as u16) * REGS_PER_LINE
    }

    /// Byte for one character: ASCII printable as is, anything else '?'.
    fn char_byte(c: char) -> u8 {
        if (' '..='~').contains(&c) { c as u8 } else { b'?' }
    }

    /// Pack a line into 10 registers, two characters per register, first
    /// character in the high byte. Shorter text is padded with spaces, longer
    /// text cut at 20 characters.
    pub fn pack_line(text: &str) -> [u16; 10] {
        let mut bytes = [b' '; LINE_CHARS];
        for (i, c) in text.chars().take(LINE_CHARS).enumerate() {
            bytes[i] = char_byte(c);
        }
        std::array::from_fn(|i| ((bytes[2 * i] as u16) << 8) | bytes[2 * i + 1] as u16)
    }

    /// Unpack registers to text (characters below 0x20 show as a space, as on
    /// the LCD; bytes above 0x7E as '?'). Trailing spaces are kept.
    pub fn unpack_line(regs: &[u16]) -> String {
        let mut s = String::with_capacity(regs.len() * 2);
        for &r in regs {
            for b in [(r >> 8) as u8, r as u8] {
                s.push(match b {
                    0..=0x1F => ' ',
                    0x20..=0x7E => b as char,
                    _ => '?',
                });
            }
        }
        s
    }

    /// Pack four lines (40 registers) for one display.
    pub fn pack_display(lines: &[&str]) -> Vec<u16> {
        let mut out = Vec::with_capacity(40);
        for i in 0..LINES {
            out.extend_from_slice(&pack_line(lines.get(i).copied().unwrap_or("")));
        }
        out
    }

    /// Unpack 40 registers into four lines.
    pub fn unpack_display(regs: &[u16]) -> Vec<String> {
        regs.chunks(REGS_PER_LINE as usize).take(LINES).map(unpack_line).collect()
    }

    /// Split multi-line editor text into four lines of at most 20 characters.
    pub fn editor_lines(text: &str) -> [String; LINES] {
        let mut out: [String; LINES] = Default::default();
        for (i, l) in text.lines().take(LINES).enumerate() {
            out[i] = l.chars().take(LINE_CHARS).collect();
        }
        out
    }

    /// A recognisable pattern: a title that fits 16 columns, a ruler, and
    /// the character set.
    pub fn test_pattern() -> [String; LINES] {
        [
            "ui2 display test".to_string(),
            "12345678901234567890".to_string(),
            " !\"#$%&'()*+,-./0123".to_string(),
            "ABCDEFGHIJKLMNOPQRST".to_string(),
        ]
    }

    #[derive(Debug, Clone, PartialEq, Eq)]
    pub struct Inputs {
        pub buttons: [bool; BUTTONS],
        pub encoder_switch: [bool; ENCODERS],
        /// Detents, wrapping s16.
        pub encoder_pos: [i16; ENCODERS],
        pub button_presses: [u16; BUTTONS],
        pub encoder_switch_presses: [u16; ENCODERS],
        pub status: u16,
    }

    impl Inputs {
        /// Decode input registers 0-13.
        pub fn decode(r: &[u16]) -> Option<Self> {
            if r.len() < 14 {
                return None;
            }
            Some(Inputs {
                buttons: std::array::from_fn(|i| bit(r[0], i)),
                encoder_switch: std::array::from_fn(|i| bit(r[0], 8 + i)),
                encoder_pos: [s16(r[1]), s16(r[2])],
                button_presses: std::array::from_fn(|i| r[3 + i]),
                encoder_switch_presses: [r[11], r[12]],
                status: r[13],
            })
        }
        pub fn mcp_ok(&self) -> bool {
            bit(self.status, 0)
        }
        pub fn backlight_idle(&self) -> bool {
            bit(self.status, 1)
        }
    }

    #[derive(Debug, Clone, Copy, PartialEq, Eq)]
    pub struct Settings {
        pub leds: u16,
        pub backlight: u16,
        pub idle_timeout_s: u16,
        pub idle_level: u16,
        pub edges_per_detent: u16,
        pub debounce_ms: u16,
        /// Holding 7: index into SIZES.
        pub size: u16,
    }

    impl Settings {
        /// Decode holding registers 0-7 (2 is reserved).
        pub fn decode(h: &[u16]) -> Option<Self> {
            if h.len() < 8 {
                return None;
            }
            Some(Settings {
                leds: h[0],
                backlight: h[1],
                idle_timeout_s: h[3],
                idle_level: h[4],
                edges_per_detent: h[5],
                debounce_ms: h[6],
                size: h[7],
            })
        }
        pub fn encode(&self) -> [u16; 8] {
            [
                self.leds,
                self.backlight,
                0,
                self.idle_timeout_s,
                self.idle_level,
                self.edges_per_detent,
                self.debounce_ms,
                self.size,
            ]
        }
    }
}

// ---- bat1 -------------------------------------------------------------------

pub mod bat1 {
    use super::*;

    pub const OUTPUTS: usize = 8;
    pub const ALARMS: usize = 7;
    pub const HOLD_OUTPUTS: u16 = 0;
    pub const HOLD_OUT_MODE: u16 = 18;
    pub const HOLD_COMMAND: u16 = 26;
    pub const HOLD_SOC: u16 = 27;

    pub const ALARM_NAMES: [&str; ALARMS] = [
        "low SoC",
        "low voltage",
        "high voltage",
        "too cold to charge",
        "high temperature",
        "sensor fault",
        "any alarm",
    ];

    pub const STATUS_NAMES: [&str; 4] = ["MCP3421 answering", "synced to full", "charging", "discharging"];

    #[derive(Debug, Clone, PartialEq)]
    pub struct Inputs {
        pub voltage_mv: u16,
        /// 0.01 A, + = charging.
        pub current_ca: i16,
        pub power_w: i16,
        /// 0.1 %.
        pub soc: u16,
        /// 0.01 Ah.
        pub remaining_cah: u16,
        /// Minutes; `None` = not discharging.
        pub time_to_empty_min: Option<u16>,
        /// Minutes; `None` = not charging.
        pub time_to_full_min: Option<u16>,
        /// NTC1, NTC2 in deg C; `None` = open or shorted.
        pub ntc: [Option<f64>; 2],
        pub alarms: u16,
        pub outputs: u16,
        pub status: u16,
        /// 0.01 mV.
        pub shunt: i16,
        /// `None` = never synced.
        pub hours_since_full: Option<u16>,
    }

    impl Inputs {
        /// Decode input registers 0-13.
        pub fn decode(r: &[u16]) -> Option<Self> {
            if r.len() < 14 {
                return None;
            }
            Some(Inputs {
                voltage_mv: r[0],
                current_ca: s16(r[1]),
                power_w: s16(r[2]),
                soc: r[3],
                remaining_cah: r[4],
                time_to_empty_min: opt_u16(r[5]),
                time_to_full_min: opt_u16(r[6]),
                ntc: [scaled_s16(r[7], 0.1), scaled_s16(r[8], 0.1)],
                alarms: r[9],
                outputs: r[10],
                status: r[11],
                shunt: s16(r[12]),
                hours_since_full: opt_u16(r[13]),
            })
        }
        pub fn volts(&self) -> f64 {
            self.voltage_mv as f64 / 1000.0
        }
        pub fn amps(&self) -> f64 {
            self.current_ca as f64 / 100.0
        }
        pub fn soc_percent(&self) -> f64 {
            self.soc as f64 / 10.0
        }
        pub fn remaining_ah(&self) -> f64 {
            self.remaining_cah as f64 / 100.0
        }
        pub fn shunt_mv(&self) -> f64 {
            self.shunt as f64 / 100.0
        }
        pub fn alarm(&self, n: usize) -> bool {
            bit(self.alarms, n)
        }
        pub fn output(&self, n: usize) -> bool {
            bit(self.outputs, n)
        }
        pub fn status_bit(&self, n: usize) -> bool {
            bit(self.status, n)
        }
    }

    /// "3 h 25 min" style text for a minutes count.
    pub fn minutes_text(m: Option<u16>) -> String {
        match m {
            None => "--".into(),
            Some(m) if m >= 60 => format!("{} h {:02} min", m / 60, m % 60),
            Some(m) => format!("{} min", m),
        }
    }

    /// One holding register setting (1-17) with its unit and scaling.
    #[derive(Debug, Clone, Copy, PartialEq)]
    pub struct SettingDef {
        pub addr: u16,
        pub name: &'static str,
        /// Unit of the scaled value.
        pub unit: &'static str,
        /// Scaled value = raw * scale.
        pub scale: f64,
        pub signed: bool,
        pub default: i32,
        /// Calibration values: edit with care, never touched by the self test.
        pub calibration: bool,
    }

    impl SettingDef {
        pub fn decimals(&self) -> usize {
            match self.scale {
                s if s >= 1.0 => 0,
                s if s >= 0.1 => 1,
                s if s >= 0.01 => 2,
                s if s >= 0.001 => 3,
                _ => 4,
            }
        }
        /// Raw register -> value in `unit`.
        pub fn to_value(&self, raw: u16) -> f64 {
            let r = if self.signed { s16(raw) as f64 } else { raw as f64 };
            r * self.scale
        }
        /// Value in `unit` -> raw register, `None` if out of the register's range.
        pub fn to_raw(&self, value: f64) -> Option<u16> {
            if !value.is_finite() {
                return None;
            }
            let r = (value / self.scale).round();
            if self.signed {
                (-32768.0..=32767.0).contains(&r).then_some(r as i16 as u16)
            } else {
                (0.0..=65535.0).contains(&r).then_some(r as u16)
            }
        }
        pub fn default_value(&self) -> f64 {
            self.default as f64 * self.scale
        }
    }

    const fn def(addr: u16, name: &'static str, unit: &'static str, scale: f64, signed: bool, default: i32) -> SettingDef {
        SettingDef { addr, name, unit, scale, signed, default, calibration: false }
    }

    const fn cal(addr: u16, name: &'static str, unit: &'static str, scale: f64, signed: bool, default: i32) -> SettingDef {
        SettingDef { addr, name, unit, scale, signed, default, calibration: true }
    }

    /// Holding 1-17 (18-25 are the output modes, see [`OutputMode`]).
    pub const SETTINGS: [SettingDef; 17] = [
        def(1, "Capacity", "Ah", 0.1, false, 1000),
        def(2, "Full-sync voltage", "V", 0.001, false, 14200),
        def(3, "Full-sync tail current", "A", 0.1, false, 20),
        def(4, "Full-sync hold time", "s", 1.0, false, 180),
        def(5, "Empty backstop voltage", "V", 0.001, false, 12000),
        def(6, "Empty backstop SoC", "%", 0.1, false, 50),
        def(7, "Charge efficiency", "%", 0.1, false, 990),
        cal(8, "Shunt rating, current", "A", 1.0, false, 200),
        cal(9, "Shunt rating, voltage", "mV", 0.1, false, 750),
        cal(10, "Current calibration", "x", 0.0001, false, 10000),
        cal(11, "Current offset", "mV", 0.001, true, 0),
        cal(12, "Voltage calibration", "x", 0.0001, false, 10000),
        def(13, "Low SoC alarm", "%", 0.1, false, 200),
        def(14, "Low voltage alarm", "V", 0.001, false, 12200),
        def(15, "High voltage alarm", "V", 0.001, false, 14600),
        def(16, "No-charge temperature", "\u{b0}C", 0.1, true, 0),
        def(17, "High temperature alarm", "\u{b0}C", 0.1, true, 550),
    ];

    pub fn setting(addr: u16) -> Option<&'static SettingDef> {
        SETTINGS.iter().find(|d| d.addr == addr)
    }

    /// Output mode register (holding 18-25): 0 manual, 1-7 follow alarm 0-6,
    /// plus 8 to invert.
    #[derive(Debug, Clone, Copy, PartialEq, Eq)]
    pub enum OutputMode {
        Manual,
        Follow { alarm: u8, inverted: bool },
        /// A value the contract does not define (8 = "inverted manual", >15).
        Other(u16),
    }

    impl OutputMode {
        pub fn decode(raw: u16) -> Self {
            match raw {
                0 => OutputMode::Manual,
                1..=7 => OutputMode::Follow { alarm: (raw - 1) as u8, inverted: false },
                9..=15 => OutputMode::Follow { alarm: (raw - 9) as u8, inverted: true },
                _ => OutputMode::Other(raw),
            }
        }

        pub fn encode(self) -> u16 {
            match self {
                OutputMode::Manual => 0,
                OutputMode::Follow { alarm, inverted } => 1 + alarm as u16 + if inverted { 8 } else { 0 },
                OutputMode::Other(r) => r,
            }
        }

        /// Every defined mode, for drop-downs.
        pub fn all() -> Vec<OutputMode> {
            let mut v = vec![OutputMode::Manual];
            for inverted in [false, true] {
                for alarm in 0..ALARMS as u8 {
                    v.push(OutputMode::Follow { alarm, inverted });
                }
            }
            v
        }

        pub fn label(self) -> String {
            match self {
                OutputMode::Manual => "manual (coil)".into(),
                OutputMode::Follow { alarm, inverted: false } => {
                    format!("on while {}", ALARM_NAMES[alarm as usize])
                }
                OutputMode::Follow { alarm, inverted: true } => {
                    format!("on while NOT {}", ALARM_NAMES[alarm as usize])
                }
                OutputMode::Other(r) => format!("undefined ({})", r),
            }
        }
    }

    #[derive(Debug, Clone, Copy, PartialEq, Eq)]
    pub enum Command {
        ZeroCurrent = 1,
        SetFull = 2,
        SaveSoc = 3,
        LoadDefaults = 4,
    }

    impl Command {
        pub fn code(self) -> u16 {
            self as u16
        }
        pub fn label(self) -> &'static str {
            match self {
                Command::ZeroCurrent => "Zero current now",
                Command::SetFull => "Set full (100 %)",
                Command::SaveSoc => "Save SoC now",
                Command::LoadDefaults => "Load defaults",
            }
        }
        /// Commands that overwrite calibration or state and need a confirmation.
        pub fn is_destructive(self) -> bool {
            matches!(self, Command::ZeroCurrent | Command::SetFull | Command::LoadDefaults)
        }
        pub fn warning(self) -> &'static str {
            match self {
                Command::ZeroCurrent => {
                    "Stores the present shunt reading as the current offset (holding 11). \
                     Only do this with NO current flowing through the shunt."
                }
                Command::SetFull => "Sets the state of charge to 100 % and marks the battery as synced to full.",
                Command::SaveSoc => "Saves the state of charge to flash now.",
                Command::LoadDefaults => {
                    "Resets holding 1-25 (capacity, alarms, calibration, output modes) to the factory defaults."
                }
            }
        }
    }

    /// Percent -> holding 27 (0.1 %).
    pub fn soc_reg(percent: f64) -> Option<u16> {
        let r = (percent * 10.0).round();
        (0.0..=1000.0).contains(&r).then_some(r as u16)
    }
}

// ---- ac2 --------------------------------------------------------------------

pub mod ac2 {
    use super::*;
    pub use super::bat1::SettingDef;

    pub const LEGS: usize = 2;
    pub const FLAGS: usize = 16;
    pub const INPUTS: u16 = 26;
    pub const HOLD_IMBALANCE: u16 = 2;
    pub const HOLD_WINDOW: u16 = 12;
    pub const HOLD_COMMAND: u16 = 13;
    pub const WINDOW_MAX: u16 = 600;

    /// Status bits (input 0, discrete inputs 0-15).
    pub const FLAG_NAMES: [&str; FLAGS] = [
        "L1 present",
        "L2 present",
        "L1 under-voltage",
        "L1 over-voltage",
        "L2 under-voltage",
        "L2 over-voltage",
        "legs in phase",
        "open neutral suspected",
        "AMC #1 DIAG low",
        "AMC #2 DIAG low",
        "ADC not answering",
        "frequency out of 57-63 Hz",
        "L1 over-current",
        "L2 over-current",
        "CT1 reversed",
        "CT2 reversed",
    ];

    /// How a set flag should look.
    #[derive(Debug, Clone, Copy, PartialEq, Eq)]
    pub enum FlagKind {
        /// Good news when set (leg present).
        Good,
        /// Unusual but may be intended (legs in phase).
        Warning,
        Fault,
    }

    pub fn flag_kind(n: usize) -> FlagKind {
        match n {
            0 | 1 => FlagKind::Good,
            6 => FlagKind::Warning,
            _ => FlagKind::Fault,
        }
    }

    /// Input registers 0-25.
    #[derive(Debug, Clone, PartialEq)]
    pub struct Inputs {
        pub status: u16,
        /// 0.1 V.
        pub volts_x10: [u16; LEGS],
        /// 0.01 A.
        pub amps_x100: [u16; LEGS],
        /// 0.01 A.
        pub neutral_x100: u16,
        /// W, + = taken from the line.
        pub power_w: [i16; LEGS],
        pub apparent_va: [u16; LEGS],
        /// 0.001, sign = direction of the real power.
        pub pf_x1000: [i16; LEGS],
        /// 0.01 Hz.
        pub freq_x100: u16,
        /// Phase of V2 against V1, 0.1 deg (+ = V2 leads).
        pub phase_x10: i16,
        /// Wh: E1, E2, total.
        pub energy_wh: [u32; 3],
        /// 0.01 V.
        pub supply_x100: u16,
        pub windows: u16,
        /// 0.1 V, 0 = not seen since reset.
        pub vmin_x10: [u16; LEGS],
        pub vmax_x10: [u16; LEGS],
    }

    impl Inputs {
        /// Decode input registers 0-25.
        pub fn decode(r: &[u16]) -> Option<Self> {
            if r.len() < INPUTS as usize {
                return None;
            }
            let u32_at = |i: usize| ((r[i] as u32) << 16) | r[i + 1] as u32;
            Some(Inputs {
                status: r[0],
                volts_x10: [r[1], r[2]],
                amps_x100: [r[3], r[4]],
                neutral_x100: r[5],
                power_w: [s16(r[6]), s16(r[7])],
                apparent_va: [r[8], r[9]],
                pf_x1000: [s16(r[10]), s16(r[11])],
                freq_x100: r[12],
                phase_x10: s16(r[13]),
                energy_wh: [u32_at(14), u32_at(16), u32_at(18)],
                supply_x100: r[20],
                windows: r[21],
                vmin_x10: [r[22], r[24]],
                vmax_x10: [r[23], r[25]],
            })
        }
        pub fn volts(&self, leg: usize) -> f64 {
            self.volts_x10[leg] as f64 / 10.0
        }
        pub fn amps(&self, leg: usize) -> f64 {
            self.amps_x100[leg] as f64 / 100.0
        }
        pub fn neutral_amps(&self) -> f64 {
            self.neutral_x100 as f64 / 100.0
        }
        pub fn pf(&self, leg: usize) -> f64 {
            self.pf_x1000[leg] as f64 / 1000.0
        }
        pub fn freq_hz(&self) -> f64 {
            self.freq_x100 as f64 / 100.0
        }
        pub fn phase_deg(&self) -> f64 {
            self.phase_x10 as f64 / 10.0
        }
        pub fn supply_volts(&self) -> f64 {
            self.supply_x100 as f64 / 100.0
        }
        /// kWh of E1 (0), E2 (1) or the total (2).
        pub fn kwh(&self, n: usize) -> f64 {
            self.energy_wh[n] as f64 / 1000.0
        }
        /// Min / max voltage of a leg, `None` until it has been seen.
        pub fn v_min(&self, leg: usize) -> Option<f64> {
            (self.vmin_x10[leg] != 0).then(|| self.vmin_x10[leg] as f64 / 10.0)
        }
        pub fn v_max(&self, leg: usize) -> Option<f64> {
            (self.vmax_x10[leg] != 0).then(|| self.vmax_x10[leg] as f64 / 10.0)
        }
        pub fn flag(&self, n: usize) -> bool {
            bit(self.status, n)
        }
        pub fn present(&self, leg: usize) -> bool {
            bit(self.status, leg)
        }
    }

    /// A setting (holding 0-12) with the range the firmware accepts.
    #[derive(Debug, Clone, Copy, PartialEq)]
    pub struct Setting {
        pub def: SettingDef,
        /// Raw limits (signed for signed settings).
        pub min: i32,
        pub max: i32,
    }

    impl Setting {
        /// Value in `unit` -> raw register, `None` outside the firmware's range.
        pub fn to_raw(&self, value: f64) -> Option<u16> {
            let raw = self.def.to_raw(value)?;
            let r = if self.def.signed { s16(raw) as i32 } else { raw as i32 };
            (self.min..=self.max).contains(&r).then_some(raw)
        }
        /// Whether a raw register value is within the firmware's range.
        pub fn raw_ok(&self, raw: u16) -> bool {
            let r = if self.def.signed { s16(raw) as i32 } else { raw as i32 };
            (self.min..=self.max).contains(&r)
        }
        pub fn min_value(&self) -> f64 {
            self.min as f64 * self.def.scale
        }
        pub fn max_value(&self) -> f64 {
            self.max as f64 * self.def.scale
        }
    }

    #[allow(clippy::too_many_arguments)]
    const fn set(
        addr: u16,
        name: &'static str,
        unit: &'static str,
        scale: f64,
        signed: bool,
        default: i32,
        min: i32,
        max: i32,
        calibration: bool,
    ) -> Setting {
        Setting { def: SettingDef { addr, name, unit, scale, signed, default, calibration }, min, max }
    }

    /// Holding 0-12 (saved in flash).
    pub const SETTINGS: [Setting; 13] = [
        set(0, "Under-voltage limit", "V", 0.1, false, 1040, 0, 3000, false),
        set(1, "Over-voltage limit", "V", 0.1, false, 1320, 0, 3000, false),
        set(2, "Open-neutral imbalance", "V", 0.1, false, 150, 0, 3000, false),
        set(3, "Over-current limit", "A", 0.01, false, 5000, 0, 30000, false),
        set(4, "CT1 rating", "A/V", 1.0, false, 50, 1, 200, true),
        set(5, "CT2 rating", "A/V", 1.0, false, 50, 1, 200, true),
        set(6, "Gain trim V1", "%", 0.01, true, 0, -2000, 2000, true),
        set(7, "Gain trim V2", "%", 0.01, true, 0, -2000, 2000, true),
        set(8, "Gain trim I1", "%", 0.01, true, 0, -2000, 2000, true),
        set(9, "Gain trim I2", "%", 0.01, true, 0, -2000, 2000, true),
        set(10, "Phase trim I1", "\u{b0}", 0.01, true, 0, -1000, 1000, true),
        set(11, "Phase trim I2", "\u{b0}", 0.01, true, 0, -1000, 1000, true),
        set(12, "Averaging window", "cycles", 1.0, false, 30, 1, 600, false),
    ];

    pub fn setting(addr: u16) -> Option<&'static Setting> {
        SETTINGS.iter().find(|s| s.def.addr == addr)
    }

    /// Holding 13 commands (the register reads 0).
    #[derive(Debug, Clone, Copy, PartialEq, Eq)]
    pub enum Command {
        ResetEnergy = 0xA5A5,
        ResetMinMax = 0x5A5A,
    }

    impl Command {
        pub fn code(self) -> u16 {
            self as u16
        }
        pub fn label(self) -> &'static str {
            match self {
                Command::ResetEnergy => "Reset energy counters",
                Command::ResetMinMax => "Reset min / max voltages",
            }
        }
        pub fn warning(self) -> &'static str {
            match self {
                Command::ResetEnergy => "Sets E1, E2 and the total to 0 Wh (saved to flash at once).",
                Command::ResetMinMax => "Forgets the lowest and highest voltages seen on L1 and L2.",
            }
        }
        /// Commands that lose data and need a confirmation.
        pub fn is_destructive(self) -> bool {
            matches!(self, Command::ResetEnergy)
        }
    }
}

// ---- dc3 --------------------------------------------------------------------

pub mod dc3 {
    use super::*;
    pub use super::ac2::Setting;
    pub use super::bat1::SettingDef;

    pub const CHANNELS: usize = 3;
    /// Input registers per channel (channel n starts at 16 (n - 1)).
    pub const CH_INPUTS: u16 = 16;
    pub const INPUTS: u16 = 49;
    /// Readings completed, all channels (wraps).
    pub const INPUT_READINGS: u16 = 48;
    /// Holding registers per channel (channel n starts at 10 (n - 1)).
    pub const CH_REGS: u16 = 10;
    pub const HOLD_AVG: u16 = 30;
    pub const HOLD_COMMAND: u16 = 31;
    pub const AVERAGES: [u16; 8] = [1, 4, 16, 64, 128, 256, 512, 1024];
    pub const AVG_DEFAULT: u16 = 64;
    /// Holding offsets within a channel's block.
    pub const S_UNDER_V: u16 = 7;
    pub const S_IN_USE: u16 = 9;

    /// Status bits of a channel (input 16 (n - 1), discrete inputs 8 (n - 1) + bit).
    pub const STATUS_BITS: usize = 8;
    pub const ST_OK: u16 = 0x01;
    pub const ST_OC: u16 = 0x02;
    pub const ST_UV: u16 = 0x04;
    pub const ST_OV: u16 = 0x08;
    pub const ST_FWD: u16 = 0x10;
    pub const ST_REV: u16 = 0x20;
    pub const ST_OFF: u16 = 0x40;
    pub const ST_CLIP: u16 = 0x80;
    pub const STATUS_NAMES: [&str; STATUS_BITS] = [
        "INA228 answering",
        "over-current seen (latched)",
        "under-voltage",
        "over-voltage",
        "forward (IN to OUT)",
        "reverse (OUT to IN)",
        "not in use",
        "shunt over range (clipped)",
    ];

    /// How a set status bit should look.
    #[derive(Debug, Clone, Copy, PartialEq, Eq)]
    pub enum StatusKind {
        Good,
        Info,
        Warning,
        Fault,
    }

    pub fn status_kind(n: usize) -> StatusKind {
        match n {
            0 => StatusKind::Good,
            4 | 5 => StatusKind::Info,
            6 => StatusKind::Warning,
            _ => StatusKind::Fault,
        }
    }

    /// One channel's input registers.
    #[derive(Debug, Clone, PartialEq, Default)]
    pub struct Channel {
        pub status: u16,
        /// 0.01 V.
        pub volts_x100: u16,
        /// mA, + = IN to OUT.
        pub milliamps: i32,
        /// 0.1 W.
        pub power_x10: i32,
        /// Wh: forward, reverse.
        pub energy_wh: [u32; 2],
        /// mAh: forward, reverse.
        pub charge_mah: [u32; 2],
        /// Shunt voltage after the offset, 0.01 mV.
        pub shunt_x100: i16,
        pub oc_events: u16,
    }

    impl Channel {
        /// Decode one channel's 16 input registers.
        pub fn decode(r: &[u16]) -> Option<Self> {
            if r.len() < CH_INPUTS as usize {
                return None;
            }
            let u32_at = |i: usize| ((r[i] as u32) << 16) | r[i + 1] as u32;
            Some(Channel {
                status: r[0],
                volts_x100: r[1],
                milliamps: u32_at(2) as i32,
                power_x10: u32_at(4) as i32,
                energy_wh: [u32_at(6), u32_at(8)],
                charge_mah: [u32_at(10), u32_at(12)],
                shunt_x100: s16(r[14]),
                oc_events: r[15],
            })
        }
        pub fn volts(&self) -> f64 {
            self.volts_x100 as f64 / 100.0
        }
        pub fn amps(&self) -> f64 {
            self.milliamps as f64 / 1000.0
        }
        pub fn watts(&self) -> f64 {
            self.power_x10 as f64 / 10.0
        }
        pub fn shunt_mv(&self) -> f64 {
            self.shunt_x100 as f64 / 100.0
        }
        /// Ah forward (0) or reverse (1).
        pub fn ah(&self, n: usize) -> f64 {
            self.charge_mah[n] as f64 / 1000.0
        }
        pub fn flag(&self, n: usize) -> bool {
            bit(self.status, n)
        }
        pub fn answering(&self) -> bool {
            self.status & ST_OK != 0
        }
        pub fn in_use(&self) -> bool {
            self.status & ST_OFF == 0
        }
    }

    /// Input registers 0-48.
    #[derive(Debug, Clone, PartialEq)]
    pub struct Inputs {
        pub ch: [Channel; CHANNELS],
        pub readings: u16,
    }

    impl Inputs {
        pub fn decode(r: &[u16]) -> Option<Self> {
            if r.len() < INPUTS as usize {
                return None;
            }
            let c = |k: usize| Channel::decode(&r[k * CH_INPUTS as usize..]).expect("16 registers");
            Some(Inputs { ch: [c(0), c(1), c(2)], readings: r[INPUT_READINGS as usize] })
        }
    }

    #[allow(clippy::too_many_arguments)]
    const fn set(
        addr: u16,
        name: &'static str,
        unit: &'static str,
        scale: f64,
        signed: bool,
        default: i32,
        min: i32,
        max: i32,
        calibration: bool,
    ) -> Setting {
        Setting { def: SettingDef { addr, name, unit, scale, signed, default, calibration }, min, max }
    }

    /// A channel's settings at their offsets in its block of 10 (= channel 1's addresses).
    pub const CH_SETTINGS: [Setting; CH_REGS as usize] = [
        set(0, "Shunt rating, current", "A", 1.0, false, 10, 1, 10000, true),
        set(1, "Shunt rating, voltage", "mV", 0.1, false, 500, 10, 1600, true),
        set(2, "Current calibration", "x", 0.0001, false, 10000, 5000, 20000, true),
        set(3, "Current offset", "\u{b5}V", 0.1, true, 0, -32768, 32767, true),
        set(4, "Voltage calibration", "x", 0.0001, false, 10000, 5000, 20000, true),
        set(5, "Voltage for power (0 own, 1-3 channel)", "", 1.0, false, 0, 0, 3, false),
        set(6, "Over-current limit (0 = off)", "A", 0.1, false, 0, 0, 65535, false),
        set(7, "Under-voltage alarm (0 = off)", "V", 0.01, false, 0, 0, 9000, false),
        set(8, "Over-voltage alarm (0 = off)", "V", 0.01, false, 0, 0, 9000, false),
        set(9, "In use (1 = yes)", "", 1.0, false, 1, 0, 1, false),
    ];

    /// Setting `n` (0-9) of channel `ch` (0-2), with its real address.
    pub fn setting(ch: usize, n: usize) -> Option<Setting> {
        if ch >= CHANNELS || n >= CH_REGS as usize {
            return None;
        }
        let mut s = CH_SETTINGS[n];
        s.def.addr += ch as u16 * CH_REGS;
        Some(s)
    }

    /// The setting at holding `addr` (0-29) and its channel (0-2).
    pub fn setting_at(addr: u16) -> Option<(usize, Setting)> {
        let ch = (addr / CH_REGS) as usize;
        setting(ch, (addr % CH_REGS) as usize).map(|s| (ch, s))
    }

    pub fn avg_ok(v: u16) -> bool {
        AVERAGES.contains(&v)
    }

    /// Time for one reading, ms (bus and shunt conversions alternate, 1052 us each).
    pub fn reading_ms(avg: u16) -> f64 {
        avg as f64 * 2.0 * 1.052
    }

    /// Holding 31 commands (the register reads 0). Channels are 0-2.
    #[derive(Debug, Clone, Copy, PartialEq, Eq)]
    pub enum Command {
        Zero(u8),
        ResetAll,
        Reset(u8),
        ClearOverCurrent,
        Defaults,
    }

    impl Command {
        pub fn code(self) -> u16 {
            match self {
                Command::Zero(k) => 1 + k as u16,
                Command::ResetAll => 10,
                Command::Reset(k) => 11 + k as u16,
                Command::ClearOverCurrent => 20,
                Command::Defaults => 99,
            }
        }
        pub fn from_code(c: u16) -> Option<Self> {
            match c {
                1..=3 => Some(Command::Zero((c - 1) as u8)),
                10 => Some(Command::ResetAll),
                11..=13 => Some(Command::Reset((c - 11) as u8)),
                20 => Some(Command::ClearOverCurrent),
                99 => Some(Command::Defaults),
                _ => None,
            }
        }
        pub fn label(self) -> String {
            match self {
                Command::Zero(k) => format!("Zero CH{} current", k + 1),
                Command::ResetAll => "Reset all counters".into(),
                Command::Reset(k) => format!("Reset CH{} counters", k + 1),
                Command::ClearOverCurrent => "Clear over-current flags".into(),
                Command::Defaults => "Load default settings".into(),
            }
        }
        pub fn warning(self) -> String {
            match self {
                Command::Zero(k) => format!(
                    "Takes CH{}'s present shunt reading as zero current (saved).\n\
                     Only do this with NO current flowing through the channel.",
                    k + 1
                ),
                Command::ResetAll => {
                    "Sets the energy and charge counters of all three channels to 0 (saved to flash at once).".into()
                }
                Command::Reset(k) => {
                    format!("Sets CH{}'s energy and charge counters to 0 (saved to flash at once).", k + 1)
                }
                Command::ClearOverCurrent => "Clears the latched over-current flags. The event counts stay.".into(),
                Command::Defaults => {
                    "Every setting back to its default, calibration, offsets and shunt ratings included (saved)."
                        .into()
                }
            }
        }
        /// Commands that lose data or calibration and need a confirmation.
        pub fn is_destructive(self) -> bool {
            !matches!(self, Command::ClearOverCurrent)
        }
    }
}

// ---- fresh2 -----------------------------------------------------------------

pub mod fresh2 {
    //! Two fresh-water tanks on 0.5-4.5 V pressure sensors, an SCL3300 tilt
    //! sensor that corrects them and drives a 6-LED level panel (OUT-SINK bank),
    //! a pump-running input and a spare AUX input.
    use super::*;
    pub use super::ac2::Setting;
    pub use super::bat1::SettingDef;
    pub use super::dc3::StatusKind;

    pub const TANKS: usize = 2;
    pub const OUTS: usize = 8;
    /// Fill-table points per tank.
    pub const POINTS: usize = 10;

    /// Discrete inputs.
    pub const DISC_PUMP: u16 = 0;
    pub const DISC_MOVING: u16 = 1;
    /// 2-9: OUT1-8 driven (on or blinking).
    pub const DISC_OUT: u16 = 2;
    pub const DISCRETE: u16 = 10;

    /// Input registers.
    pub const INPUT_STATUS: u16 = 0;
    /// Tank n's block starts at 1 + 8 (n - 1).
    pub const INPUT_TANK: u16 = 1;
    pub const TANK_INPUTS: u16 = 8;
    pub const INPUT_AUX_MV: u16 = 17;
    pub const INPUT_AUX_RATIO: u16 = 18;
    pub const INPUT_S5V_MV: u16 = 19;
    pub const INPUT_PITCH: u16 = 20;
    pub const INPUT_ROLL: u16 = 21;
    /// 22-24: SCL3300 angle X, Y, Z before the zero.
    pub const INPUT_ANGLE: u16 = 22;
    pub const INPUT_TEMP: u16 = 25;
    pub const INPUT_SCL_STATUS: u16 = 26;
    pub const INPUT_MOTION: u16 = 27;
    pub const INPUT_LEDS: u16 = 28;
    pub const INPUTS: u16 = 29;

    /// Offsets in a tank's input block.
    pub const TI_VOLUME: u16 = 0;
    pub const TI_PERCENT: u16 = 1;
    pub const TI_DEPTH: u16 = 2;
    pub const TI_HEAD: u16 = 3;
    pub const TI_RATIO: u16 = 4;
    pub const TI_SIGNAL: u16 = 5;
    pub const TI_STATUS: u16 = 6;
    pub const TI_READINGS: u16 = 7;

    /// Holding registers.
    pub const HOLD_AXIS_LENGTH: u16 = 0;
    pub const HOLD_AXIS_WIDTH: u16 = 1;
    /// 2-4: zero of angle X, Y, Z.
    pub const HOLD_ZERO: u16 = 2;
    pub const HOLD_TILT_LIMIT: u16 = 5;
    pub const HOLD_MOTION: u16 = 6;
    pub const HOLD_STILL: u16 = 7;
    pub const HOLD_MODE: u16 = 8;
    pub const HOLD_PUMP_HOLD: u16 = 9;
    pub const HOLD_AVERAGING: u16 = 10;
    pub const HOLD_COMMAND: u16 = 11;
    pub const HOLD_LED_MODE: u16 = 12;
    pub const HOLD_LED_MANUAL: u16 = 13;
    pub const HOLD_LEVEL_BAND: u16 = 14;
    pub const HOLD_NEAR_BAND: u16 = 15;
    pub const HOLD_BRIGHTNESS: u16 = 16;
    pub const HOLD_AUTO_OFF: u16 = 17;
    /// Tank n's block starts at 18 + 26 (n - 1).
    pub const HOLD_TANK: u16 = 18;
    pub const TANK_REGS: u16 = 26;
    pub const HOLDING: u16 = 70;

    /// Offsets in a tank's holding block.
    pub const T_IN_USE: u16 = 0;
    pub const T_FULL_SCALE: u16 = 1;
    pub const T_ZERO: u16 = 2;
    pub const T_POS_LENGTH: u16 = 3;
    pub const T_POS_WIDTH: u16 = 4;
    pub const T_POINTS: u16 = 5;
    /// 6-15: depth at the centre of point 1-10, 0.1 mm.
    pub const T_DEPTH: u16 = 6;
    /// 16-25: volume of point 1-10, 0.1 unit.
    pub const T_VOLUME: u16 = 16;

    /// Holding 11 commands (the register reads 0).
    pub const CMD_TILT_ZERO: u16 = 1;
    /// 2 / 3: zero fresh tank 1 / 2 (empty).
    pub const CMD_ZERO_TANK: u16 = 2;
    pub const CMD_DEFAULTS: u16 = 99;

    pub const AXIS_MAX: u16 = 5;
    pub const MODE_MIN: u16 = 1;
    pub const MODE_MAX: u16 = 4;
    pub const LED_OFF: u16 = 0;
    pub const LED_LEVEL: u16 = 1;
    pub const LED_MANUAL: u16 = 2;
    /// OUT7 and OUT8 (bits 6, 7) follow holding 13 in every mode.
    pub const OUT_SPARE: u8 = 0xC0;
    /// OUT2 and OUT5, the greens: both blink fast while there is no tilt reading.
    pub const OUT_GREENS: u8 = 0b01_0010;
    /// Level indicator: back in past a band edge by this much, 0.01 deg.
    pub const LED_HYST: i32 = 5;

    /// A 0.5-4.5 V sensor on 5 V spans 0.8 of its supply.
    pub const SENSOR_SPAN: f64 = 0.8;
    /// Fresh water: Pa per mm of head.
    pub const WATER_PA_PER_MM: f64 = 9.80665;

    /// Input register `offset` of tank `tank` (0-1).
    pub fn tank_input(tank: usize, offset: u16) -> u16 {
        INPUT_TANK + tank as u16 * TANK_INPUTS + offset
    }
    /// Holding register `offset` of tank `tank` (0-1).
    pub fn tank_reg(tank: usize, offset: u16) -> u16 {
        HOLD_TANK + tank as u16 * TANK_REGS + offset
    }
    /// Command that zeroes tank `tank` (0-1).
    pub fn cmd_zero(tank: usize) -> u16 {
        CMD_ZERO_TANK + tank as u16
    }
    /// Values holding 11 takes (whether a command can run now is the board's call).
    pub fn is_command(v: u16) -> bool {
        matches!(v, 0 | CMD_TILT_ZERO | CMD_DEFAULTS) || (CMD_ZERO_TANK..CMD_ZERO_TANK + TANKS as u16).contains(&v)
    }

    /// Board status bits (input 0).
    pub const ST_MCP: u16 = 0x01;
    pub const ST_SCL: u16 = 0x02;
    pub const ST_MOVING: u16 = 0x04;
    pub const ST_PUMP: u16 = 0x08;
    pub const ST_TILT: u16 = 0x10;
    pub const ST_S5V: u16 = 0x20;
    pub const ST_SAT: u16 = 0x40;
    pub const ST_DARK: u16 = 0x80;
    pub const STATUS_NAMES: [&str; 8] = [
        "MCP3424 answering",
        "SCL3300 started and answering",
        "moving",
        "pump running",
        "tilted beyond the tilt limit",
        "S5V outside 4.5-5.5 V",
        "SCL3300 saturated",
        "LEDs timed out (auto-off)",
    ];
    pub fn status_kind(n: usize) -> StatusKind {
        match n {
            0 | 1 => StatusKind::Good,
            2 | 3 | 7 => StatusKind::Info,
            4 | 6 => StatusKind::Warning,
            _ => StatusKind::Fault,
        }
    }

    /// Tank status bits (input +6).
    pub const FS_OK: u16 = 0x01;
    pub const FS_HELD: u16 = 0x02;
    pub const FS_TILT: u16 = 0x04;
    pub const FS_DRY_END: u16 = 0x08;
    pub const FS_OVER: u16 = 0x10;
    pub const FS_NO_TILT: u16 = 0x20;
    pub const FS_TABLE: u16 = 0x40;
    pub const FS_UNUSED: u16 = 0x80;
    pub const TANK_STATUS_NAMES: [&str; 8] = [
        "reading OK",
        "held (moving, or pumping)",
        "tilted beyond the limit",
        "sensor end may be dry (reads low)",
        "above the fill table's top point",
        "not tilt-corrected",
        "fill table not increasing (volume 0)",
        "not in use",
    ];
    pub fn tank_status_kind(n: usize) -> StatusKind {
        match n {
            0 => StatusKind::Good,
            1 | 7 => StatusKind::Info,
            6 => StatusKind::Fault,
            _ => StatusKind::Warning,
        }
    }

    /// SCL3300 STATUS bits (input 26), bit 0 first.
    pub const SCL_STATUS_NAMES: [&str; 10] =
        ["PIN_CONTINUITY", "MODE_CHANGE", "PD", "MEM", "PWR", "TEMP", "SAT", "CLK", "DIGI2", "DIGI1"];

    /// Axis codes of holding 0 / 1.
    pub const AXIS_NAMES: [&str; 6] = ["+X", "+Y", "+Z", "-X", "-Y", "-Z"];
    /// LED modes (holding 12).
    pub const LED_MODE_NAMES: [&str; 3] = ["off", "level indicator", "manual (holding 13)"];
    /// SCL3300 modes 1-4 (holding 8).
    pub const MODE_NAMES: [&str; 4] =
        ["mode 1", "mode 2", "mode 3 (inclination; board flat)", "mode 4 (inclination, low noise; board flat)"];
    /// What OUT1-8 do on the level panel (tilt6).
    pub const OUT_ROLES: [&str; OUTS] = [
        "width axis: + end low (red)",
        "width axis: level (green)",
        "width axis: - end low (red)",
        "length axis: + end low (red)",
        "length axis: level (green)",
        "length axis: - end low (red)",
        "spare (holding 13 bit 6)",
        "spare (holding 13 bit 7)",
    ];

    pub fn axis_name(code: u16) -> String {
        AXIS_NAMES.get(code as usize).map_or(format!("code {}", code), |s| s.to_string())
    }

    #[allow(clippy::too_many_arguments)]
    const fn set(
        addr: u16,
        name: &'static str,
        unit: &'static str,
        scale: f64,
        signed: bool,
        default: i32,
        min: i32,
        max: i32,
        calibration: bool,
    ) -> Setting {
        Setting { def: SettingDef { addr, name, unit, scale, signed, default, calibration }, min, max }
    }

    /// The numeric settings outside the tank blocks (the axes, SCL3300 mode,
    /// pump hold, LED mode and manual bits are choices, see [`setting_ok`]).
    pub const SETTINGS: [Setting; 11] = [
        set(2, "Zero of angle X", "\u{b0}", 0.01, true, 0, -9000, 9000, true),
        set(3, "Zero of angle Y", "\u{b0}", 0.01, true, 0, -9000, 9000, true),
        set(4, "Zero of angle Z", "\u{b0}", 0.01, true, 0, -9000, 9000, true),
        set(5, "Tilt limit", "\u{b0}", 0.1, false, 30, 1, 100, false),
        set(6, "Motion threshold (peak to peak in 0.5 s)", "mg", 1.0, false, 20, 1, 1000, false),
        set(7, "Still time after motion", "s", 1.0, false, 10, 0, 3600, false),
        set(10, "Fresh-tank averaging (about 1.07 s a reading)", "readings", 1.0, false, 4, 1, 16, false),
        set(14, "Level band (green within)", "\u{b0}", 0.01, false, 30, 1, 1000, false),
        set(15, "Near band (red steady beyond)", "\u{b0}", 0.01, false, 100, 2, 3000, false),
        set(16, "Brightness", "%", 1.0, false, 100, 1, 100, false),
        set(17, "Auto-off (0 = always on)", "min", 1.0, false, 0, 0, 1440, false),
    ];

    /// A tank's settings at their offsets in its block (= tank 1's offsets from 18).
    pub const TANK_SETTINGS: [Setting; 6] = [
        set(0, "In use (1 = yes)", "", 1.0, false, 1, 0, 1, false),
        set(1, "Sensor full scale", "Pa", 1.0, false, 5000, 100, 65535, true),
        set(2, "Zero (ratio with the tank empty)", "", 0.0001, false, 1000, 0, 5000, true),
        set(3, "Sensor position along (+ toward the length axis' + end)", "mm", 1.0, true, 0, -5000, 5000, false),
        set(4, "Sensor position across (+ toward the width axis' + end)", "mm", 1.0, true, 0, -5000, 5000, false),
        set(5, "Fill-table points", "", 1.0, false, 2, 2, POINTS as i32, false),
    ];

    pub fn setting(addr: u16) -> Option<&'static Setting> {
        SETTINGS.iter().find(|s| s.def.addr == addr)
    }

    /// Setting at `offset` (0-5) of tank `tank` (0-1), with its real address.
    pub fn tank_setting(tank: usize, offset: u16) -> Option<Setting> {
        if tank >= TANKS {
            return None;
        }
        let mut s = *TANK_SETTINGS.get(offset as usize)?;
        s.def.addr = tank_reg(tank, offset);
        Some(s)
    }

    /// Whether the firmware takes `v` in holding register `a` (0-69) on its
    /// own. The level band must also stay below the near band (see
    /// [`Settings::accepts`]); fill-table entries take any value (checked
    /// when used: status bit 6).
    pub fn setting_ok(a: u16, v: u16) -> bool {
        if (HOLD_TANK..HOLDING).contains(&a) {
            let off = (a - HOLD_TANK) % TANK_REGS;
            return TANK_SETTINGS.get(off as usize).is_none_or(|s| s.raw_ok(v));
        }
        match a {
            HOLD_AXIS_LENGTH | HOLD_AXIS_WIDTH => v <= AXIS_MAX,
            HOLD_MODE => (MODE_MIN..=MODE_MAX).contains(&v),
            HOLD_PUMP_HOLD => v <= 1,
            HOLD_COMMAND => is_command(v),
            HOLD_LED_MODE => v <= LED_MANUAL,
            HOLD_LED_MANUAL => v <= 0xFF,
            _ => setting(a).is_some_and(|s| s.raw_ok(v)),
        }
    }

    /// Angle of the RV along sensor axis `code` (0 +X ... 5 -Z) after the
    /// zero, 0.01 deg, from the raw angles (0.01 deg), as the firmware.
    pub fn axis_angle(angle: [f64; 3], zero: [i16; 3], code: u16) -> f64 {
        let a = (code % 3) as usize;
        let s = if code >= 3 { -1.0 } else { 1.0 };
        s * (angle[a] - zero[a] as f64)
    }

    /// Round and clamp as the firmware's `s16_of` / `u16_of`.
    pub fn s16_of(v: f64) -> u16 {
        (v.round().clamp(-32767.0, 32767.0) as i16) as u16
    }
    pub fn u16_of(v: f64) -> u16 {
        v.round().clamp(0.0, 65535.0) as u16
    }

    /// One tank's input block.
    #[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
    pub struct Tank {
        /// 0.1 of the fill table's unit.
        pub volume: u16,
        /// 0.1 % of the fill table's top point (0-1000).
        pub percent: u16,
        /// Depth at the centre of the floor, tilt-corrected, 0.1 mm.
        pub depth: i16,
        /// Head at the sensor, 0.1 mm (live: neither held nor corrected).
        pub head: i16,
        /// SIG / S5V, averaged, 0.0001.
        pub ratio: u16,
        /// Signal at the connector, mV.
        pub signal_mv: u16,
        pub status: u16,
        /// Sensor readings (wraps).
        pub readings: u16,
    }

    impl Tank {
        pub fn decode(r: &[u16]) -> Option<Self> {
            if r.len() < TANK_INPUTS as usize {
                return None;
            }
            Some(Tank {
                volume: r[0],
                percent: r[1],
                depth: s16(r[2]),
                head: s16(r[3]),
                ratio: r[4],
                signal_mv: r[5],
                status: r[6],
                readings: r[7],
            })
        }
        pub fn encode(&self) -> [u16; TANK_INPUTS as usize] {
            [
                self.volume,
                self.percent,
                self.depth as u16,
                self.head as u16,
                self.ratio,
                self.signal_mv,
                self.status,
                self.readings,
            ]
        }
        pub fn flag(&self, n: usize) -> bool {
            bit(self.status, n)
        }
        pub fn ok(&self) -> bool {
            self.status & FS_OK != 0
        }
        pub fn in_use(&self) -> bool {
            self.status & FS_UNUSED == 0
        }
        /// Volume in the fill table's unit.
        pub fn volume_units(&self) -> f64 {
            self.volume as f64 / 10.0
        }
        pub fn percent_value(&self) -> f64 {
            self.percent as f64 / 10.0
        }
        pub fn depth_mm(&self) -> f64 {
            self.depth as f64 / 10.0
        }
        pub fn head_mm(&self) -> f64 {
            self.head as f64 / 10.0
        }
        pub fn ratio_value(&self) -> f64 {
            self.ratio as f64 / 10000.0
        }
    }

    /// Input registers 0-28.
    #[derive(Debug, Clone, PartialEq, Eq)]
    pub struct Inputs {
        pub status: u16,
        pub tanks: [Tank; TANKS],
        pub aux_mv: u16,
        /// AUX / S5V, 0.0001.
        pub aux_ratio: u16,
        pub s5v_mv: u16,
        /// 0.01 deg, + = the length axis' + end up.
        pub pitch: i16,
        /// 0.01 deg, + = the width axis' + end up.
        pub roll: i16,
        /// SCL3300 angle X, Y, Z before the zero, 0.01 deg.
        pub angle: [i16; 3],
        /// 0.1 deg C.
        pub temp: i16,
        pub scl_status: u16,
        /// Largest peak-to-peak acceleration in the last 0.5 s, mg.
        pub motion_mg: u16,
        /// Bits 0-7 OUT1-8 driven, 8-15 the same blinking.
        pub leds: u16,
    }

    impl Inputs {
        pub fn decode(r: &[u16]) -> Option<Self> {
            if r.len() < INPUTS as usize {
                return None;
            }
            let t = |k: usize| Tank::decode(&r[tank_input(k, 0) as usize..]).expect("8 registers");
            Some(Inputs {
                status: r[INPUT_STATUS as usize],
                tanks: [t(0), t(1)],
                aux_mv: r[INPUT_AUX_MV as usize],
                aux_ratio: r[INPUT_AUX_RATIO as usize],
                s5v_mv: r[INPUT_S5V_MV as usize],
                pitch: s16(r[INPUT_PITCH as usize]),
                roll: s16(r[INPUT_ROLL as usize]),
                angle: std::array::from_fn(|k| s16(r[INPUT_ANGLE as usize + k])),
                temp: s16(r[INPUT_TEMP as usize]),
                scl_status: r[INPUT_SCL_STATUS as usize],
                motion_mg: r[INPUT_MOTION as usize],
                leds: r[INPUT_LEDS as usize],
            })
        }
        pub fn flag(&self, n: usize) -> bool {
            bit(self.status, n)
        }
        pub fn pitch_deg(&self) -> f64 {
            self.pitch as f64 / 100.0
        }
        pub fn roll_deg(&self) -> f64 {
            self.roll as f64 / 100.0
        }
        pub fn angle_deg(&self, k: usize) -> f64 {
            self.angle[k] as f64 / 100.0
        }
        pub fn temp_c(&self) -> f64 {
            self.temp as f64 / 10.0
        }
        pub fn aux_ratio_value(&self) -> f64 {
            self.aux_ratio as f64 / 10000.0
        }
        /// OUT n+1 driven (on or blinking).
        pub fn driven(&self, n: usize) -> bool {
            bit(self.leds, n)
        }
        /// OUT n+1 blinking.
        pub fn blinking(&self, n: usize) -> bool {
            bit(self.leds, 8 + n)
        }
    }

    /// A tank's holding block (26 registers).
    #[derive(Debug, Clone, Copy, PartialEq, Eq)]
    pub struct TankSettings {
        pub in_use: u16,
        pub full_scale_pa: u16,
        /// Ratio with the tank empty, 0.0001.
        pub zero: u16,
        /// Sensor position from the centre of the floor, mm.
        pub pos_length: i16,
        pub pos_width: i16,
        /// Fill-table points in use, 2-10.
        pub points: u16,
        /// Depth at the centre of each point, 0.1 mm.
        pub depth: [u16; POINTS],
        /// Volume of each point, 0.1 unit.
        pub volume: [u16; POINTS],
    }

    impl Default for TankSettings {
        /// The firmware's defaults: 0-5 kPa sensor, zero 0.1 (0.5 V on 5 V),
        /// table 0 mm = 0, 127 mm (5 in) = 34.0 gal.
        fn default() -> Self {
            let mut depth = [0; POINTS];
            let mut volume = [0; POINTS];
            depth[1] = 1270;
            volume[1] = 340;
            TankSettings { in_use: 1, full_scale_pa: 5000, zero: 1000, pos_length: 0, pos_width: 0, points: 2, depth, volume }
        }
    }

    impl TankSettings {
        pub fn decode(h: &[u16]) -> Option<Self> {
            if h.len() < TANK_REGS as usize {
                return None;
            }
            Some(TankSettings {
                in_use: h[T_IN_USE as usize],
                full_scale_pa: h[T_FULL_SCALE as usize],
                zero: h[T_ZERO as usize],
                pos_length: s16(h[T_POS_LENGTH as usize]),
                pos_width: s16(h[T_POS_WIDTH as usize]),
                points: h[T_POINTS as usize],
                depth: std::array::from_fn(|i| h[T_DEPTH as usize + i]),
                volume: std::array::from_fn(|i| h[T_VOLUME as usize + i]),
            })
        }
        pub fn encode(&self) -> [u16; TANK_REGS as usize] {
            let mut h = [0u16; TANK_REGS as usize];
            h[T_IN_USE as usize] = self.in_use;
            h[T_FULL_SCALE as usize] = self.full_scale_pa;
            h[T_ZERO as usize] = self.zero;
            h[T_POS_LENGTH as usize] = self.pos_length as u16;
            h[T_POS_WIDTH as usize] = self.pos_width as u16;
            h[T_POINTS as usize] = self.points;
            h[T_DEPTH as usize..T_VOLUME as usize].copy_from_slice(&self.depth);
            h[T_VOLUME as usize..].copy_from_slice(&self.volume);
            h
        }
        /// The zero as a ratio (0.1 = 0.5 V on 5 V).
        pub fn zero_ratio(&self) -> f64 {
            self.zero as f64 / 10000.0
        }
        /// Points in use, kept within 2-10 so a bad value can't run off the table.
        pub fn n(&self) -> usize {
            (self.points as usize).clamp(2, POINTS)
        }
        /// The table's top volume (0.1 unit): 100 %.
        pub fn top_volume(&self) -> u16 {
            self.volume[self.n() - 1]
        }
        /// Depths increasing, volumes not decreasing, top above the first
        /// point: the firmware's test (else volume 0 and status bit 6).
        pub fn table_ok(&self) -> bool {
            let n = self.n();
            (1..n).all(|i| self.depth[i] > self.depth[i - 1] && self.volume[i] >= self.volume[i - 1])
                && self.volume[n - 1] != self.volume[0]
        }
        /// The first point (1-based) where the table stops increasing, if any.
        pub fn table_fault(&self) -> Option<usize> {
            let n = self.n();
            if let Some(i) = (1..n).find(|&i| self.depth[i] <= self.depth[i - 1] || self.volume[i] < self.volume[i - 1]) {
                return Some(i + 1);
            }
            (self.volume[n - 1] == self.volume[0]).then_some(n)
        }
        /// Depth at the centre (mm) -> volume (0.1 unit), percent (0.1 %) and
        /// whether it is above the top point; `None` if the table isn't
        /// increasing. Straight lines between points, as the firmware.
        pub fn table_volume(&self, depth_mm: f64) -> Option<(f64, f64, bool)> {
            if !self.table_ok() {
                return None;
            }
            let n = self.n();
            let (d, v) = (&self.depth, &self.volume);
            let x = depth_mm * 10.0;
            let over = x > d[n - 1] as f64;
            let vol = if x <= d[0] as f64 {
                v[0] as f64
            } else if x >= d[n - 1] as f64 {
                v[n - 1] as f64
            } else {
                let mut i = 1;
                while x > d[i] as f64 {
                    i += 1;
                }
                v[i - 1] as f64 + (v[i] as f64 - v[i - 1] as f64) * (x - d[i - 1] as f64) / (d[i] as f64 - d[i - 1] as f64)
            };
            let pct = (vol - v[0] as f64) * 1000.0 / (v[n - 1] as f64 - v[0] as f64);
            Some((vol, pct, over))
        }
        /// Head at the sensor, mm, from the averaged ratio (a fraction, not 0.0001).
        pub fn head_mm(&self, ratio: f64) -> f64 {
            (ratio - self.zero as f64 / 10000.0) / SENSOR_SPAN * self.full_scale_pa as f64 / WATER_PA_PER_MM
        }
        /// Depth at the centre of the floor (mm) from the head at the sensor,
        /// corrected for pitch and roll, and how far the sensor sits above the
        /// centre (mm).
        pub fn tilt_correct(&self, head_mm: f64, pitch_deg: f64, roll_deg: f64) -> (f64, f64) {
            let sp = pitch_deg.to_radians().sin();
            let sr = roll_deg.to_radians().sin();
            let h = self.pos_length as f64 * sp + self.pos_width as f64 * sr;
            let nz2 = 1.0 - sp * sp - sr * sr;
            ((head_mm + h) * nz2.max(0.0).sqrt(), h)
        }
    }

    /// Holding registers 0-69 (11, the command, reads 0 and is not kept).
    #[derive(Debug, Clone, Copy, PartialEq, Eq)]
    pub struct Settings {
        /// SCL3300 axis along the RV (0 +X ... 5 -Z).
        pub axis_length: u16,
        pub axis_width: u16,
        /// Zero of angle X, Y, Z, 0.01 deg.
        pub zero: [i16; 3],
        /// 0.1 deg.
        pub tilt_limit: u16,
        pub motion_mg: u16,
        pub still_s: u16,
        /// SCL3300 mode 1-4.
        pub mode: u16,
        pub pump_hold: u16,
        pub averaging: u16,
        pub led_mode: u16,
        pub led_manual: u16,
        /// 0.01 deg.
        pub level_band: u16,
        /// 0.01 deg.
        pub near_band: u16,
        pub brightness: u16,
        pub auto_off_min: u16,
        pub tanks: [TankSettings; TANKS],
    }

    impl Default for Settings {
        /// The firmware's defaults (what command 99 loads).
        fn default() -> Self {
            Settings {
                axis_length: 0,
                axis_width: 1,
                zero: [0; 3],
                tilt_limit: 30,
                motion_mg: 20,
                still_s: 10,
                mode: 4,
                pump_hold: 0,
                averaging: 4,
                led_mode: LED_LEVEL,
                led_manual: 0,
                level_band: 30,
                near_band: 100,
                brightness: 100,
                auto_off_min: 0,
                tanks: [TankSettings::default(); TANKS],
            }
        }
    }

    impl Settings {
        /// Decode holding registers 0-69.
        pub fn decode(h: &[u16]) -> Option<Self> {
            if h.len() < HOLDING as usize {
                return None;
            }
            let t = |k: usize| TankSettings::decode(&h[tank_reg(k, 0) as usize..]).expect("26 registers");
            Some(Settings {
                axis_length: h[HOLD_AXIS_LENGTH as usize],
                axis_width: h[HOLD_AXIS_WIDTH as usize],
                zero: std::array::from_fn(|k| s16(h[HOLD_ZERO as usize + k])),
                tilt_limit: h[HOLD_TILT_LIMIT as usize],
                motion_mg: h[HOLD_MOTION as usize],
                still_s: h[HOLD_STILL as usize],
                mode: h[HOLD_MODE as usize],
                pump_hold: h[HOLD_PUMP_HOLD as usize],
                averaging: h[HOLD_AVERAGING as usize],
                led_mode: h[HOLD_LED_MODE as usize],
                led_manual: h[HOLD_LED_MANUAL as usize],
                level_band: h[HOLD_LEVEL_BAND as usize],
                near_band: h[HOLD_NEAR_BAND as usize],
                brightness: h[HOLD_BRIGHTNESS as usize],
                auto_off_min: h[HOLD_AUTO_OFF as usize],
                tanks: [t(0), t(1)],
            })
        }
        /// Holding registers 0-69 (the command register as 0).
        pub fn encode(&self) -> [u16; HOLDING as usize] {
            let mut h = [0u16; HOLDING as usize];
            h[HOLD_AXIS_LENGTH as usize] = self.axis_length;
            h[HOLD_AXIS_WIDTH as usize] = self.axis_width;
            for k in 0..3 {
                h[HOLD_ZERO as usize + k] = self.zero[k] as u16;
            }
            h[HOLD_TILT_LIMIT as usize] = self.tilt_limit;
            h[HOLD_MOTION as usize] = self.motion_mg;
            h[HOLD_STILL as usize] = self.still_s;
            h[HOLD_MODE as usize] = self.mode;
            h[HOLD_PUMP_HOLD as usize] = self.pump_hold;
            h[HOLD_AVERAGING as usize] = self.averaging;
            h[HOLD_LED_MODE as usize] = self.led_mode;
            h[HOLD_LED_MANUAL as usize] = self.led_manual;
            h[HOLD_LEVEL_BAND as usize] = self.level_band;
            h[HOLD_NEAR_BAND as usize] = self.near_band;
            h[HOLD_BRIGHTNESS as usize] = self.brightness;
            h[HOLD_AUTO_OFF as usize] = self.auto_off_min;
            for k in 0..TANKS {
                let s = tank_reg(k, 0) as usize;
                h[s..s + TANK_REGS as usize].copy_from_slice(&self.tanks[k].encode());
            }
            h
        }
        /// Whether the firmware takes `v` in holding `a` now: in range, and
        /// the level band staying below the near band.
        pub fn accepts(&self, a: u16, v: u16) -> bool {
            setting_ok(a, v)
                && (a != HOLD_LEVEL_BAND || v < self.near_band)
                && (a != HOLD_NEAR_BAND || v > self.level_band)
        }
        /// Each setting within the range the firmware accepts; the first
        /// offending holding register and its value otherwise.
        pub fn check(&self) -> Result<(), (u16, u16)> {
            for (a, &v) in self.encode().iter().enumerate() {
                if !setting_ok(a as u16, v) {
                    return Err((a as u16, v));
                }
            }
            if self.near_band <= self.level_band {
                return Err((HOLD_LEVEL_BAND, self.level_band));
            }
            Ok(())
        }
        pub fn tilt_limit_deg(&self) -> f64 {
            self.tilt_limit as f64 / 10.0
        }
        /// Pitch and roll (0.01 deg) from the raw angles (0.01 deg).
        pub fn pitch_roll(&self, angle: [f64; 3]) -> (f64, f64) {
            (axis_angle(angle, self.zero, self.axis_length), axis_angle(angle, self.zero, self.axis_width))
        }
    }

    /// Where an axis' angle is for the level panel.
    #[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
    pub enum Zone {
        /// Within the level band: the green on.
        Level,
        /// Between the bands: the low end's red blinks.
        Near,
        /// Beyond the near band: the low end's red on.
        Far,
    }

    /// The zone of axis angle `a` (0.01 deg) for an axis that was in `prev`,
    /// as the firmware: out past a band edge at once, back in only
    /// [`LED_HYST`] inside it (at most half the band).
    pub fn led_zone(prev: Zone, a: i32, level_band: u16, near_band: u16) -> Zone {
        let (m, lb, nb) = (a.abs(), level_band as i32, near_band as i32);
        let hl = (lb / 2).min(LED_HYST);
        let hn = ((nb - lb) / 2).min(LED_HYST);
        let zone = |l: i32, n: i32| if m > n { Zone::Far } else if m > l { Zone::Near } else { Zone::Level };
        let out = zone(lb, nb);
        if out >= prev {
            return out;
        }
        zone(lb - hl, nb - hn).min(prev)
    }

    /// Which outputs (bit 0 = OUT1) are on and which blink, before the
    /// auto-off, as the firmware drives the panel. `pitch` / `roll` as input
    /// 20 / 21; `tilt` = the SCL3300 has angles (else both greens blink);
    /// `zones` = [width, length], carried from call to call.
    pub fn led_pattern(s: &Settings, pitch: i16, roll: i16, tilt: bool, zones: &mut [Zone; 2]) -> (u8, u8) {
        let man = s.led_manual as u8;
        if s.led_mode == LED_MANUAL {
            return (man, 0);
        }
        let mut on = man & OUT_SPARE;
        if s.led_mode != LED_LEVEL {
            return (on, 0);
        }
        if !tilt {
            *zones = [Zone::Level; 2];
            return (on, OUT_GREENS);
        }
        let mut blink = 0u8;
        for (k, a) in [roll, pitch].into_iter().enumerate() {
            let a = a as i32;
            let z = led_zone(zones[k], a, s.level_band, s.near_band);
            zones[k] = z;
            let base = 3 * k;
            let red = 1u8 << if a > 0 { base + 2 } else { base };
            match z {
                Zone::Level => on |= 2 << base,
                Zone::Near => blink |= red,
                Zone::Far => on |= red,
            }
        }
        (on, blink)
    }

    /// Input 28 from a pattern: bits 0-7 driven (on or blinking), 8-15
    /// blinking; 0 while the LEDs have timed out.
    pub fn led_bits(on: u8, blink: u8, dark: bool) -> u16 {
        if dark { 0 } else { (on | blink) as u16 | (blink as u16) << 8 }
    }
}

// ---- level16 ----------------------------------------------------------------

pub mod level16 {
    use super::*;

    pub const PROBES: usize = 16;
    pub const TANKS: usize = 4;

    /// Input registers.
    pub const INPUT_WET: u16 = 0;
    pub const INPUT_FAULT: u16 = 1;
    pub const INPUT_CHANGING: u16 = 2;
    /// 3-6: tank 1-4 level.
    pub const INPUT_LEVEL: u16 = 3;
    /// 7-10: probes in tank 1-4.
    pub const INPUT_COUNT: u16 = 7;
    pub const INPUT_TANK_FAULT: u16 = 11;
    /// 12-27: raw swing of probe 1-16.
    pub const INPUT_SWING: u16 = 12;
    pub const INPUTS: u16 = 28;

    /// Holding registers.
    pub const HOLD_THRESHOLD: u16 = 0;
    pub const HOLD_TANK: u16 = 16;
    pub const HOLD_HYSTERESIS: u16 = 32;
    pub const HOLD_SLOSH: u16 = 33;
    pub const HOLD_DRIVE_HZ: u16 = 34;
    pub const HOLD_COMMAND: u16 = 35;
    /// Holding 0-34 are settings (saved in flash); 35 is the command.
    pub const SETTINGS: usize = 35;
    pub const HOLDING: u16 = 36;
    /// Holding 35: load the default settings.
    pub const CMD_DEFAULTS: u16 = 99;

    pub const ADC_MAX: u16 = 4095;
    pub const THRESHOLD_MIN: u16 = 1;
    pub const HYSTERESIS_MIN: u16 = 1;
    pub const HYSTERESIS_MAX: u16 = 100;
    pub const DRIVE_HZ_MIN: u16 = 100;
    pub const DRIVE_HZ_MAX: u16 = 2000;
    pub const DEFAULT_THRESHOLD: u16 = 300;
    pub const DEFAULT_HYSTERESIS: u16 = 70;
    pub const DEFAULT_SLOSH: u16 = 20;
    pub const DEFAULT_DRIVE_HZ: u16 = 1000;

    /// Default tank of a probe (0-based): probes 1-4 tank 1, 5-8 tank 2, ...
    pub fn default_tank(probe: usize) -> u16 {
        (probe / 4 + 1) as u16
    }

    /// ADC counts to volts peak to peak (4095 = 3.3 V).
    pub fn counts_to_vpp(counts: u16) -> f64 {
        counts as f64 * 3.3 / 4095.0
    }

    /// Probes (0-based) of tank `t` (1-4), bottom first.
    pub fn tank_probes(tanks: &[u16; PROBES], t: u16) -> Vec<usize> {
        (0..PROBES).filter(|&p| tanks[p] == t).collect()
    }

    /// Level of tank `t` (1-4) as the firmware works it out: its probes wet
    /// from the bottom without a gap.
    pub fn tank_level(wet: &[bool; PROBES], tanks: &[u16; PROBES], t: u16) -> u16 {
        tank_probes(tanks, t).iter().take_while(|&&p| wet[p]).count() as u16
    }

    /// Probes (bits, bit 0 = probe 1) that read wet above a dry probe of their
    /// tank. The firmware sets their fault bit once this lasts the slosh delay.
    pub fn order_suspects(wet: &[bool; PROBES], tanks: &[u16; PROBES]) -> u16 {
        let mut v = 0u16;
        for t in 1..=TANKS as u16 {
            let list = tank_probes(tanks, t);
            let gap = tank_level(wet, tanks, t) as usize;
            for (i, &p) in list.iter().enumerate() {
                if wet[p] && i > gap {
                    v |= 1 << p;
                }
            }
        }
        v
    }

    #[derive(Debug, Clone, PartialEq, Eq)]
    pub struct Inputs {
        pub wet: [bool; PROBES],
        pub fault: [bool; PROBES],
        pub changing: [bool; PROBES],
        /// Tank 1-4: probes wet from the bottom (0-16).
        pub level: [u16; TANKS],
        /// Tank 1-4: number of probes in the tank (0-16).
        pub count: [u16; TANKS],
        /// Tank 1-4 has a probe with a probe-order fault.
        pub tank_fault: [bool; TANKS],
        pub swing: [u16; PROBES],
    }

    impl Inputs {
        /// Decode input registers 0-27.
        pub fn decode(r: &[u16]) -> Option<Self> {
            if r.len() < INPUTS as usize {
                return None;
            }
            Some(Inputs {
                wet: std::array::from_fn(|i| bit(r[INPUT_WET as usize], i)),
                fault: std::array::from_fn(|i| bit(r[INPUT_FAULT as usize], i)),
                changing: std::array::from_fn(|i| bit(r[INPUT_CHANGING as usize], i)),
                level: std::array::from_fn(|k| r[INPUT_LEVEL as usize + k]),
                count: std::array::from_fn(|k| r[INPUT_COUNT as usize + k]),
                tank_fault: std::array::from_fn(|k| bit(r[INPUT_TANK_FAULT as usize], k)),
                swing: std::array::from_fn(|i| r[INPUT_SWING as usize + i]),
            })
        }
    }

    #[derive(Debug, Clone, Copy, PartialEq, Eq)]
    pub struct Settings {
        pub thresholds: [u16; PROBES],
        /// Tank of each probe: 0 none, 1-4.
        pub tanks: [u16; PROBES],
        pub hysteresis_pct: u16,
        /// 0.1 s.
        pub slosh: u16,
        pub drive_hz: u16,
    }

    impl Default for Settings {
        /// The firmware's defaults (what command 99 loads).
        fn default() -> Self {
            Settings {
                thresholds: [DEFAULT_THRESHOLD; PROBES],
                tanks: std::array::from_fn(default_tank),
                hysteresis_pct: DEFAULT_HYSTERESIS,
                slosh: DEFAULT_SLOSH,
                drive_hz: DEFAULT_DRIVE_HZ,
            }
        }
    }

    impl Settings {
        /// Decode holding registers 0-34.
        pub fn decode(h: &[u16]) -> Option<Self> {
            if h.len() < SETTINGS {
                return None;
            }
            Some(Settings {
                thresholds: std::array::from_fn(|i| h[HOLD_THRESHOLD as usize + i]),
                tanks: std::array::from_fn(|i| h[HOLD_TANK as usize + i]),
                hysteresis_pct: h[HOLD_HYSTERESIS as usize],
                slosh: h[HOLD_SLOSH as usize],
                drive_hz: h[HOLD_DRIVE_HZ as usize],
            })
        }
        /// Holding registers 0-34.
        pub fn encode(&self) -> [u16; SETTINGS] {
            let mut h = [0u16; SETTINGS];
            h[..PROBES].copy_from_slice(&self.thresholds);
            h[PROBES..2 * PROBES].copy_from_slice(&self.tanks);
            h[HOLD_HYSTERESIS as usize] = self.hysteresis_pct;
            h[HOLD_SLOSH as usize] = self.slosh;
            h[HOLD_DRIVE_HZ as usize] = self.drive_hz;
            h
        }
        pub fn slosh_s(&self) -> f64 {
            self.slosh as f64 / 10.0
        }
        /// Level a wet probe must drop below to read dry again.
        pub fn dry_threshold(&self, probe: usize) -> u16 {
            ((self.thresholds[probe] as u32 * self.hysteresis_pct as u32).div_ceil(100)) as u16
        }
        /// Number of probes in tank `t` (1-4).
        pub fn tank_count(&self, t: u16) -> u16 {
            self.tanks.iter().filter(|&&x| x == t).count() as u16
        }
        /// Each setting within the range the firmware accepts; the first
        /// offending holding register and its value otherwise.
        pub fn check(&self) -> Result<(), (u16, u16)> {
            for (a, &v) in self.encode().iter().enumerate() {
                if !setting_ok(a as u16, v) {
                    return Err((a as u16, v));
                }
            }
            Ok(())
        }
    }

    /// Whether the firmware accepts `v` in holding register `a` (0-35).
    pub fn setting_ok(a: u16, v: u16) -> bool {
        match a {
            0..=15 => (THRESHOLD_MIN..=ADC_MAX).contains(&v),
            16..=31 => v <= TANKS as u16,
            HOLD_HYSTERESIS => (HYSTERESIS_MIN..=HYSTERESIS_MAX).contains(&v),
            HOLD_SLOSH => true,
            HOLD_DRIVE_HZ => (DRIVE_HZ_MIN..=DRIVE_HZ_MAX).contains(&v),
            HOLD_COMMAND => v == 0 || v == CMD_DEFAULTS,
            _ => false,
        }
    }
}
