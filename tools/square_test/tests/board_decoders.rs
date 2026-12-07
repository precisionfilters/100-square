//! Board decoders per REGISTERS.md.

use square_test::boards::*;

#[test]
fn shared_registers() {
    let info = SharedInfo::decode(&[0x0201, 17, 2, 1]).unwrap();
    assert_eq!(info.version.to_string(), "2.1");
    assert_eq!(Version(0x0100).to_string(), "1.0");
    assert_eq!(Version(0x020A).to_string(), "2.10");
    assert_eq!(info.good_frames, 17);
    assert_eq!(info.bad_crc_frames, 2);
    assert_eq!(info.board_type(), Some(BoardType::Io16));
    assert!(SharedInfo::decode(&[1, 2, 3]).is_none());
    for t in BoardType::ALL {
        assert_eq!(BoardType::from_code(t.code()), Some(t));
    }
    assert_eq!(BoardType::from_code(0), None);
    assert_eq!(BoardType::from_code(6), Some(BoardType::Ac2));
    assert_eq!(BoardType::from_code(7), Some(BoardType::Dc3));
    assert_eq!(BoardType::from_code(8), None);
    assert_eq!(board_type_name(7), "dc3");
    assert_eq!(board_type_name(6), "ac2");
    assert_eq!(board_type_name(12), "level16");
    assert_eq!(BoardType::from_code(12), Some(BoardType::Level16));
    // board type 4 is retired: not known any more
    assert_eq!(BoardType::from_code(4), None);
    assert_eq!(board_type_name(4), "unknown (4)");
    assert_eq!(board_type_name(9), "unknown (9)");
}

#[test]
fn baud_registers() {
    assert_eq!(baud_to_reg(19200), Some(192));
    assert_eq!(baud_to_reg(115200), Some(1152));
    assert_eq!(baud_to_reg(14400), None);
    for b in BAUDS {
        assert_eq!(reg_to_baud(baud_to_reg(b).unwrap()), Some(b));
    }
    assert_eq!(reg_to_baud(0), None);
    assert_eq!(reg_to_baud(100), None);
}

#[test]
fn layouts_match_contract() {
    let l = BoardType::Io16.layout();
    assert_eq!((l.coils, l.discrete, l.input, l.holding), (16, 7, 1, 3));
    let l = BoardType::Tc4.layout();
    assert_eq!((l.coils, l.discrete, l.input, l.holding), (8, 8, 13, 3));
    let l = BoardType::Ui2.layout();
    assert_eq!((l.coils, l.discrete, l.input, l.holding), (8, 10, 14, 50));
    let l = BoardType::Bat1.layout();
    assert_eq!((l.coils, l.discrete, l.input, l.holding), (8, 7, 14, 28));
    let l = BoardType::Ac2.layout();
    assert_eq!((l.coils, l.discrete, l.input, l.holding), (0, 16, 26, 14));
    let l = BoardType::Dc3.layout();
    assert_eq!((l.coils, l.discrete, l.input, l.holding), (0, 24, 49, 32));
    let l = BoardType::Level16.layout();
    assert_eq!((l.coils, l.discrete, l.input, l.holding), (0, 16, 28, 36));
}

#[test]
fn s16_and_sentinels() {
    assert_eq!(s16(0xFFFF), -1);
    assert_eq!(s16(0x8000), -32768);
    assert_eq!(scaled_s16(0x8000, 0.1), None);
    assert_eq!(scaled_s16(0xFFFF, 0.1), Some(-0.1));
    assert_eq!(opt_u16(65535), None);
    assert_eq!(opt_u16(65534), Some(65534));
}

#[test]
fn io16_decode() {
    let i = io16::inputs(0b101_0001);
    assert_eq!(i, [true, false, false, false, true, false, true]);
    let s = io16::Settings::decode(&[0x8001, 25, 30]).unwrap();
    assert_eq!(s.outputs, 0x8001);
    assert_eq!(s.watchdog_s(), Some(2.5));
    assert_eq!(s.debounce_ms, 30);
    assert_eq!(io16::Settings::decode(&[0, 0, 0]).unwrap().watchdog_s(), None);
    assert_eq!(io16::watchdog_reg(2.5), 25);
    assert_eq!(io16::watchdog_reg(-1.0), 0);
}

#[test]
fn tc4_decode() {
    let mut r = [0u16; 13];
    r[0] = 0b1000_0001;
    r[1] = 215; // 21.5 C
    r[2] = (-123i16) as u16; // -12.3 C
    r[3] = 0x8000; // fault
    r[4] = 10000; // 1000.0 C
    r[7] = 1; // TC3 open
    r[9] = 2345; // 23.45 C
    r[10] = (-50i16) as u16; // -0.5 C
    r[11] = 0x8000;
    let i = tc4::Inputs::decode(&r).unwrap();
    assert!(i.inputs[0] && i.inputs[7] && !i.inputs[1]);
    assert!((i.temps[0].unwrap() - 21.5).abs() < 1e-9);
    assert!((i.temps[1].unwrap() + 12.3).abs() < 1e-9);
    assert_eq!(i.temps[2], None);
    assert!((i.temps[3].unwrap() - 1000.0).abs() < 1e-9);
    assert_eq!(i.faults[2], 1);
    assert!((i.cold_junction[0].unwrap() - 23.45).abs() < 1e-9);
    assert!((i.cold_junction[1].unwrap() + 0.5).abs() < 1e-9);
    assert_eq!(i.cold_junction[2], None);
    assert!(tc4::Inputs::decode(&r[..12]).is_none());
}

#[test]
fn tc4_fault_text() {
    assert_eq!(tc4::fault_text(0), "OK");
    assert_eq!(tc4::fault_text(1), "open circuit");
    assert_eq!(tc4::fault_text(2), "short to GND");
    assert_eq!(tc4::fault_text(4), "short to VCC");
    assert_eq!(tc4::fault_text(8), "converter not answering");
    assert_eq!(tc4::fault_text(6), "short to GND, short to VCC");
    assert_eq!(tc4::fault_text(16), "fault code 16");
}

#[test]
fn ui2_text_packing() {
    let p = ui2::pack_line("AB");
    assert_eq!(p[0], 0x4142);
    assert_eq!(p[1], 0x2020);
    assert_eq!(p.len(), 10);
    // round trip of a full line
    let line = "Hello, world! 123456";
    assert_eq!(line.len(), 20);
    assert_eq!(ui2::unpack_line(&ui2::pack_line(line)), line);
    // too long: cut at 20
    assert_eq!(ui2::unpack_line(&ui2::pack_line("abcdefghijklmnopqrstuvwxyz")), "abcdefghijklmnopqrst");
    // short: padded with spaces
    assert_eq!(ui2::unpack_line(&ui2::pack_line("x")), format!("x{}", " ".repeat(19)));
    // control characters show as spaces, non-ASCII is replaced on packing
    assert_eq!(ui2::unpack_line(&[0x0041, 0x4200]), " AB ");
    assert_eq!(ui2::pack_line("\u{e9}")[0], (b'?' as u16) << 8 | b' ' as u16);
    // whole display
    let regs = ui2::pack_display(&["one", "two", "three", "four"]);
    assert_eq!(regs.len(), 40);
    let lines = ui2::unpack_display(&regs);
    assert_eq!(lines.len(), 4);
    assert_eq!(lines[2].trim_end(), "three");
    let pat = ui2::test_pattern();
    assert!(pat[0].len() <= 16, "title fits a 16-column display");
    let refs: Vec<&str> = pat.iter().map(|s| s.as_str()).collect();
    let back = ui2::unpack_display(&ui2::pack_display(&refs));
    for (a, b) in pat.iter().zip(back.iter()) {
        assert_eq!(a.trim_end(), b.trim_end());
    }
}

#[test]
fn ui2_registers() {
    assert_eq!(ui2::line_reg(0), 10);
    assert_eq!(ui2::line_reg(1), 20);
    assert_eq!(ui2::line_reg(3), 40);
    assert_eq!(ui2::HOLD_TEXT + ui2::TEXT_REGS, 50);
    assert_eq!(ui2::size_name(0), "20x4");
    assert_eq!(ui2::size_name(1), "16x2");
    assert_eq!(ui2::size_name(3), "16x4");
    assert_eq!(ui2::size_name(9), "size 9");
    let lines = ui2::editor_lines("first\nsecond line that is far too long\n");
    assert_eq!(lines[0], "first");
    assert_eq!(lines[1], "second line that is ");
    assert_eq!(lines[2], "");
}

#[test]
fn ui2_decode() {
    let mut r = [0u16; 14];
    r[0] = 0b10_0000_0101; // buttons 1, 3, encoder 2 switch
    r[1] = (-3i16) as u16;
    r[2] = 7;
    r[3] = 11;
    r[10] = 18;
    r[11] = 4;
    r[12] = 5;
    r[13] = 0b11;
    let i = ui2::Inputs::decode(&r).unwrap();
    assert_eq!(i.buttons, [true, false, true, false, false, false, false, false]);
    assert_eq!(i.encoder_switch, [false, true]);
    assert_eq!(i.encoder_pos, [-3, 7]);
    assert_eq!(i.button_presses[0], 11);
    assert_eq!(i.button_presses[7], 18);
    assert_eq!(i.encoder_switch_presses, [4, 5]);
    assert!(i.mcp_ok() && i.backlight_idle());
    assert!(ui2::Settings::decode(&[0x81, 80, 0, 60, 10, 4, 20]).is_none(), "needs 8 registers");
    let s = ui2::Settings::decode(&[0x81, 80, 0, 60, 10, 4, 20, 1]).unwrap();
    assert_eq!(s.backlight, 80);
    assert_eq!(s.edges_per_detent, 4);
    assert_eq!(s.size, 1);
    assert_eq!(s.encode(), [0x81, 80, 0, 60, 10, 4, 20, 1]);
}

#[test]
fn level16_decode() {
    let mut r = [0u16; 28];
    r[0] = 0b0000_0000_0011_1011; // tank 1: 1, 2, 4 wet (gap at 3); tank 2: 5, 6 wet
    r[1] = 0b0000_0000_0000_1000; // 4 fault
    r[2] = 0b1000_0000_0000_0100; // 3 and 16 changing
    r[3..7].copy_from_slice(&[2, 2, 0, 0]);
    r[7..11].copy_from_slice(&[4, 4, 4, 3]);
    r[11] = 0b0001; // tank 1 fault
    r[12] = 4095;
    r[27] = 12;
    let i = level16::Inputs::decode(&r).unwrap();
    assert!(level16::Inputs::decode(&r[..27]).is_none());
    assert_eq!(&i.wet[..6], &[true, true, false, true, true, true]);
    assert!(!i.wet[15]);
    assert!(i.fault[3] && !i.fault[0]);
    assert!(i.changing[2] && i.changing[15] && !i.changing[0]);
    assert_eq!(i.level, [2, 2, 0, 0]);
    assert_eq!(i.count, [4, 4, 4, 3]);
    assert_eq!(i.tank_fault, [true, false, false, false]);
    assert_eq!(i.swing[0], 4095);
    assert_eq!(i.swing[15], 12);
    assert!((level16::counts_to_vpp(4095) - 3.3).abs() < 1e-9);

    // defaults: thresholds 300, probes 1-4 tank 1 ... 13-16 tank 4, 70 %, 2 s, 1000 Hz
    let d = level16::Settings::default();
    let h = d.encode();
    assert_eq!(h.len(), 35);
    assert!(h[..16].iter().all(|&t| t == 300));
    assert_eq!(&h[16..32], &[1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4]);
    assert_eq!(&h[32..], &[70, 20, 1000]);
    assert_eq!(d.check(), Ok(()));
    assert_eq!(level16::Settings::decode(&h), Some(d));
    assert!(level16::Settings::decode(&h[..34]).is_none());

    let mut s = d;
    s.thresholds[15] = 500;
    s.tanks[15] = 0;
    assert_eq!(s.dry_threshold(0), 210);
    assert_eq!(s.dry_threshold(15), 350);
    // the firmware reads dry when swing * 100 < threshold * hysteresis: 301 x 70 % -> 210.7, so 210 is dry
    s.thresholds[1] = 301;
    assert_eq!(s.dry_threshold(1), 211);
    assert!((s.slosh_s() - 2.0).abs() < 1e-9);
    assert_eq!(s.tank_count(4), 3);
    assert_eq!(s.encode()[31], 0);
    s.thresholds[2] = 0;
    assert_eq!(s.check(), Err((2, 0)));
    s.thresholds[2] = 300;
    s.tanks[0] = 5;
    assert_eq!(s.check(), Err((16, 5)));

    // what the firmware works out from the wet bits and the tanks
    assert!(level16::setting_ok(35, 99) && level16::setting_ok(35, 0) && !level16::setting_ok(35, 1));
    assert!(!level16::setting_ok(32, 0) && !level16::setting_ok(34, 2001) && level16::setting_ok(33, 65535));
    let tanks = level16::Settings::default().tanks;
    let wet = i.wet;
    assert_eq!(level16::tank_level(&wet, &tanks, 1), 2);
    assert_eq!(level16::tank_level(&wet, &tanks, 2), 2);
    assert_eq!(level16::order_suspects(&wet, &tanks), 0b1000);
    // probe 3 moved to no tank: tank 1 is probes 1, 2, 4, all wet, no gap
    let mut t2 = tanks;
    t2[2] = 0;
    assert_eq!(level16::tank_probes(&t2, 1), vec![0, 1, 3]);
    assert_eq!(level16::tank_level(&wet, &t2, 1), 3);
    assert_eq!(level16::order_suspects(&wet, &t2), 0);
}

#[test]
fn bat1_decode() {
    let r = [
        12850,
        (-1234i16) as u16, // -12.34 A
        (-158i16) as u16,  // -158 W
        756,               // 75.6 %
        7560,              // 75.60 Ah
        367,               // 6 h 07 min
        65535,             // not charging
        215,               // 21.5 C
        0x8000,            // NTC2 open
        0b100_0010,        // low voltage + any
        0b0000_0011,
        0b1001,
        (-575i16) as u16, // -5.75 mV
        65535,
    ];
    let i = bat1::Inputs::decode(&r).unwrap();
    assert!((i.volts() - 12.85).abs() < 1e-9);
    assert!((i.amps() + 12.34).abs() < 1e-9);
    assert_eq!(i.power_w, -158);
    assert!((i.soc_percent() - 75.6).abs() < 1e-9);
    assert!((i.remaining_ah() - 75.6).abs() < 1e-9);
    assert_eq!(i.time_to_empty_min, Some(367));
    assert_eq!(i.time_to_full_min, None);
    assert_eq!(bat1::minutes_text(i.time_to_empty_min), "6 h 07 min");
    assert_eq!(bat1::minutes_text(Some(42)), "42 min");
    assert_eq!(bat1::minutes_text(None), "--");
    assert!((i.ntc[0].unwrap() - 21.5).abs() < 1e-9);
    assert_eq!(i.ntc[1], None);
    assert!(i.alarm(1) && i.alarm(6) && !i.alarm(0));
    assert!(i.output(0) && i.output(1) && !i.output(2));
    assert!(i.status_bit(0) && i.status_bit(3) && !i.status_bit(2));
    assert!((i.shunt_mv() + 5.75).abs() < 1e-9);
    assert_eq!(i.hours_since_full, None);
}

#[test]
fn bat1_settings_scaling() {
    assert_eq!(bat1::SETTINGS.len(), 17);
    for (k, d) in bat1::SETTINGS.iter().enumerate() {
        assert_eq!(d.addr as usize, k + 1);
        // defaults survive a round trip
        let raw = d.default as i16 as u16;
        assert_eq!(d.to_raw(d.to_value(raw)), Some(raw), "{}", d.name);
    }
    let cap = bat1::setting(1).unwrap();
    assert_eq!(cap.unit, "Ah");
    assert!((cap.default_value() - 100.0).abs() < 1e-9);
    assert_eq!(cap.to_raw(100.0), Some(1000));
    assert_eq!(cap.to_raw(-1.0), None);
    let v = bat1::setting(2).unwrap();
    assert_eq!(v.to_raw(14.2), Some(14200));
    assert!((v.to_value(14200) - 14.2).abs() < 1e-9);
    let t = bat1::setting(16).unwrap();
    assert!(t.signed);
    assert_eq!(t.to_raw(-5.0), Some((-50i16) as u16));
    assert!((t.to_value((-50i16) as u16) + 5.0).abs() < 1e-9);
    let off = bat1::setting(11).unwrap();
    assert!(off.calibration && off.signed);
    assert_eq!(off.to_raw(-0.123), Some((-123i16) as u16));
    let k = bat1::setting(10).unwrap();
    assert_eq!(k.to_raw(1.0), Some(10000));
    assert_eq!(k.decimals(), 4);
    assert!(bat1::setting(18).is_none());
    assert_eq!(bat1::soc_reg(55.5), Some(555));
    assert_eq!(bat1::soc_reg(101.0), None);
}

#[test]
fn bat1_output_modes() {
    use bat1::OutputMode;
    assert_eq!(OutputMode::decode(0), OutputMode::Manual);
    assert_eq!(OutputMode::decode(1), OutputMode::Follow { alarm: 0, inverted: false });
    assert_eq!(OutputMode::decode(7), OutputMode::Follow { alarm: 6, inverted: false });
    // 9 = 1 + 8: follow alarm 0 (low SoC), inverted. REGISTERS.md example text
    // says "low voltage" here, which contradicts its own "1-7 = alarm 0-6" rule.
    assert_eq!(OutputMode::decode(9), OutputMode::Follow { alarm: 0, inverted: true });
    assert_eq!(OutputMode::decode(10), OutputMode::Follow { alarm: 1, inverted: true });
    assert_eq!(OutputMode::decode(8), OutputMode::Other(8));
    assert_eq!(OutputMode::decode(16), OutputMode::Other(16));
    let all = OutputMode::all();
    assert_eq!(all.len(), 15);
    for m in all {
        assert_eq!(OutputMode::decode(m.encode()), m);
    }
    assert_eq!(OutputMode::Follow { alarm: 1, inverted: true }.label(), "on while NOT low voltage");
    assert!(bat1::Command::LoadDefaults.is_destructive());
    assert!(!bat1::Command::SaveSoc.is_destructive());
    assert_eq!(bat1::Command::SetFull.code(), 2);
}

#[test]
fn ac2_decode() {
    let r = [
        0b0100_0000_0100_0011, // L1, L2 present, in phase, CT1 reversed
        1205,
        1198,
        2281,               // 22.81 A
        1395,
        1088,               // neutral 10.88 A
        (-2545i16) as u16,  // P1 -2545 W
        1669,
        2749,
        1671,
        (-926i16) as u16,   // PF1 -0.926
        999,
        6001,               // 60.01 Hz
        (-1800i16) as u16,  // -180.0 deg
        1,
        2,                  // E1 = 65538 Wh
        0,
        6789,
        1,
        6791,
        1280,
        42,
        1180,
        1221,
        0,                  // V2 min not seen yet
        0,
    ];
    let i = ac2::Inputs::decode(&r).unwrap();
    assert!(ac2::Inputs::decode(&r[..25]).is_none());
    assert!(i.present(0) && i.present(1) && i.flag(6) && i.flag(14) && !i.flag(7));
    assert!((i.volts(0) - 120.5).abs() < 1e-9 && (i.volts(1) - 119.8).abs() < 1e-9);
    assert!((i.amps(0) - 22.81).abs() < 1e-9 && (i.neutral_amps() - 10.88).abs() < 1e-9);
    assert_eq!(i.power_w, [-2545, 1669]);
    assert_eq!(i.apparent_va, [2749, 1671]);
    assert!((i.pf(0) + 0.926).abs() < 1e-9);
    assert!((i.freq_hz() - 60.01).abs() < 1e-9);
    assert!((i.phase_deg() + 180.0).abs() < 1e-9);
    assert_eq!(i.energy_wh, [65538, 6789, 72327]);
    assert!((i.kwh(0) - 65.538).abs() < 1e-9);
    assert!((i.supply_volts() - 12.8).abs() < 1e-9);
    assert_eq!(i.windows, 42);
    assert_eq!(i.v_min(0), Some(118.0));
    assert_eq!(i.v_max(0), Some(122.1));
    assert_eq!(i.v_min(1), None);
    assert_eq!(ac2::flag_kind(0), ac2::FlagKind::Good);
    assert_eq!(ac2::flag_kind(6), ac2::FlagKind::Warning);
    assert_eq!(ac2::flag_kind(7), ac2::FlagKind::Fault);
    assert_eq!(ac2::FLAG_NAMES.len(), 16);
}

#[test]
fn ac2_settings_and_commands() {
    assert_eq!(ac2::SETTINGS.len(), 13);
    for (k, s) in ac2::SETTINGS.iter().enumerate() {
        assert_eq!(s.def.addr as usize, k);
        let raw = s.def.default as i16 as u16;
        assert_eq!(s.to_raw(s.def.to_value(raw)), Some(raw), "{}", s.def.name);
        assert!(s.min <= s.def.default && s.def.default <= s.max, "{}", s.def.name);
    }
    let uv = ac2::setting(0).unwrap();
    assert_eq!(uv.to_raw(104.0), Some(1040));
    assert_eq!(uv.to_raw(300.1), None);
    let ct = ac2::setting(4).unwrap();
    assert!(ct.def.calibration);
    assert_eq!(ct.to_raw(0.0), None);
    assert_eq!(ct.to_raw(200.0), Some(200));
    assert_eq!(ct.to_raw(201.0), None);
    let g = ac2::setting(6).unwrap();
    assert!(g.def.signed && g.def.calibration);
    assert_eq!(g.to_raw(-1.5), Some((-150i16) as u16));
    assert_eq!(g.to_raw(-20.0), Some((-2000i16) as u16));
    assert_eq!(g.to_raw(-20.01), None);
    let p = ac2::setting(11).unwrap();
    assert_eq!(p.to_raw(10.0), Some(1000));
    assert_eq!(p.to_raw(10.01), None);
    assert!((p.min_value() + 10.0).abs() < 1e-9);
    let w = ac2::setting(12).unwrap();
    assert_eq!(w.to_raw(600.0), Some(600));
    assert_eq!(w.to_raw(601.0), None);
    assert!(ac2::setting(13).is_none());
    assert_eq!(ac2::Command::ResetEnergy.code(), 0xA5A5);
    assert_eq!(ac2::Command::ResetMinMax.code(), 0x5A5A);
    assert!(ac2::Command::ResetEnergy.is_destructive());
    assert!(!ac2::Command::ResetMinMax.is_destructive());
}

#[test]
fn dc3_decode() {
    let mut r = vec![0u16; 49];
    // CH1: 12.34 V, 5.000 A, 61.7 W, 1234 Wh forward, 7 Wh reverse, 100 Ah / 2 Ah, 25.00 mV, 3 events
    r[..16].copy_from_slice(&[0x11, 1234, 0, 5000, 0, 617, 0, 1234, 0, 7, 0x0001, 0x86A0, 0, 2000, 2500, 3]);
    // CH2: -400 A (external shunt), -20480.0 W
    let ma = (-400_000i32) as u32;
    let dw = (-204_800i32) as u32;
    r[16..22].copy_from_slice(&[0x21, 5120, (ma >> 16) as u16, ma as u16, (dw >> 16) as u16, dw as u16]);
    r[30] = (-1500i16) as u16;
    // CH3 not in use
    r[32] = dc3::ST_OFF;
    r[48] = 777;
    let i = dc3::Inputs::decode(&r).unwrap();
    assert!(dc3::Inputs::decode(&r[..48]).is_none());
    let c = &i.ch[0];
    assert_eq!(c.volts(), 12.34);
    assert_eq!(c.amps(), 5.0);
    assert!((c.watts() - 61.7).abs() < 1e-9);
    assert_eq!(c.energy_wh, [1234, 7]);
    assert_eq!(c.charge_mah, [100_000, 2000]);
    assert_eq!(c.ah(0), 100.0);
    assert_eq!(c.shunt_mv(), 25.0);
    assert_eq!(c.oc_events, 3);
    assert!(c.answering() && c.in_use() && c.flag(4) && !c.flag(5));
    let c = &i.ch[1];
    assert_eq!(c.milliamps, -400_000);
    assert_eq!(c.amps(), -400.0);
    assert_eq!(c.power_x10, -204_800);
    assert_eq!(c.shunt_mv(), -15.0);
    assert!(c.flag(5));
    assert!(!i.ch[2].in_use() && !i.ch[2].answering());
    assert_eq!(i.readings, 777);
    assert_eq!(dc3::STATUS_NAMES.len(), 8);
    assert_eq!(dc3::status_kind(0), dc3::StatusKind::Good);
    assert_eq!(dc3::status_kind(4), dc3::StatusKind::Info);
    assert_eq!(dc3::status_kind(6), dc3::StatusKind::Warning);
    assert_eq!(dc3::status_kind(1), dc3::StatusKind::Fault);
}

#[test]
fn dc3_settings_and_commands() {
    assert_eq!(dc3::CH_SETTINGS.len(), 10);
    for (k, s) in dc3::CH_SETTINGS.iter().enumerate() {
        assert_eq!(s.def.addr, k as u16);
        assert!((s.min..=s.max).contains(&s.def.default), "{} default", s.def.name);
    }
    let s = dc3::setting(2, 1).unwrap();
    assert_eq!(s.def.addr, 21);
    assert_eq!(s.to_raw(50.0), Some(500));
    assert_eq!(s.to_raw(160.1), None);
    assert_eq!(s.to_raw(0.9), None);
    let (ch, s) = dc3::setting_at(13).unwrap();
    assert_eq!((ch, s.def.addr, s.def.name), (1, 13, "Current offset"));
    assert_eq!(s.to_raw(-8.1), Some((-81i16) as u16));
    assert!(s.def.calibration);
    assert!(dc3::setting_at(30).is_none());
    assert!(dc3::setting(3, 0).is_none());
    let oc = dc3::setting(0, 6).unwrap();
    assert_eq!(oc.to_raw(12.5), Some(125));
    assert!(!oc.def.calibration);
    assert!(dc3::avg_ok(64) && dc3::avg_ok(1024) && !dc3::avg_ok(5) && !dc3::avg_ok(0));
    assert!((dc3::reading_ms(64) - 134.656).abs() < 1e-6);
    use dc3::Command::*;
    for c in [Zero(0), Zero(2), ResetAll, Reset(0), Reset(2), ClearOverCurrent, Defaults] {
        assert_eq!(dc3::Command::from_code(c.code()), Some(c));
    }
    assert_eq!(Zero(1).code(), 2);
    assert_eq!(Reset(2).code(), 13);
    assert_eq!(ClearOverCurrent.code(), 20);
    assert_eq!(Defaults.code(), 99);
    assert_eq!(dc3::Command::from_code(4), None);
    assert!(Zero(0).is_destructive() && ResetAll.is_destructive() && !ClearOverCurrent.is_destructive());
    assert_eq!(Zero(1).label(), "Zero CH2 current");
}
