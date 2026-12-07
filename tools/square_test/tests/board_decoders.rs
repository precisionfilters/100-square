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
    assert_eq!(board_type_name(11), "fresh2");
    assert_eq!(BoardType::from_code(11), Some(BoardType::Fresh2));
    // tank5 (10) is retired
    assert_eq!(BoardType::from_code(10), None);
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
    let l = BoardType::Fresh2.layout();
    assert_eq!((l.coils, l.discrete, l.input, l.holding), (0, 10, 29, 70));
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
fn fresh2_inputs_decode() {
    use fresh2::*;
    let mut r = [0u16; 29];
    r[0] = ST_MCP | ST_SCL | ST_PUMP;
    // tank 1: 24.1, 70.8 %, depth 90.0 mm, head 89.9 mm, ratio 0.2412, 1211 mV, OK + held, 77 readings
    r[1..9].copy_from_slice(&[241, 708, 900, 899, 2412, 1211, FS_OK | FS_HELD, 77]);
    // tank 2: no reading (sensor missing): only the signal and status
    r[9..17].copy_from_slice(&[0, 0, (-5i16) as u16, 0, 0, 12, 0, 65535]);
    r[17..20].copy_from_slice(&[1234, 2458, 5020]);
    r[20] = 152;
    r[21] = (-38i16) as u16;
    r[22..25].copy_from_slice(&[152, (-38i16) as u16, 8985]);
    r[25] = (-15i16) as u16;
    r[26] = 0x0040;
    r[27] = 3;
    r[28] = 0x0121;
    let i = Inputs::decode(&r).unwrap();
    assert!(Inputs::decode(&r[..28]).is_none());
    assert!(i.flag(0) && i.flag(1) && i.flag(3) && !i.flag(2));
    let t = i.tanks[0];
    assert!(t.ok() && t.in_use() && t.flag(1));
    assert!((t.volume_units() - 24.1).abs() < 1e-9);
    assert!((t.percent_value() - 70.8).abs() < 1e-9);
    assert!((t.depth_mm() - 90.0).abs() < 1e-9 && (t.head_mm() - 89.9).abs() < 1e-9);
    assert!((t.ratio_value() - 0.2412).abs() < 1e-9);
    assert_eq!((t.signal_mv, t.readings), (1211, 77));
    assert_eq!(Tank::decode(&t.encode()), Some(t));
    let t2 = i.tanks[1];
    assert!(!t2.ok() && t2.in_use());
    assert_eq!((t2.depth, t2.signal_mv, t2.readings), (-5, 12, 65535));
    assert_eq!((i.aux_mv, i.s5v_mv), (1234, 5020));
    assert!((i.aux_ratio_value() - 0.2458).abs() < 1e-9);
    assert!((i.pitch_deg() - 1.52).abs() < 1e-9 && (i.roll_deg() + 0.38).abs() < 1e-9);
    assert_eq!(i.angle, [152, -38, 8985]);
    assert!((i.angle_deg(2) - 89.85).abs() < 1e-9);
    assert!((i.temp_c() + 1.5).abs() < 1e-9);
    assert_eq!((i.scl_status, i.motion_mg), (0x40, 3));
    // OUT1 blinking, OUT6 on
    assert!(i.driven(0) && i.blinking(0) && i.driven(5) && !i.blinking(5) && !i.driven(1));
    assert_eq!((tank_input(1, TI_STATUS), tank_reg(1, T_ZERO), cmd_zero(1)), (15, 46, 3));
}

#[test]
fn fresh2_settings() {
    use fresh2::*;
    let d = Settings::default();
    let h = d.encode();
    assert_eq!(h.len(), 70);
    // tilt: +X / +Y, no zero, 3.0 deg, 20 mg, 10 s, mode 4, no pump hold, 4 readings; command 0
    assert_eq!(&h[..12], &[0, 1, 0, 0, 0, 30, 20, 10, 4, 0, 4, 0]);
    // LEDs: level indicator, no manual bits, 0.30 / 1.00 deg, 100 %, never off
    assert_eq!(&h[12..18], &[1, 0, 30, 100, 100, 0]);
    for k in 0..2 {
        let b = &h[18 + 26 * k..44 + 26 * k];
        assert_eq!(&b[..8], &[1, 5000, 1000, 0, 0, 2, 0, 1270]);
        assert_eq!(&b[16..18], &[0, 340]);
        assert!(b[8..16].iter().chain(&b[18..]).all(|&x| x == 0));
    }
    assert_eq!(d.check(), Ok(()));
    assert_eq!(Settings::decode(&h), Some(d));
    assert!(Settings::decode(&h[..69]).is_none());
    // the command register is not a setting
    let mut h2 = h;
    h2[11] = 99;
    assert_eq!(Settings::decode(&h2), Some(d));

    // ranges as main.c's hold_ok
    let neg = |v: i16| v as u16;
    for (a, v, ok) in [
        (0, 5, true), (0, 6, false), (1, 3, true),
        (2, neg(-9000), true), (2, neg(-9001), false), (4, 9000, true), (4, 9001, false),
        (5, 0, false), (5, 1, true), (5, 100, true), (5, 101, false),
        (6, 0, false), (6, 1000, true), (6, 1001, false), (7, 3600, true), (7, 3601, false),
        (8, 0, false), (8, 1, true), (8, 4, true), (8, 5, false), (9, 1, true), (9, 2, false),
        (10, 0, false), (10, 16, true), (10, 17, false),
        (11, 0, true), (11, 1, true), (11, 2, true), (11, 3, true), (11, 99, true), (11, 4, false), (11, 98, false),
        (12, 2, true), (12, 3, false), (13, 255, true), (13, 256, false),
        (14, 0, false), (14, 1000, true), (14, 1001, false), (15, 1, false), (15, 3000, true), (15, 3001, false),
        (16, 0, false), (16, 100, true), (16, 101, false), (17, 1440, true), (17, 1441, false),
        // tank 1 block: in use, full scale, zero, positions, points, table entries (any value)
        (18, 1, true), (18, 2, false), (19, 99, false), (19, 100, true), (19, 65535, true),
        (20, 5000, true), (20, 5001, false), (21, neg(-5000), true), (21, neg(-5001), false), (22, 5001, false),
        (23, 1, false), (23, 2, true), (23, 10, true), (23, 11, false), (24, 65535, true), (43, 65535, true),
        // tank 2 block
        (44, 2, false), (49, 11, false), (69, 0, true),
        (70, 0, false), (100, 1, false),
    ] {
        assert_eq!(setting_ok(a, v), ok, "holding {} = {}", a, v);
    }
    // the bands against each other
    assert!(!d.accepts(HOLD_LEVEL_BAND, 100) && d.accepts(HOLD_LEVEL_BAND, 99));
    assert!(!d.accepts(HOLD_NEAR_BAND, 30) && d.accepts(HOLD_NEAR_BAND, 31));
    assert!(d.accepts(HOLD_NEAR_BAND, 3000) && !d.accepts(HOLD_LEVEL_BAND, 0));
    let mut s = d;
    s.near_band = 30;
    assert_eq!(s.check(), Err((14, 30)));
    s.near_band = 100;
    s.tanks[1].points = 11;
    assert_eq!(s.check(), Err((49, 11)));
    s.tanks[1].points = 2;
    s.zero[0] = -9001;
    assert_eq!(s.check(), Err((2, (-9001i16) as u16)));

    // settings tables agree with the defaults
    for st in SETTINGS.iter() {
        assert_eq!(h[st.def.addr as usize], st.def.default as i16 as u16, "{}", st.def.name);
        assert!(st.raw_ok(h[st.def.addr as usize]));
    }
    for off in 0..6 {
        let st = tank_setting(1, off).unwrap();
        assert_eq!(st.def.addr, 44 + off);
        assert_eq!(h[st.def.addr as usize], st.def.default as u16);
    }
    assert!(tank_setting(2, 0).is_none() && tank_setting(0, 6).is_none());
    assert_eq!(axis_name(3), "-X");
    assert_eq!(axis_name(9), "code 9");
}

#[test]
fn fresh2_tank_maths() {
    use fresh2::*;
    let t = TankSettings::default();
    assert!(t.table_ok() && t.table_fault().is_none());
    assert!((t.zero_ratio() - 0.1).abs() < 1e-12);
    // head = (ratio - zero) / 0.8 x full scale / 9.80665: 0.1 above zero on 5 kPa = 625 Pa = 63.7 mm
    assert!((t.head_mm(0.2) - 625.0 / 9.80665).abs() < 1e-9);
    assert!(t.head_mm(0.1).abs() < 1e-12);
    // fill table: 0 mm = 0, 127 mm = 34.0
    let (v, p, over) = t.table_volume(63.5).unwrap();
    assert!((v - 170.0).abs() < 1e-9 && (p - 500.0).abs() < 1e-9 && !over);
    assert_eq!(t.table_volume(-3.0), Some((0.0, 0.0, false)));
    assert_eq!(t.table_volume(200.0), Some((340.0, 1000.0, true)));
    assert_eq!(t.table_volume(127.0), Some((340.0, 1000.0, false)));
    // three points: 0 mm 5.0, 50 mm 15.0, 127 mm 34.0 (percent from the first point's volume)
    let mut t3 = t;
    t3.points = 3;
    t3.depth[..3].copy_from_slice(&[0, 500, 1270]);
    t3.volume[..3].copy_from_slice(&[50, 150, 340]);
    let (v, p, _) = t3.table_volume(25.0).unwrap();
    assert!((v - 100.0).abs() < 1e-9 && (p - 50.0 / 290.0 * 1000.0).abs() < 1e-9);
    let (v, _, _) = t3.table_volume(88.5).unwrap();
    assert!((v - 245.0).abs() < 1e-9);
    // not increasing: depth repeats at point 3; flat top
    t3.depth[2] = 500;
    assert!(!t3.table_ok() && t3.table_volume(10.0).is_none());
    assert_eq!(t3.table_fault(), Some(3));
    t3.depth[2] = 1270;
    t3.volume[2] = 50;
    assert_eq!(t3.table_fault(), Some(3));
    // volumes may stay level between points, but the top must be above the first
    t3.volume[..3].copy_from_slice(&[0, 0, 340]);
    assert!(t3.table_ok());
    t3.volume[2] = 0;
    assert_eq!(t3.table_fault(), Some(3));
    // a points count out of range doesn't run off the table
    t3.points = 0;
    assert_eq!(t3.n(), 2);
    t3.points = 99;
    assert_eq!(t3.n(), POINTS);

    // tilt: a sensor 1 m toward the length axis' + end, that end 1 deg up:
    // it sits 17.45 mm above the centre
    let mut tp = t;
    tp.pos_length = 1000;
    let (depth, h) = tp.tilt_correct(50.0, 1.0, 0.0);
    let s1 = 1f64.to_radians().sin();
    assert!((h - 1000.0 * s1).abs() < 1e-9);
    assert!((depth - (50.0 + h) * (1.0 - s1 * s1).sqrt()).abs() < 1e-9);
    // level: depth = head
    assert_eq!(t.tilt_correct(42.0, 0.0, 0.0), (42.0, 0.0));
    tp.pos_width = -500;
    let (_, h) = tp.tilt_correct(0.0, 0.0, 2.0);
    assert!((h + 500.0 * 2f64.to_radians().sin()).abs() < 1e-9);

    // axes: code 0-2 +X/+Y/+Z, 3-5 the same negated, after the zero
    let ang = [152.0, -38.0, 8985.0];
    let zero = [2, -8, 0];
    assert_eq!(axis_angle(ang, zero, 0), 150.0);
    assert_eq!(axis_angle(ang, zero, 4), 30.0);
    assert_eq!(axis_angle(ang, zero, 5), -8985.0);
    let mut s = Settings { zero, ..Default::default() };
    assert_eq!(s.pitch_roll(ang), (150.0, -30.0));
    s.axis_length = 3;
    s.axis_width = 0;
    assert_eq!(s.pitch_roll(ang), (-150.0, 150.0));
    assert_eq!((s16_of(-40000.0), s16_of(1.5), u16_of(-3.0), u16_of(70000.0)), (0x8001, 2, 0, 65535));
}

#[test]
fn fresh2_level_panel() {
    use fresh2::*;
    use fresh2::Zone::*;
    // bands 0.30 / 1.00 deg: out past an edge at once, back in 0.05 deg inside it
    assert_eq!(led_zone(Level, 30, 30, 100), Level);
    assert_eq!(led_zone(Level, 31, 30, 100), Near);
    assert_eq!(led_zone(Level, -101, 30, 100), Far);
    assert_eq!(led_zone(Near, 30, 30, 100), Near);
    assert_eq!(led_zone(Near, 26, 30, 100), Near);
    assert_eq!(led_zone(Near, -25, 30, 100), Level);
    assert_eq!(led_zone(Far, 100, 30, 100), Far);
    assert_eq!(led_zone(Far, 96, 30, 100), Far);
    assert_eq!(led_zone(Far, 95, 30, 100), Near);
    assert_eq!(led_zone(Far, 10, 30, 100), Level);
    // a narrow band: at most half of it (level 0.04 deg: back in at 0.02)
    assert_eq!(led_zone(Near, 3, 4, 100), Near);
    assert_eq!(led_zone(Near, 2, 4, 100), Level);

    let s = Settings::default();
    let mut z = [Level; 2];
    // roll -0.38 (between the bands, the + end low: OUT1 blinks), pitch +1.52 (far, the - end low: OUT6)
    assert_eq!(led_pattern(&s, 152, -38, true, &mut z), (0b10_0000, 0b00_0001));
    assert_eq!(z, [Near, Far]);
    // level both ways: the two greens
    assert_eq!(led_pattern(&s, 10, -5, true, &mut [Level; 2]), (0b01_0010, 0));
    // roll +0.50 (- end low: OUT3 blinks), pitch -2.00 (+ end low: OUT4)
    assert_eq!(led_pattern(&s, -200, 50, true, &mut [Level; 2]), (0b00_1000, 0b00_0100));
    // coming back in: roll 0.27 stays near (hysteresis)
    let mut z = [Near, Level];
    assert_eq!(led_pattern(&s, 0, 27, true, &mut z), (0b01_0000, 0b00_0100));
    // no tilt: both greens blink; the zones start afresh
    let mut z = [Far, Far];
    assert_eq!(led_pattern(&s, 0, 0, false, &mut z), (0, OUT_GREENS));
    assert_eq!(z, [Level; 2]);
    // OUT7 / OUT8 follow holding 13 bits 6 / 7 in every mode
    let mut m = s;
    m.led_manual = 0b1100_0101;
    assert_eq!(led_pattern(&m, 0, 0, true, &mut [Level; 2]), (0b1101_0010, 0));
    m.led_mode = LED_OFF;
    assert_eq!(led_pattern(&m, 500, 500, true, &mut [Level; 2]), (0b1100_0000, 0));
    m.led_mode = LED_MANUAL;
    assert_eq!(led_pattern(&m, 500, 500, false, &mut [Level; 2]), (0b1100_0101, 0));
    // input 28
    assert_eq!(led_bits(0b10_0000, 0b00_0001, false), 0x0121);
    assert_eq!(led_bits(0, OUT_GREENS, false), 0x1212);
    assert_eq!(led_bits(0xFF, 0x01, true), 0);
    assert!(is_command(3) && !is_command(4) && is_command(0));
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
