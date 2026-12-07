//! Scripted board checks. They never change the Modbus address or baud rate,
//! never touch bat1 calibration or state of charge (nor ac2 calibration,
//! energy or min/max, nor dc3 calibration, shunt ratings or counters, nor
//! fresh2's tilt or tank zeros), and put back every value they change.

use std::time::Duration;

use crate::boards::{self, BoardType, SharedInfo, ac2, bat1, dc3, fresh2, level16, ui2};
use crate::modbus::{Master, ModbusError, Table};

/// One step of a self test.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Check {
    pub name: String,
    pub passed: bool,
    pub detail: String,
}

impl Check {
    fn pass(name: &str, detail: impl Into<String>) -> Self {
        Check { name: name.to_string(), passed: true, detail: detail.into() }
    }
    fn fail(name: &str, detail: impl Into<String>) -> Self {
        Check { name: name.to_string(), passed: false, detail: detail.into() }
    }
}

type Step = Result<String, String>;

fn me(e: ModbusError) -> String {
    e.to_string()
}

struct Runner<'a> {
    m: &'a mut Master,
    slave: u8,
    board: BoardType,
    checks: Vec<Check>,
    progress: &'a mut dyn FnMut(&Check),
}

impl Runner<'_> {
    fn step(&mut self, name: &str, r: Step) -> bool {
        let c = match r {
            Ok(d) => Check::pass(name, d),
            Err(d) => Check::fail(name, d),
        };
        (self.progress)(&c);
        let ok = c.passed;
        self.checks.push(c);
        ok
    }
}

/// Run the self test for `board` at `slave`. `progress` sees every check as it finishes.
pub fn run(master: &mut Master, slave: u8, board: BoardType, progress: &mut dyn FnMut(&Check)) -> Vec<Check> {
    let mut r = Runner { m: master, slave, board, checks: Vec::new(), progress };

    // -- identity ------------------------------------------------------------
    let shared = r.m.read_input(slave, boards::INPUT_SHARED, boards::INPUT_SHARED_COUNT);
    let good_before = shared.as_ref().ok().map(|v| v[1]);
    let s = match shared {
        Ok(v) => {
            let info = SharedInfo::decode(&v).expect("4 registers");
            if info.board_code == board.code() {
                Ok(format!(
                    "{} firmware {}, {} good / {} bad-CRC frames",
                    board,
                    info.version,
                    info.good_frames,
                    info.bad_crc_frames
                ))
            } else {
                Err(format!("board type is {}, expected {}", boards::board_type_name(info.board_code), board))
            }
        }
        Err(e) => Err(me(e)),
    };
    if !r.step("Identity (input 100-103)", s) {
        return r.checks;
    }

    let s = match r.m.read_holding(slave, boards::HOLD_ADDRESS, 2) {
        Ok(v) if v[0] != slave as u16 => Err(format!("holding 100 = {}, but the board answered at {}", v[0], slave)),
        Ok(v) => match boards::reg_to_baud(v[1]) {
            Some(b) => Ok(format!("address {}, {} baud", v[0], b)),
            None => Err(format!("holding 101 = {} is not a valid baud / 100", v[1])),
        },
        Err(e) => Err(me(e)),
    };
    r.step("Address and baud (holding 100-101)", s);

    // -- every range reads ---------------------------------------------------
    let layout = board.layout();
    for table in Table::ALL {
        let n = layout.count(table);
        if n == 0 {
            continue;
        }
        let name = format!("Read {} 0-{}", table.name().to_lowercase(), n - 1);
        let s = if table.is_bits() {
            r.m.read_bits(slave, table, 0, n).map(|b| format!("{} items", b.len())).map_err(me)
        } else {
            r.m.read_regs(slave, table, 0, n).map(|v| format!("{} registers", v.len())).map_err(me)
        };
        r.step(&name, s);
    }

    // -- unknown address -----------------------------------------------------
    let (t, a) = if layout.coils == 0 {
        (Table::Coils, 0)
    } else {
        (Table::InputRegisters, layout.input)
    };
    let s = match r.m.execute(slave, &crate::modbus::Request::Read { table: t, start: a, count: 1 }) {
        Err(ModbusError::Exception { code: 2, .. }) => Ok("exception 02 as expected".into()),
        Err(e) => Err(format!("expected exception 02, got: {}", e)),
        Ok(_) => Err("read succeeded, expected exception 02".into()),
    };
    r.step(&format!("Unknown address ({} {}) is refused", t.name().to_lowercase(), a), s);

    // -- holding write / read back -------------------------------------------
    let reg = match board {
        BoardType::Io16 | BoardType::Tc4 => boards::io16::HOLD_DEBOUNCE,
        BoardType::Ui2 => ui2::HOLD_DEBOUNCE,
        BoardType::Bat1 => 13, // low SoC alarm (not calibration)
        BoardType::Ac2 => ac2::HOLD_IMBALANCE,
        BoardType::Dc3 => dc3::S_UNDER_V, // CH1 under-voltage alarm (not calibration)
        BoardType::Fresh2 => fresh2::HOLD_STILL,
        BoardType::Level16 => level16::HOLD_SLOSH,
    };
    let s = holding_round_trip(r.m, slave, reg);
    r.step(&format!("Write holding {} and read back (FC06, restore with FC16)", reg), s);

    // -- invalid value refused (where REGISTERS.md gives a range) -------------
    let bad = match board {
        BoardType::Io16 => Some((boards::io16::HOLD_DEBOUNCE, boards::io16::DEBOUNCE_MAX + 1)),
        BoardType::Ui2 => Some((ui2::HOLD_EDGES, 5)),
        BoardType::Ac2 => Some((ac2::HOLD_WINDOW, ac2::WINDOW_MAX + 1)),
        BoardType::Dc3 => Some((dc3::HOLD_AVG, 2048)),
        BoardType::Fresh2 => Some((fresh2::HOLD_AVERAGING, 17)),
        BoardType::Level16 => Some((level16::HOLD_TANK, level16::TANKS as u16 + 1)),
        _ => None,
    };
    if let Some((reg, value)) = bad {
        let s = invalid_value(r.m, slave, reg, value);
        r.step(&format!("Out-of-range value {} to holding {} is refused", value, reg), s);
    }

    // -- coils -------------------------------------------------------------------
    if layout.coils > 0 {
        coil_tests(&mut r, layout.coils);
    }

    // -- board specific ------------------------------------------------------
    match board {
        BoardType::Tc4 => {
            let s = r.m.read_input(slave, 0, 13).map_err(me).and_then(|v| {
                let i = boards::tc4::Inputs::decode(&v).expect("13 registers");
                let mut parts = Vec::new();
                for ch in 0..4 {
                    let faulted = i.temps[ch].is_none();
                    if faulted != (i.faults[ch] != 0) {
                        return Err(format!(
                            "TC{}: temperature {:?} but fault code {}",
                            ch + 1,
                            i.temps[ch],
                            i.faults[ch]
                        ));
                    }
                    parts.push(match i.temps[ch] {
                        Some(t) => format!("TC{} {:.1} C", ch + 1, t),
                        None => format!("TC{} {}", ch + 1, boards::tc4::fault_text(i.faults[ch])),
                    });
                }
                Ok(parts.join(", "))
            });
            r.step("Temperatures agree with fault codes", s);
        }
        BoardType::Ui2 => {
            let s = text_round_trip(r.m, slave);
            r.step("Display text write/read back (FC16)", s);
            let s = r.m.read_holding(slave, 7, 1).map_err(me).and_then(|v| {
                if (v[0] as usize) < ui2::SIZES.len() { Ok(format!("display {}", ui2::size_name(v[0]))) } else { Err(format!("read {}", v[0])) }
            });
            r.step("Display size (holding 7) valid", s);
            let s = r.m.read_holding(slave, 8, 2).map_err(me).and_then(|v| {
                if v.iter().all(|&x| x == 0) { Ok("read 0".into()) } else { Err(format!("read {:?}", v)) }
            });
            r.step("Reserved holding 8-9 read 0", s);
            let s = r.m.read_holding(slave, 2, 1).map_err(me).and_then(|v| {
                if v[0] == 0 { Ok("read 0".into()) } else { Err(format!("read {} (firmware 1.x? it had two displays)", v[0])) }
            });
            r.step("Reserved holding 2 reads 0", s);
        }
        BoardType::Bat1 => {
            let s = r.m.read_holding(slave, bat1::HOLD_COMMAND, 2).map_err(me).and_then(|v| {
                if v[0] != 0 {
                    Err(format!("command register reads {}", v[0]))
                } else if v[1] > 1000 {
                    Err(format!("state of charge {} > 1000", v[1]))
                } else {
                    Ok(format!("command 0, SoC {:.1} %", v[1] as f64 / 10.0))
                }
            });
            r.step("Command register reads 0, SoC in range", s);
            let s = r.m.read_input(slave, 0, 14).map_err(me).and_then(|v| {
                let i = bat1::Inputs::decode(&v).expect("14 registers");
                if i.soc > 1000 {
                    return Err(format!("SoC {} > 1000", i.soc));
                }
                Ok(format!("{:.2} V, {:.2} A, {:.1} %", i.volts(), i.amps(), i.soc_percent()))
            });
            r.step("Measurements decode", s);
        }
        BoardType::Ac2 => {
            let s = r.m.read_holding(slave, 0, ac2::HOLD_COMMAND + 1).map_err(me).and_then(|v| {
                if v[ac2::HOLD_COMMAND as usize] != 0 {
                    return Err(format!("command register reads {:#06x}", v[ac2::HOLD_COMMAND as usize]));
                }
                for st in ac2::SETTINGS.iter() {
                    let raw = v[st.def.addr as usize];
                    let x = if st.def.signed { boards::s16(raw) as i32 } else { raw as i32 };
                    if !(st.min..=st.max).contains(&x) {
                        return Err(format!("holding {} ({}) = {} outside {}..{}", st.def.addr, st.def.name, x, st.min, st.max));
                    }
                }
                Ok(format!("command 0, holding 0-12 within their ranges, window {} cycles", v[ac2::HOLD_WINDOW as usize]))
            });
            r.step("Command register reads 0, settings in range", s);
            let s = r.m.read_input(slave, 0, ac2::INPUTS).map_err(me).and_then(|v| {
                let i = ac2::Inputs::decode(&v).expect("26 registers");
                for leg in 0..ac2::LEGS {
                    if i.pf_x1000[leg].abs() > 1000 {
                        return Err(format!("PF{} = {}", leg + 1, i.pf_x1000[leg]));
                    }
                    let v = i.volts(leg);
                    if (i.present(leg) && v < 19.9) || (!i.present(leg) && v > 20.1) {
                        return Err(format!("L{} present flag {} but {:.1} V", leg + 1, i.present(leg), i.volts(leg)));
                    }
                }
                if i.phase_x10.abs() > 1800 {
                    return Err(format!("phase {:.1} deg", i.phase_deg()));
                }
                let sum = i.energy_wh[0] as u64 + i.energy_wh[1] as u64;
                let total = i.energy_wh[2] as u64;
                if total < sum || total > sum + 1 {
                    return Err(format!("total {} Wh but E1 + E2 = {} Wh", total, sum));
                }
                Ok(format!(
                    "L1 {:.1} V {:.2} A, L2 {:.1} V {:.2} A, {:.2} Hz",
                    i.volts(0),
                    i.amps(0),
                    i.volts(1),
                    i.amps(1),
                    i.freq_hz()
                ))
            });
            r.step("Measurements decode and agree", s);
        }
        BoardType::Dc3 => {
            let s = r.m.read_holding(slave, 0, dc3::HOLD_COMMAND + 1).map_err(me).and_then(|v| {
                if v[dc3::HOLD_COMMAND as usize] != 0 {
                    return Err(format!("command register reads {}", v[dc3::HOLD_COMMAND as usize]));
                }
                for a in 0..dc3::HOLD_AVG {
                    let (_, st) = dc3::setting_at(a).expect("setting");
                    let raw = v[a as usize];
                    let x = if st.def.signed { boards::s16(raw) as i32 } else { raw as i32 };
                    if !(st.min..=st.max).contains(&x) {
                        return Err(format!("holding {} ({}) = {} outside {}..{}", a, st.def.name, x, st.min, st.max));
                    }
                }
                let avg = v[dc3::HOLD_AVG as usize];
                if !dc3::avg_ok(avg) {
                    return Err(format!("averages (holding 30) = {}", avg));
                }
                Ok(format!("command 0, holding 0-29 within their ranges, {} averages", avg))
            });
            r.step("Command register reads 0, settings in range", s);
            let s = r.m.read_input(slave, 0, dc3::INPUTS).map_err(me).and_then(|v| {
                let i = dc3::Inputs::decode(&v).expect("49 registers");
                let mut parts = Vec::new();
                for (k, c) in i.ch.iter().enumerate() {
                    if !c.in_use() {
                        if c.status != dc3::ST_OFF || c.volts_x100 != 0 || c.milliamps != 0 {
                            return Err(format!("CH{} not in use but status {:#04x}, {} V, {} mA", k + 1, c.status, c.volts(), c.milliamps));
                        }
                        parts.push(format!("CH{} not in use", k + 1));
                        continue;
                    }
                    if c.flag(4) && c.flag(5) {
                        return Err(format!("CH{} both forward and reverse", k + 1));
                    }
                    if !c.answering() {
                        if c.volts_x100 != 0 || c.milliamps != 0 {
                            return Err(format!("CH{} not answering but reads {} V, {} mA", k + 1, c.volts(), c.milliamps));
                        }
                        parts.push(format!("CH{} not answering", k + 1));
                        continue;
                    }
                    if (c.flag(4) && c.milliamps <= 0) || (c.flag(5) && c.milliamps >= 0) {
                        return Err(format!("CH{} direction bits {:#04x} but {} mA", k + 1, c.status, c.milliamps));
                    }
                    parts.push(format!("CH{} {:.2} V {:.3} A", k + 1, c.volts(), c.amps()));
                }
                Ok(parts.join(", "))
            });
            r.step("Measurements decode and agree with the status bits", s);
        }
        BoardType::Fresh2 => fresh2_checks(&mut r),
        BoardType::Level16 => level16_checks(&mut r),
        BoardType::Io16 => {}
    }

    // -- frame counter -------------------------------------------------------
    let s = match (good_before, r.m.read_input(slave, 101, 1)) {
        (Some(before), Ok(v)) => {
            let grew = v[0].wrapping_sub(before);
            if grew > 0 { Ok(format!("+{} good frames during the test", grew)) } else { Err("did not increase".into()) }
        }
        (_, Err(e)) => Err(me(e)),
        (None, _) => Err("no first reading".into()),
    };
    r.step("Good-frame counter counts", s);

    r.checks
}

fn level16_checks(r: &mut Runner<'_>) {
    use level16::*;
    let slave = r.slave;
    let settings = r.m.read_holding(slave, 0, HOLDING).map_err(me).and_then(|v| {
        if v[HOLD_COMMAND as usize] != 0 {
            return Err(format!("command register reads {}", v[HOLD_COMMAND as usize]));
        }
        let s = Settings::decode(&v).expect("36 registers");
        if let Err((a, x)) = s.check() {
            return Err(format!("holding {} = {} is outside its range", a, x));
        }
        Ok(s)
    });
    let s = settings.as_ref().map(|s| {
        let counts: Vec<String> = (1..=TANKS as u16).map(|t| s.tank_count(t).to_string()).collect();
        format!("command 0, holding 0-34 within their ranges, probes per tank {}", counts.join(" / "))
    });
    r.step("Command register reads 0, settings in range", s.map_err(|e| e.clone()));

    let s = invalid_value(r.m, slave, HOLD_COMMAND, 1);
    r.step("Unknown command 1 to holding 35 is refused", s);

    let Ok(set) = settings else { return };
    let s = r.m.read_input(slave, 0, INPUTS).map_err(me).and_then(|v| {
        let i = Inputs::decode(&v).expect("28 registers");
        for p in 0..PROBES {
            if i.swing[p] > ADC_MAX {
                return Err(format!("probe {} swing {} > 4095", p + 1, i.swing[p]));
            }
            if set.tanks[p] == 0 && (i.swing[p] != 0 || i.wet[p] || i.fault[p] || i.changing[p]) {
                return Err(format!("probe {} is in no tank but reads swing {} / wet / fault / changing", p + 1, i.swing[p]));
            }
        }
        let suspects = order_suspects(&i.wet, &set.tanks);
        let fault = i.fault.iter().enumerate().fold(0u16, |a, (p, &f)| a | ((f as u16) << p));
        if fault & !suspects != 0 {
            return Err(format!("fault bits {:#06x} on probes that are not wet above a dry one", fault));
        }
        let mut parts = Vec::new();
        for k in 0..TANKS {
            let t = k as u16 + 1;
            let level = tank_level(&i.wet, &set.tanks, t);
            if i.level[k] != level {
                return Err(format!("tank {} level {} but {} of its probes wet from the bottom", t, i.level[k], level));
            }
            if i.count[k] != set.tank_count(t) {
                return Err(format!("tank {} count {} but holding 16-31 put {} probes in it", t, i.count[k], set.tank_count(t)));
            }
            let has_fault = tank_probes(&set.tanks, t).iter().any(|&p| i.fault[p]);
            if i.tank_fault[k] != has_fault {
                return Err(format!("tank {} fault bit {} but its probes' fault bits say {}", t, i.tank_fault[k], has_fault));
            }
            parts.push(format!("tank {} {}/{}{}", t, i.level[k], i.count[k], if has_fault { " FAULT" } else { "" }));
        }
        Ok(parts.join(", "))
    });
    r.step("Levels, counts and faults agree with the wet bits and tanks", s);
}

fn fresh2_checks(r: &mut Runner<'_>) {
    use fresh2::*;
    let slave = r.slave;
    let settings = r.m.read_holding(slave, 0, HOLDING).map_err(me).and_then(|v| {
        if v[HOLD_COMMAND as usize] != 0 {
            return Err(format!("command register reads {}", v[HOLD_COMMAND as usize]));
        }
        let s = Settings::decode(&v).expect("70 registers");
        if let Err((a, x)) = s.check() {
            return Err(format!("holding {} = {} is outside its range (or the level band is not below the near band)", a, x));
        }
        Ok(s)
    });
    let s = settings.as_ref().map(|s| {
        format!(
            "command 0, holding 0-69 within their ranges, axes {} / {}, LED mode {}, tanks in use {} / {}",
            axis_name(s.axis_length),
            axis_name(s.axis_width),
            s.led_mode,
            s.tanks[0].in_use,
            s.tanks[1].in_use
        )
    });
    r.step("Command register reads 0, settings in range", s.map_err(|e| e.clone()));

    let s = invalid_value(r.m, slave, HOLD_COMMAND, 4);
    r.step("Unknown command 4 to holding 11 is refused", s);

    let Ok(set) = settings else { return };
    // the level band must stay below the near band
    let s = invalid_value(r.m, slave, HOLD_LEVEL_BAND, set.near_band);
    r.step(&format!("Level band {} (= the near band) to holding 14 is refused", set.near_band), s);

    let disc = r.m.read_discrete(slave, 0, DISCRETE).map_err(me);
    let inputs = r.m.read_input(slave, 0, INPUTS).map_err(me).map(|v| Inputs::decode(&v).expect("29 registers"));
    let both = disc.and_then(|d| inputs.map(|i| (d, i)));
    let s = both.as_ref().map_err(|e| e.clone()).and_then(|(d, i)| fresh2_status_check(d, i));
    r.step("Status bits agree with the discrete inputs and readings", s);
    let s = both.as_ref().map_err(|e| e.clone()).and_then(|(_, i)| fresh2_tank_check(i, &set));
    r.step("Tank readings agree with their status and settings", s);
    let s = both.as_ref().map_err(|e| e.clone()).and_then(|(_, i)| fresh2_led_check(i, &set));
    r.step("LED outputs agree with the mode, bands and angles", s);
}

fn fresh2_status_check(d: &[bool], i: &fresh2::Inputs) -> Step {
    use fresh2::*;
    if d[DISC_PUMP as usize] != i.flag(3) || d[DISC_MOVING as usize] != i.flag(2) {
        return Err(format!("pump / moving: discrete {} / {}, status bits {} / {}", d[0], d[1], i.flag(3), i.flag(2)));
    }
    let outs = (0..OUTS).fold(0u16, |a, n| a | ((d[DISC_OUT as usize + n] as u16) << n));
    if outs != i.leds & 0xFF {
        return Err(format!("discrete 2-9 = {:#04x} but input 28 = {:#06x}", outs, i.leds));
    }
    if !i.flag(1) && (i.angle != [0; 3] || i.pitch != 0 || i.roll != 0 || i.temp != 0 || i.motion_mg != 0) {
        return Err("SCL3300 not answering but the angles, temperature or motion are not 0".into());
    }
    if i.flag(0) {
        // S5V bit: outside 4.5-5.5 V (allow the mV rounding at the edges)
        let v = i.s5v_mv;
        if (!(4490..=5510).contains(&v) && !i.flag(5)) || ((4510..=5490).contains(&v) && i.flag(5)) {
            return Err(format!("S5V {} mV but status bit 5 (S5V outside 4.5-5.5 V) is {}", v, i.flag(5)));
        }
    } else if i.flag(5) {
        return Err("status bit 5 (S5V) set while the MCP3424 is not answering".into());
    }
    Ok(format!(
        "status {:#04x}, S5V {} mV, AUX {} mV, pitch {:+.2}\u{b0}, roll {:+.2}\u{b0}, motion {} mg",
        i.status,
        i.s5v_mv,
        i.aux_mv,
        i.pitch_deg(),
        i.roll_deg(),
        i.motion_mg
    ))
}

fn fresh2_tank_check(i: &fresh2::Inputs, set: &fresh2::Settings) -> Step {
    use fresh2::*;
    let mut parts = Vec::new();
    for (k, (t, ts)) in i.tanks.iter().zip(set.tanks.iter()).enumerate() {
        let n = k + 1;
        if ts.in_use == 0 {
            if *t != (Tank { status: FS_UNUSED, ..Default::default() }) {
                return Err(format!("tank {} not in use but reads {:?}", n, t));
            }
            parts.push(format!("tank {} not in use", n));
            continue;
        }
        if !t.in_use() {
            return Err(format!("tank {} is in use (holding {}) but its status says not in use", n, tank_reg(k, T_IN_USE)));
        }
        if !t.ok() {
            if t.volume != 0 || t.percent != 0 || t.depth != 0 || t.head != 0 || t.ratio != 0 {
                return Err(format!("tank {} has no reading but volume / percent / depth / head / ratio are not all 0", n));
            }
            parts.push(format!("tank {} no reading ({} mV)", n, t.signal_mv));
            continue;
        }
        if t.percent > 1000 {
            return Err(format!("tank {} percent {} > 1000", n, t.percent));
        }
        if !(500..=9500).contains(&t.ratio) {
            return Err(format!("tank {} reads OK with a ratio of {:.4} (missing below 0.05, above 0.95)", n, t.ratio_value()));
        }
        if ts.table_ok() == t.flag(6) {
            return Err(format!("tank {} status bit 6 (table not increasing) is {}, but the table is {}", n, t.flag(6), if ts.table_ok() { "fine" } else { "not increasing" }));
        }
        if t.flag(6) && (t.volume != 0 || t.percent != 0) {
            return Err(format!("tank {} fill table not increasing but volume {} / percent {}", n, t.volume, t.percent));
        }
        if !t.flag(6) && !t.flag(1) {
            let lo = ts.volume[0].saturating_sub(1);
            let hi = ts.top_volume().saturating_add(1);
            if !(lo..=hi).contains(&t.volume) {
                return Err(format!("tank {} volume {} outside the fill table's {}-{}", n, t.volume, ts.volume[0], ts.top_volume()));
            }
            if t.flag(4) && t.percent != 1000 {
                return Err(format!("tank {} above the top point but {:.1} %", n, t.percent_value()));
            }
        }
        parts.push(format!("tank {} {:.1} ({:.1} %, depth {:.1} mm)", n, t.volume_units(), t.percent_value(), t.depth_mm()));
    }
    Ok(parts.join(", "))
}

fn fresh2_led_check(i: &fresh2::Inputs, set: &fresh2::Settings) -> Step {
    use fresh2::*;
    if i.flag(7) {
        return if i.leds == 0 { Ok("LEDs timed out (auto-off): all dark".into()) } else { Err(format!("LEDs timed out but input 28 = {:#06x}", i.leds)) };
    }
    let driven = i.leds as u8;
    let blink = (i.leds >> 8) as u8;
    let man = set.led_manual as u8;
    if blink & !driven != 0 {
        return Err(format!("input 28 = {:#06x}: blinking outputs that are not driven", i.leds));
    }
    if driven & OUT_SPARE != man & OUT_SPARE || blink & OUT_SPARE != 0 {
        return Err(format!("OUT7 / OUT8 driven {:#04x}, holding 13 bits 6 / 7 = {:#04x}", driven & OUT_SPARE, man & OUT_SPARE));
    }
    let main = driven & 0x3F;
    match set.led_mode {
        LED_OFF if main != 0 => Err(format!("LED mode off but OUT1-6 = {:#04x}", main)),
        LED_OFF => Ok("mode off: OUT1-6 dark".into()),
        LED_MANUAL if main != man & 0x3F || blink != 0 => {
            Err(format!("manual mode: OUT1-6 = {:#04x} (blinking {:#04x}), holding 13 = {:#04x}", main, blink, man))
        }
        LED_MANUAL => Ok(format!("manual mode: OUT1-6 follow holding 13 = {:#04x}", man)),
        _ => {
            if main == OUT_GREENS && blink == OUT_GREENS {
                if i.pitch != 0 || i.roll != 0 || i.angle != [0; 3] {
                    return Err("both greens blink (no tilt reading) but the angles are not 0".into());
                }
                return Ok("no tilt reading: both greens blink".into());
            }
            if !i.flag(1) {
                return Err(format!("SCL3300 not answering but OUT1-6 = {:#04x} (blinking {:#04x}), not both greens blinking", main, blink));
            }
            let mut parts = Vec::new();
            for (k, (axis, a)) in [("width", i.roll), ("length", i.pitch)].into_iter().enumerate() {
                let bits = (main >> (3 * k)) & 7;
                let bl = (blink >> (3 * k)) & 7;
                let shown = match (bits, bl) {
                    (0b010, 0) => Zone::Level,
                    (0b001 | 0b100, 0) => Zone::Far,
                    (0b001, 0b001) | (0b100, 0b100) => Zone::Near,
                    _ => return Err(format!("{} axis: OUT{}-{} = {:03b} (blinking {:03b}): not one LED", axis, 3 * k + 1, 3 * k + 3, bits, bl)),
                };
                if shown != Zone::Level {
                    let want = if a > 0 { 0b100 } else { 0b001 };
                    if bits != want {
                        return Err(format!("{} axis at {:+.2}\u{b0}: the red on the wrong side lit", axis, a as f64 / 100.0));
                    }
                }
                if led_zone(shown, a as i32, set.level_band, set.near_band) != shown {
                    return Err(format!(
                        "{} axis at {:+.2}\u{b0} shows {:?}, bands {:.2}\u{b0} / {:.2}\u{b0}",
                        axis,
                        a as f64 / 100.0,
                        shown,
                        set.level_band as f64 / 100.0,
                        set.near_band as f64 / 100.0
                    ));
                }
                parts.push(format!("{} {:+.2}\u{b0} {:?}", axis, a as f64 / 100.0, shown));
            }
            Ok(format!("level indicator: {}", parts.join(", ")))
        }
    }
}

fn holding_round_trip(m: &mut Master, slave: u8, reg: u16) -> Step {
    let orig = m.read_holding(slave, reg, 1).map_err(me)?[0];
    let test = if orig > 0 { orig - 1 } else { orig + 1 };
    m.write_register(slave, reg, test).map_err(|e| format!("write {}: {}", test, e))?;
    let back = m.read_holding(slave, reg, 1).map_err(me)?[0];
    let restore = m.write_registers(slave, reg, &[orig]);
    if back != test {
        return Err(format!("wrote {}, read back {}", test, back));
    }
    restore.map_err(|e| format!("restoring {}: {}", orig, e))?;
    let again = m.read_holding(slave, reg, 1).map_err(me)?[0];
    if again != orig {
        return Err(format!("restored {}, read back {}", orig, again));
    }
    Ok(format!("{} -> {} -> {}", orig, test, orig))
}

fn invalid_value(m: &mut Master, slave: u8, reg: u16, value: u16) -> Step {
    let orig = m.read_holding(slave, reg, 1).map_err(me)?[0];
    let r = m.write_register(slave, reg, value);
    match r {
        Err(ModbusError::Exception { code: 3, .. }) => Ok("exception 03 as expected".into()),
        other => {
            // put the original back if it was taken
            let _ = m.write_register(slave, reg, orig);
            match other {
                Ok(()) => Err(format!("value accepted (restored {})", orig)),
                Err(e) => Err(format!("expected exception 03, got: {}", e)),
            }
        }
    }
}

fn coil_tests(r: &mut Runner<'_>, n: u16) {
    let slave = r.slave;
    let orig = match r.m.read_coils(slave, 0, n) {
        Ok(v) => v,
        Err(e) => {
            r.step("Coils: read the present state", Err(me(e)));
            return;
        }
    };
    // bat1: only manual outputs drive the pin from the coil
    let manual: Vec<bool> = if r.board == BoardType::Bat1 {
        match r.m.read_holding(slave, bat1::HOLD_OUT_MODE, 8) {
            Ok(v) => v.iter().map(|&m| m == 0).collect(),
            Err(_) => vec![false; 8],
        }
    } else {
        vec![false; n as usize]
    };

    let off = vec![false; n as usize];
    let s = r.m.write_coils(slave, 0, &off).map_err(me).and_then(|_| {
        let v = r.m.read_coils(slave, 0, n).map_err(me)?;
        let h0 = r.m.read_holding(slave, 0, 1).map_err(me)?[0];
        if v.iter().any(|&b| b) {
            Err(format!("coils read {:?}", v))
        } else if h0 != 0 {
            Err(format!("holding 0 reads {:#06x}", h0))
        } else {
            Ok("all coils off, holding 0 = 0".into())
        }
    });
    r.step("All outputs off (FC15)", s);

    let mut failures = Vec::new();
    let mut driven = Vec::new();
    for i in 0..n {
        let res: Result<(), String> = (|| {
            r.m.write_coil(slave, i, true).map_err(me)?;
            let v = r.m.read_coils(slave, 0, n).map_err(me)?;
            let expect: Vec<bool> = (0..n).map(|k| k == i).collect();
            if v != expect {
                return Err(format!("on: coils read {}", bits_text(&v)));
            }
            let h0 = r.m.read_holding(slave, 0, 1).map_err(me)?[0];
            if h0 != 1 << i {
                return Err(format!("on: holding 0 = {:#06x}", h0));
            }
            if manual[i as usize] {
                // bat1 keeps every output off for 1.5 s after power-up: allow 2 s
                let mut o = 0;
                for _ in 0..40 {
                    std::thread::sleep(Duration::from_millis(50));
                    o = r.m.read_input(slave, 10, 1).map_err(me)?[0];
                    if o & (1 << i) != 0 {
                        break;
                    }
                }
                if o & (1 << i) == 0 {
                    return Err(format!("manual output not driven within 2 s (input 10 = {:#04x})", o));
                }
                driven.push(i + 1);
            }
            r.m.write_coil(slave, i, false).map_err(me)?;
            let v = r.m.read_coils(slave, i, 1).map_err(me)?;
            if v[0] {
                return Err("off: still reads on".into());
            }
            Ok(())
        })();
        if let Err(e) = res {
            failures.push(format!("OUT{}: {}", i + 1, e));
            // switch it off anyway, so one failure doesn't spoil the outputs after it
            let _ = r.m.write_coil(slave, i, false);
        }
    }
    let s = if failures.is_empty() {
        let mut d = format!("{} outputs switched on and off one at a time (FC05)", n);
        if !driven.is_empty() {
            d.push_str(&format!("; manual outputs {:?} driven (input 10)", driven));
        }
        Ok(d)
    } else {
        Err(failures.join("; "))
    };
    r.step("Toggle each output and read back", s);

    // pattern through holding 0 (FC06), read as coils
    let pattern: u16 = (0x5555u32 & ((1u32 << n) - 1)) as u16;
    let s = r.m.write_register(slave, 0, pattern).map_err(me).and_then(|_| {
        let v = r.m.read_coils(slave, 0, n).map_err(me)?;
        let got = v.iter().enumerate().fold(0u16, |a, (i, &b)| a | ((b as u16) << i));
        if got == pattern { Ok(format!("{:#06x}", pattern)) } else { Err(format!("wrote {:#06x}, coils read {:#06x}", pattern, got)) }
    });
    r.step("Outputs as bits (holding 0) match the coils", s);

    let s = r.m.write_coils(slave, 0, &orig).map_err(me).and_then(|_| {
        let v = r.m.read_coils(slave, 0, n).map_err(me)?;
        if v == orig { Ok(format!("restored {}", bits_text(&orig))) } else { Err(format!("read {}", bits_text(&v))) }
    });
    r.step("Restore outputs (FC15)", s);
}

fn bits_text(v: &[bool]) -> String {
    v.iter().map(|&b| if b { '1' } else { '0' }).collect()
}

fn text_round_trip(m: &mut Master, slave: u8) -> Step {
    let start = ui2::HOLD_TEXT;
    let orig = m.read_holding(slave, start, 40).map_err(me)?;
    let pattern = ui2::test_pattern();
    let lines: Vec<&str> = pattern.iter().map(|s| s.as_str()).collect();
    let regs = ui2::pack_display(&lines);
    m.write_registers(slave, start, &regs).map_err(me)?;
    let back = m.read_holding(slave, start, 40).map_err(me)?;
    let restored = m.write_registers(slave, start, &orig);
    if back != regs {
        let got = ui2::unpack_display(&back);
        return Err(format!("read back {:?}", got));
    }
    restored.map_err(|e| format!("restoring text: {}", e))?;
    Ok("4 lines written, read back and restored".into())
}
