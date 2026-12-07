//! The master against simulated boards over an in-memory transport.

use std::sync::{Arc, Mutex};
use std::time::Duration;

use square_test::boards::{self, BoardType, SharedInfo, ui2};
use square_test::modbus::{Master, ModbusError, Request, Table, append_crc};
use square_test::selftest;
use square_test::sim::{SimBus, SimSlave};
use square_test::transport::MemoryTransport;

/// A master talking to one simulated board; the slave stays reachable for checks.
fn rig(board: BoardType, address: u8) -> (Master, Arc<Mutex<SimSlave>>) {
    let slave = Arc::new(Mutex::new(SimSlave::new(board, address)));
    let s2 = slave.clone();
    let t = MemoryTransport::new(Box::new(move |f| s2.lock().unwrap().handle(f)));
    let m = Master::new(Box::new(t)).with_timeout(Duration::from_millis(20)).with_retries(0);
    (m, slave)
}

#[test]
fn reads_shared_registers() {
    let (mut m, _) = rig(BoardType::Tc4, 1);
    let r = m.read_input(1, 100, 4).unwrap();
    let info = SharedInfo::decode(&r).unwrap();
    assert_eq!(info.version.to_string(), "2.2");
    assert_eq!(info.board_type(), Some(BoardType::Tc4));
    assert_eq!(info.good_frames, 1);
    assert_eq!(m.read_holding(1, 100, 2).unwrap(), vec![1, 192]);
    assert_eq!(m.stats().ok, 2);
}

#[test]
fn all_function_codes() {
    let (mut m, s) = rig(BoardType::Io16, 1);
    // FC05 + FC01
    m.write_coil(1, 3, true).unwrap();
    let c = m.read_coils(1, 0, 16).unwrap();
    assert!(c[3] && !c[2]);
    // holding 0 mirrors the coils
    assert_eq!(m.read_holding(1, 0, 1).unwrap(), vec![1 << 3]);
    // FC15
    let pattern: Vec<bool> = (0..16).map(|i| i % 3 == 0).collect();
    m.write_coils(1, 0, &pattern).unwrap();
    assert_eq!(m.read_coils(1, 0, 16).unwrap(), pattern);
    // FC06 + FC03
    m.write_register(1, 2, 55).unwrap();
    assert_eq!(m.read_holding(1, 2, 1).unwrap(), vec![55]);
    // FC16
    m.write_registers(1, 1, &[30, 40]).unwrap();
    assert_eq!(m.read_holding(1, 0, 3).unwrap()[1..], [30, 40]);
    // FC02 + FC04
    {
        let mut sl = s.lock().unwrap();
        sl.bank.discrete[0] = true;
        sl.bank.discrete[6] = true;
        sl.bank.input[0] = 0b100_0001;
    }
    let d = m.read_discrete(1, 0, 7).unwrap();
    assert_eq!(d, vec![true, false, false, false, false, false, true]);
    assert!(boards::io16::inputs(m.read_input(1, 0, 1).unwrap()[0])[6]);
}

#[test]
fn exceptions_come_back_typed() {
    let (mut m, _) = rig(BoardType::Io16, 1);
    // unknown address
    let e = m.read_holding(1, 3, 1).unwrap_err();
    assert_eq!(e, ModbusError::Exception { function: 3, code: 2 });
    // a range that runs from board registers into the gap before 100
    assert_eq!(m.read_input(1, 0, 2).unwrap_err().exception_code(), Some(2));
    // bad value
    assert_eq!(m.write_register(1, 2, 10001).unwrap_err().exception_code(), Some(3));
    // address 0 broadcast cannot read
    assert!(matches!(m.read_input(0, 100, 4), Err(ModbusError::InvalidRequest(_))));
    assert_eq!(m.stats().exceptions, 3);
}

#[test]
fn timeout_when_nobody_answers() {
    let (mut m, _) = rig(BoardType::Io16, 1);
    let e = m.read_input(2, 100, 4).unwrap_err();
    assert_eq!(e, ModbusError::Timeout { received: 0 });
    assert_eq!(m.stats().timeouts, 1);
}

#[test]
fn broadcast_write_reaches_slave_without_reply() {
    let (mut m, s) = rig(BoardType::Io16, 1);
    m.write_register(0, 2, 77).unwrap();
    assert_eq!(s.lock().unwrap().bank.holding[2], 77);
}

#[test]
fn retries_after_crc_error() {
    let slave = Arc::new(Mutex::new(SimSlave::new(BoardType::Io16, 1)));
    let s2 = slave.clone();
    let mut first = true;
    let t = MemoryTransport::new(Box::new(move |f| {
        let mut r = s2.lock().unwrap().handle(f)?;
        if first {
            first = false;
            r[3] ^= 0x40; // corrupt the first reply
        }
        Some(r)
    }));
    let mut m = Master::new(Box::new(t)).with_timeout(Duration::from_millis(20)).with_retries(2);
    assert_eq!(m.read_input(1, 103, 1).unwrap(), vec![1]);
    let st = m.stats();
    assert_eq!(st.crc_errors, 1);
    assert_eq!(st.retries, 1);
    assert_eq!(st.ok, 1);
    assert_eq!(st.sent, 2);
}

#[test]
fn rejects_reply_from_other_address() {
    let t = MemoryTransport::new(Box::new(|f: &[u8]| {
        let mut r = vec![f[0] + 1, 4, 2, 0, 5];
        append_crc(&mut r);
        Some(r)
    }));
    let mut m = Master::new(Box::new(t)).with_timeout(Duration::from_millis(20)).with_retries(1);
    let e = m.read_input(1, 0, 1).unwrap_err();
    assert_eq!(e, ModbusError::WrongAddress { expected: 1, got: 2 });
    assert_eq!(m.stats().bad_frames, 2);
    assert_eq!(m.stats().retries, 1);
}

#[test]
fn incomplete_reply_times_out() {
    let t = MemoryTransport::new(Box::new(|_f: &[u8]| Some(vec![1, 4, 2, 0])));
    let mut m = Master::new(Box::new(t)).with_timeout(Duration::from_millis(10)).with_retries(0);
    assert_eq!(m.read_input(1, 0, 1).unwrap_err(), ModbusError::Timeout { received: 4 });
}

#[test]
fn traffic_is_captured() {
    let (mut m, _) = rig(BoardType::Io16, 1);
    m.set_capture(true);
    m.read_input(1, 100, 4).unwrap();
    let t = m.take_traffic();
    assert_eq!(t.len(), 2);
    assert_eq!(t[0].bytes, Request::Read { table: Table::InputRegisters, start: 100, count: 4 }.frame(1));
    assert_eq!(t[1].bytes.len(), 13);
    assert!(m.take_traffic().is_empty());
}

#[test]
fn address_change_reply_comes_from_old_address() {
    let (mut m, s) = rig(BoardType::Level16, 1);
    m.write_register(1, boards::HOLD_ADDRESS, 9).unwrap();
    assert_eq!(s.lock().unwrap().address, 9);
    assert!(m.read_input(1, 100, 4).is_err());
    assert_eq!(m.read_input(9, 103, 1).unwrap(), vec![12]);
    // invalid baud refused
    assert_eq!(m.write_register(9, boards::HOLD_BAUD, 144).unwrap_err().exception_code(), Some(3));
}

#[test]
fn level16_tanks_over_the_wire() {
    use boards::level16::{self, Inputs, Settings};
    let (mut m, s) = rig(BoardType::Level16, 12);
    let read = |m: &mut Master| Inputs::decode(&m.read_input(12, 0, level16::INPUTS).unwrap()).unwrap();
    // simulated fill: tank 1 3 of 4, tank 2 full, tank 3 1 probe, tank 4 empty
    let i = read(&mut m);
    assert_eq!(i.level, [3, 4, 1, 0]);
    assert_eq!(i.count, [4, 4, 4, 4]);
    assert_eq!(i.tank_fault, [false; 4]);
    assert_eq!(m.read_input(12, 0, 3).unwrap(), vec![0b1_1111_0111, 0, 0]);
    assert_eq!(m.read_discrete(12, 0, 16).unwrap(), i.wet.to_vec());
    let h = m.read_holding(12, 0, level16::HOLDING).unwrap();
    assert_eq!(Settings::decode(&h), Some(Settings::default()));
    assert_eq!(h[35], 0);
    // nothing past input 27 / holding 35
    assert_eq!(m.read_input(12, 0, 29).unwrap_err().exception_code(), Some(2));
    assert_eq!(m.read_holding(12, 0, 37).unwrap_err().exception_code(), Some(2));

    // hysteresis: threshold 4000 puts probe 2's 2800 right on the dry-again
    // level (70 %), so it stays wet
    m.write_register(12, level16::HOLD_THRESHOLD + 1, 4000).unwrap();
    assert_eq!(read(&mut m).level[0], 3);
    // probe 2 reads dry (2800 < 70 % of 4095): tank 1 level 1, probe 3 faults
    m.write_register(12, level16::HOLD_THRESHOLD + 1, 4095).unwrap();
    let i = read(&mut m);
    assert_eq!(i.level[0], 1);
    assert!(i.fault[2] && !i.fault[0] && !i.fault[1]);
    assert_eq!(i.tank_fault, [true, false, false, false]);
    // probe 2 out of the tanks: not sampled, tank 1 = probes 1, 3, 4 with 2 wet
    m.write_register(12, level16::HOLD_TANK + 1, 0).unwrap();
    let i = read(&mut m);
    assert_eq!((i.level[0], i.count[0], i.swing[1], i.wet[1]), (2, 3, 0, false));
    assert_eq!(i.tank_fault, [false; 4]);
    // probes 9-16 all in tank 4 (FC16): probe 9 at the bottom, wet
    m.write_registers(12, level16::HOLD_TANK + 8, &[4; 8]).unwrap();
    let i = read(&mut m);
    assert_eq!((i.level, i.count), ([2, 4, 0, 1], [3, 4, 0, 8]));

    // out-of-range settings and unknown commands: exception 03
    for (a, v) in [(0, 0), (0, 4096), (16, 5), (32, 0), (32, 101), (34, 99), (34, 2001), (35, 1), (35, 98)] {
        assert_eq!(m.write_register(12, a, v).unwrap_err().exception_code(), Some(3), "holding {} = {}", a, v);
    }
    // a block with a bad value changes nothing (all or nothing, as the firmware)
    let before = m.read_holding(12, 32, 3).unwrap();
    let e = m.write_registers(12, 32, &[50, 7, 0]).unwrap_err();
    assert_eq!(e.exception_code(), Some(3));
    assert_eq!(m.read_holding(12, 32, 3).unwrap(), before);
    m.write_register(12, level16::HOLD_SLOSH, 65535).unwrap();
    m.write_register(12, level16::HOLD_COMMAND, 0).unwrap();
    // command 99: defaults back, the register reads 0
    m.write_register(12, level16::HOLD_COMMAND, level16::CMD_DEFAULTS).unwrap();
    let h = m.read_holding(12, 0, level16::HOLDING).unwrap();
    assert_eq!(Settings::decode(&h), Some(Settings::default()));
    assert_eq!(h[35], 0);
    assert_eq!(read(&mut m).level, [3, 4, 1, 0]);
    assert_eq!(s.lock().unwrap().bank.holding[35], 0);
}

#[test]
fn fresh2_over_the_wire() {
    use boards::fresh2::{self, Inputs, Settings};
    let (mut m, s) = rig(BoardType::Fresh2, 11);
    let read = |m: &mut Master| Inputs::decode(&m.read_input(11, 0, fresh2::INPUTS).unwrap()).unwrap();
    assert_eq!(m.read_input(11, 103, 1).unwrap(), vec![11]);
    let h = m.read_holding(11, 0, fresh2::HOLDING).unwrap();
    assert_eq!(Settings::decode(&h), Some(Settings::default()));
    // nothing past input 28 / holding 69 / discrete 9, no coils
    assert_eq!(m.read_input(11, 0, 30).unwrap_err().exception_code(), Some(2));
    assert_eq!(m.read_holding(11, 0, 71).unwrap_err().exception_code(), Some(2));
    assert_eq!(m.read_discrete(11, 0, 11).unwrap_err().exception_code(), Some(2));
    assert_eq!(m.read_coils(11, 0, 1).unwrap_err().exception_code(), Some(2));

    // simulated: about 90 mm over sensor 1 and 30 mm over sensor 2, pitch +1.52, roll -0.38
    let i = read(&mut m);
    assert_eq!(i.status, fresh2::ST_MCP | fresh2::ST_SCL);
    let (t1, t2) = (i.tanks[0], i.tanks[1]);
    assert_eq!((t1.status, t2.status), (fresh2::FS_OK, fresh2::FS_OK));
    assert_eq!((t1.head, t1.depth, t1.volume, t1.percent, t1.ratio), (900, 900, 241, 708, 2412));
    assert_eq!((t2.head, t2.depth, t2.volume, t2.percent, t2.ratio), (300, 300, 80, 236, 1471));
    assert_eq!((t1.signal_mv, t2.signal_mv), (1211, 738));
    assert_eq!((i.pitch, i.roll, i.angle), (152, -38, [152, -38, 8985]));
    assert_eq!((i.aux_mv, i.aux_ratio, i.s5v_mv), (1234, 2458, 5020));
    // panel: OUT1 blinks (the + end of the width axis low, between the bands), OUT6 on (rear low, far)
    assert_eq!(i.leds, 0x0121);
    let d = m.read_discrete(11, 0, fresh2::DISCRETE).unwrap();
    assert_eq!(d, vec![false, false, true, false, false, false, false, true, false, false]);

    // learn the tilt zero: pitch and roll 0, both greens
    m.write_register(11, fresh2::HOLD_COMMAND, fresh2::CMD_TILT_ZERO).unwrap();
    assert_eq!(m.read_holding(11, fresh2::HOLD_ZERO, 3).unwrap(), vec![152, (-38i16) as u16, 8985]);
    assert_eq!(m.read_holding(11, fresh2::HOLD_COMMAND, 1).unwrap(), vec![0]);
    let i = read(&mut m);
    assert_eq!((i.pitch, i.roll, i.leds), (0, 0, 0x0012));
    // level: the head at the sensor is the depth
    assert_eq!((i.tanks[0].depth, i.tanks[0].head), (900, 900));
    // a tilt limit of 0.1 deg with the zero back at 0: tilted (status bit 4, tank bit 2)
    m.write_registers(11, fresh2::HOLD_ZERO, &[0, 0, 0]).unwrap();
    m.write_register(11, fresh2::HOLD_TILT_LIMIT, 1).unwrap();
    let i = read(&mut m);
    assert!(i.flag(4) && i.tanks[0].flag(2) && i.tanks[1].flag(2));
    m.write_register(11, fresh2::HOLD_TILT_LIMIT, 30).unwrap();
    assert!(!read(&mut m).flag(4));

    // LED modes: manual bits 0x85 -> OUT1, OUT3, OUT8; off keeps only OUT7 / OUT8
    m.write_registers(11, fresh2::HOLD_LED_MODE, &[fresh2::LED_MANUAL, 0x85]).unwrap();
    assert_eq!(read(&mut m).leds, 0x0085);
    m.write_registers(11, fresh2::HOLD_LED_MODE, &[fresh2::LED_OFF, 0xC5]).unwrap();
    assert_eq!(read(&mut m).leds, 0x00C0);
    assert_eq!(m.read_discrete(11, 2, 8).unwrap(), vec![false, false, false, false, false, false, true, true]);
    m.write_registers(11, fresh2::HOLD_LED_MODE, &[fresh2::LED_LEVEL, 0]).unwrap();

    // bands: the level band must stay below the near band
    assert_eq!(m.write_register(11, fresh2::HOLD_LEVEL_BAND, 100).unwrap_err().exception_code(), Some(3));
    assert_eq!(m.write_register(11, fresh2::HOLD_NEAR_BAND, 30).unwrap_err().exception_code(), Some(3));
    // widening both past the old near band in one block (level first) is refused and changes nothing ...
    let e = m.write_registers(11, fresh2::HOLD_LEVEL_BAND, &[200, 300]).unwrap_err();
    assert_eq!(e.exception_code(), Some(3));
    assert_eq!(m.read_holding(11, fresh2::HOLD_LEVEL_BAND, 2).unwrap(), vec![30, 100]);
    // ... near band first works
    m.write_register(11, fresh2::HOLD_NEAR_BAND, 300).unwrap();
    m.write_register(11, fresh2::HOLD_LEVEL_BAND, 200).unwrap();
    assert_eq!(m.read_holding(11, fresh2::HOLD_LEVEL_BAND, 2).unwrap(), vec![200, 300]);

    // out-of-range settings and unknown commands: exception 03
    let neg = |v: i16| v as u16;
    for (a, v) in [
        (0, 6), (2, neg(-9001)), (5, 0), (5, 101), (6, 1001), (7, 3601), (8, 0), (8, 5), (9, 2), (10, 0), (10, 17),
        (11, 4), (11, 98), (12, 3), (13, 256), (16, 0), (16, 101), (17, 1441),
        (18, 2), (19, 99), (20, 5001), (21, neg(-5001)), (22, 5001), (23, 1), (23, 11), (49, 11),
    ] {
        assert_eq!(m.write_register(11, a, v).unwrap_err().exception_code(), Some(3), "holding {} = {}", a, v);
    }

    // a three-point fill table on tank 1: 0 mm 0, 50 mm 10.0, 127 mm 34.0
    let t1 = fresh2::tank_reg(0, 0);
    m.write_register(11, t1 + fresh2::T_POINTS, 3).unwrap();
    m.write_registers(11, t1 + fresh2::T_DEPTH, &[0, 500, 1270]).unwrap();
    m.write_registers(11, t1 + fresh2::T_VOLUME, &[0, 100, 340]).unwrap();
    let t = read(&mut m).tanks[0];
    // 89.96 mm (tilted again: the zero is back at 0): 10.0 + 24.0 x 39.96 / 77 = 22.45
    assert_eq!((t.volume, t.percent, t.status), (225, 660, fresh2::FS_OK));
    // not increasing: volume 0, status bit 6
    m.write_register(11, t1 + fresh2::T_DEPTH + 2, 400).unwrap();
    let t = read(&mut m).tanks[0];
    assert_eq!((t.volume, t.percent, t.status), (0, 0, fresh2::FS_OK | fresh2::FS_TABLE));
    m.write_register(11, t1 + fresh2::T_DEPTH + 2, 800).unwrap();
    // above the top point (80 mm = 34.0)
    let t = read(&mut m).tanks[0];
    assert_eq!((t.volume, t.percent, t.status), (340, 1000, fresh2::FS_OK | fresh2::FS_OVER));

    // zero tank 1 (empty): the head reads 0
    m.write_register(11, fresh2::HOLD_COMMAND, fresh2::cmd_zero(0)).unwrap();
    assert_eq!(m.read_holding(11, t1 + fresh2::T_ZERO, 1).unwrap(), vec![2412]);
    let t = read(&mut m).tanks[0];
    assert_eq!((t.head, t.depth, t.volume, t.percent), (0, 0, 0, 0));

    // tank 2 out of use: reads 0, status bit 7, and can't be zeroed
    let t2 = fresh2::tank_reg(1, 0);
    m.write_register(11, t2 + fresh2::T_IN_USE, 0).unwrap();
    let t = read(&mut m).tanks[1];
    assert_eq!(t, fresh2::Tank { status: fresh2::FS_UNUSED, ..Default::default() });
    assert_eq!(m.write_register(11, fresh2::HOLD_COMMAND, fresh2::cmd_zero(1)).unwrap_err().exception_code(), Some(3));
    assert_eq!(m.read_holding(11, t2 + fresh2::T_ZERO, 1).unwrap(), vec![1000]);

    // command 99: defaults back, the register reads 0
    m.write_register(11, fresh2::HOLD_COMMAND, fresh2::CMD_DEFAULTS).unwrap();
    let h = m.read_holding(11, 0, fresh2::HOLDING).unwrap();
    assert_eq!(Settings::decode(&h), Some(Settings::default()));
    assert_eq!(h[11], 0);
    assert_eq!(read(&mut m).leds, 0x0121);
    assert_eq!(s.lock().unwrap().bank.holding[11], 0);
}

#[test]
fn self_test_catches_wrong_fresh2_leds() {
    // a fresh2 whose panel shows OUT1 steady and nothing on the length axis
    let slave = Arc::new(Mutex::new(SimSlave::new(BoardType::Fresh2, 1)));
    let s2 = slave.clone();
    let t = MemoryTransport::new(Box::new(move |f: &[u8]| {
        let mut s = s2.lock().unwrap();
        let r = s.handle(f);
        s.bank.input[boards::fresh2::INPUT_LEDS as usize] = 0x0001;
        s.bank.discrete[2..10].copy_from_slice(&[true, false, false, false, false, false, false, false]);
        r
    }));
    let mut m = Master::new(Box::new(t)).with_timeout(Duration::from_millis(5)).with_retries(0);
    let checks = selftest::run(&mut m, 1, BoardType::Fresh2, &mut |_| {});
    let leds = checks.iter().find(|c| c.name.starts_with("LED outputs")).unwrap();
    assert!(!leds.passed, "{}", leds.detail);
    assert!(leds.detail.contains("width axis at -0.38"), "{}", leds.detail);
    let others: Vec<_> = checks.iter().filter(|c| !c.passed && !c.name.starts_with("LED outputs")).collect();
    assert!(others.is_empty(), "{:?}", others);
}

#[test]
fn ui2_text_over_the_wire() {
    let (mut m, _) = rig(BoardType::Ui2, 1);
    // power-up text first
    let d = ui2::unpack_display(&m.read_holding(1, ui2::HOLD_TEXT, 40).unwrap());
    assert_eq!(d[2].trim_end(), "no master yet");
    let regs = ui2::pack_display(&["Line one", "Line two", "", "last"]);
    m.write_registers(1, ui2::HOLD_TEXT, &regs).unwrap();
    let back = m.read_holding(1, ui2::HOLD_TEXT, 40).unwrap();
    let lines = ui2::unpack_display(&back);
    assert_eq!(lines[0].trim_end(), "Line one");
    assert_eq!(lines[3].trim_end(), "last");
    // the display plus settings in one read (50 registers), nothing past it
    assert_eq!(m.read_holding(1, 0, 50).unwrap().len(), 50);
    assert_eq!(m.read_holding(1, 0, 51).unwrap_err().exception_code(), Some(2));
    // edges per detent is 1-4, size 0-3, holding 2 reserved
    assert_eq!(m.write_register(1, ui2::HOLD_EDGES, 5).unwrap_err().exception_code(), Some(3));
    assert_eq!(m.write_register(1, ui2::HOLD_SIZE, 4).unwrap_err().exception_code(), Some(3));
    m.write_register(1, ui2::HOLD_SIZE, 1).unwrap();
    m.write_register(1, 2, 55).unwrap();
    let s = ui2::Settings::decode(&m.read_holding(1, 0, 8).unwrap()).unwrap();
    assert_eq!((s.size, s.backlight), (1, 80));
    assert_eq!(m.read_holding(1, 2, 1).unwrap(), vec![0]);
}

#[test]
fn scan_finds_boards_on_a_bus() {
    let bus = Arc::new(Mutex::new(SimBus {
        slaves: vec![SimSlave::new(BoardType::Io16, 1), SimSlave::new(BoardType::Bat1, 3)],
    }));
    let b2 = bus.clone();
    let t = MemoryTransport::new(Box::new(move |f| b2.lock().unwrap().handle(f)));
    let mut m = Master::new(Box::new(t)).with_timeout(Duration::from_millis(5)).with_retries(0);
    let mut found = Vec::new();
    for a in 1..=5u8 {
        if let Ok(r) = m.read_input(a, 100, 4) {
            found.push((a, SharedInfo::decode(&r).unwrap().board_type().unwrap()));
        }
    }
    assert_eq!(found, vec![(1, BoardType::Io16), (3, BoardType::Bat1)]);
}

#[test]
fn self_test_passes_on_every_simulated_board() {
    for board in BoardType::ALL {
        let (mut m, s) = rig(board, 5);
        let before = s.lock().unwrap().bank.clone();
        let mut seen = 0;
        let checks = selftest::run(&mut m, 5, board, &mut |_| seen += 1);
        assert_eq!(seen, checks.len());
        for c in &checks {
            assert!(c.passed, "{}: {} - {}", board, c.name, c.detail);
        }
        assert!(checks.len() >= 8, "{}: only {} checks", board, checks.len());
        // everything put back, address and baud untouched
        let after = s.lock().unwrap();
        assert_eq!(after.bank.holding, before.holding, "{}", board);
        assert_eq!(after.bank.coils, before.coils, "{}", board);
        assert_eq!(after.address, 5);
        assert_eq!(after.baud, 19200);
    }
}

#[test]
fn self_test_reports_wrong_board_type() {
    let (mut m, _) = rig(BoardType::Tc4, 1);
    let checks = selftest::run(&mut m, 1, BoardType::Io16, &mut |_| {});
    assert_eq!(checks.len(), 1);
    assert!(!checks[0].passed);
    assert!(checks[0].detail.contains("tc4"));
}

#[test]
fn self_test_catches_a_broken_board() {
    // a board that ignores coil writes
    let slave = Arc::new(Mutex::new(SimSlave::new(BoardType::Io16, 1)));
    let s2 = slave.clone();
    let t = MemoryTransport::new(Box::new(move |f: &[u8]| {
        let mut s = s2.lock().unwrap();
        let saved = s.bank.coils.clone();
        let r = s.handle(f);
        if f[1] == 5 {
            s.bank.coils = saved;
        }
        r
    }));
    let mut m = Master::new(Box::new(t)).with_timeout(Duration::from_millis(5)).with_retries(0);
    let checks = selftest::run(&mut m, 1, BoardType::Io16, &mut |_| {});
    let toggle = checks.iter().find(|c| c.name.starts_with("Toggle each output")).unwrap();
    assert!(!toggle.passed);
}
