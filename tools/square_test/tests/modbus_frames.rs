//! CRC, request building and reply parsing.

use square_test::modbus::*;

fn h(s: &str) -> Vec<u8> {
    s.split_whitespace().map(|b| u8::from_str_radix(b, 16).unwrap()).collect()
}

fn with_crc(s: &str) -> Vec<u8> {
    let mut f = h(s);
    append_crc(&mut f);
    f
}

#[test]
fn crc_known_answer() {
    // 01 03 00 00 00 0A -> C5 CD on the wire (low byte first)
    let f = Request::Read { table: Table::HoldingRegisters, start: 0, count: 10 }.frame(1);
    assert_eq!(f, h("01 03 00 00 00 0A C5 CD"));
    assert_eq!(crc16(&h("01 03 00 00 00 0A")), 0xCDC5);
    assert!(crc_ok(&f));
    // CRC over a frame including its CRC is zero
    assert_eq!(crc16(&f), 0);
    assert_eq!(crc16(&[]), 0xFFFF);
}

#[test]
fn build_fc01_read_coils() {
    let r = Request::Read { table: Table::Coils, start: 0x13, count: 0x25 };
    assert_eq!(r.function(), 1);
    assert_eq!(r.frame(0x11), h("11 01 00 13 00 25 0E 84"));
    assert_eq!(r.reply_len(), 3 + 5 + 2);
}

#[test]
fn build_fc02_read_discrete() {
    let r = Request::Read { table: Table::DiscreteInputs, start: 0xC4, count: 0x16 };
    assert_eq!(r.frame(0x11), h("11 02 00 C4 00 16 BA A9"));
    assert_eq!(r.reply_len(), 3 + 3 + 2);
}

#[test]
fn build_fc03_read_holding() {
    let r = Request::Read { table: Table::HoldingRegisters, start: 0x6B, count: 3 };
    assert_eq!(r.frame(0x11), h("11 03 00 6B 00 03 76 87"));
    assert_eq!(r.reply_len(), 3 + 6 + 2);
}

#[test]
fn build_fc04_read_input() {
    let r = Request::Read { table: Table::InputRegisters, start: 8, count: 1 };
    assert_eq!(r.frame(0x11), h("11 04 00 08 00 01 B2 98"));
}

#[test]
fn build_fc05_write_coil() {
    let on = Request::WriteCoil { addr: 0xAC, on: true };
    assert_eq!(on.frame(0x11), h("11 05 00 AC FF 00 4E 8B"));
    let off = Request::WriteCoil { addr: 0xAC, on: false };
    assert_eq!(off.pdu(), h("05 00 AC 00 00"));
    assert_eq!(on.reply_len(), 8);
}

#[test]
fn build_fc06_write_register() {
    let r = Request::WriteRegister { addr: 1, value: 3 };
    assert_eq!(r.frame(0x11), h("11 06 00 01 00 03 9A 9B"));
}

#[test]
fn build_fc15_write_coils() {
    // coils 20..29 = 1011 0011 10 -> CD 01
    let bits = [true, false, true, true, false, false, true, true, true, false];
    let r = Request::WriteCoils { start: 0x13, values: bits.to_vec() };
    assert_eq!(r.frame(0x11), h("11 0F 00 13 00 0A 02 CD 01 BF 0B"));
}

#[test]
fn build_fc16_write_registers() {
    let r = Request::WriteRegisters { start: 1, values: vec![0x000A, 0x0102] };
    assert_eq!(r.frame(0x11), h("11 10 00 01 00 02 04 00 0A 01 02 C6 F0"));
}

#[test]
fn request_limits() {
    assert!(Request::Read { table: Table::HoldingRegisters, start: 0, count: 0 }.validate().is_err());
    assert!(Request::Read { table: Table::HoldingRegisters, start: 0, count: 126 }.validate().is_err());
    assert!(Request::Read { table: Table::HoldingRegisters, start: 0, count: 125 }.validate().is_ok());
    assert!(Request::Read { table: Table::Coils, start: 0, count: 2000 }.validate().is_ok());
    assert!(Request::Read { table: Table::Coils, start: 0, count: 2001 }.validate().is_err());
    assert!(Request::Read { table: Table::InputRegisters, start: 65535, count: 2 }.validate().is_err());
    assert!(Request::WriteRegisters { start: 0, values: vec![] }.validate().is_err());
    assert!(Request::WriteRegisters { start: 0, values: vec![0; 124] }.validate().is_err());
    assert!(Request::WriteCoils { start: 0, values: vec![true; 1969] }.validate().is_err());
}

#[test]
fn bit_packing() {
    let bits = [true, false, false, false, false, false, false, false, true];
    assert_eq!(pack_bits(&bits), vec![0x01, 0x01]);
    assert_eq!(unpack_bits(&[0x01, 0x01], 9), bits.to_vec());
}

#[test]
fn parse_read_coils_reply() {
    let req = Request::Read { table: Table::Coils, start: 0x13, count: 0x25 };
    let reply = with_crc("11 01 05 CD 6B B2 0E 1B");
    let bits = parse_reply(&req, 0x11, &reply).unwrap().bits().unwrap();
    assert_eq!(bits.len(), 37);
    // 0xCD = 1100 1101 -> coil 20 on, 21 off, 22 on, 23 on
    assert_eq!(&bits[..4], &[true, false, true, true]);
    // last byte 0x1B, only 5 bits used: 1 1 0 1 1
    assert_eq!(&bits[32..], &[true, true, false, true, true]);
}

#[test]
fn parse_read_discrete_reply() {
    let req = Request::Read { table: Table::DiscreteInputs, start: 0xC4, count: 0x16 };
    let reply = with_crc("11 02 03 AC DB 35");
    let bits = parse_reply(&req, 0x11, &reply).unwrap().bits().unwrap();
    assert_eq!(bits.len(), 22);
    assert!(!bits[0] && !bits[1] && bits[2] && bits[3]);
}

#[test]
fn parse_read_holding_reply() {
    let req = Request::Read { table: Table::HoldingRegisters, start: 0x6B, count: 3 };
    let reply = with_crc("11 03 06 AE 41 56 52 43 40");
    assert_eq!(parse_reply(&req, 0x11, &reply).unwrap(), Response::Registers(vec![0xAE41, 0x5652, 0x4340]));
}

#[test]
fn parse_read_input_reply() {
    let req = Request::Read { table: Table::InputRegisters, start: 8, count: 1 };
    let reply = with_crc("11 04 02 00 0A");
    assert_eq!(parse_reply(&req, 0x11, &reply).unwrap(), Response::Registers(vec![10]));
}

#[test]
fn parse_write_replies() {
    let r = Request::WriteCoil { addr: 0xAC, on: true };
    assert_eq!(parse_reply(&r, 0x11, &h("11 05 00 AC FF 00 4E 8B")).unwrap(), Response::WriteOk);
    let r = Request::WriteRegister { addr: 1, value: 3 };
    assert_eq!(parse_reply(&r, 0x11, &h("11 06 00 01 00 03 9A 9B")).unwrap(), Response::WriteOk);
    let r = Request::WriteCoils { start: 0x13, values: vec![true; 10] };
    assert_eq!(parse_reply(&r, 0x11, &with_crc("11 0F 00 13 00 0A")).unwrap(), Response::WriteOk);
    let r = Request::WriteRegisters { start: 1, values: vec![10, 258] };
    assert_eq!(parse_reply(&r, 0x11, &with_crc("11 10 00 01 00 02")).unwrap(), Response::WriteOk);
}

#[test]
fn parse_write_reply_bad_echo() {
    let r = Request::WriteRegister { addr: 1, value: 3 };
    assert_eq!(parse_reply(&r, 0x11, &with_crc("11 06 00 01 00 04")), Err(ModbusError::BadEcho));
    let r = Request::WriteRegisters { start: 1, values: vec![10, 258] };
    assert_eq!(parse_reply(&r, 0x11, &with_crc("11 10 00 01 00 03")), Err(ModbusError::BadEcho));
}

#[test]
fn parse_exception_reply() {
    let req = Request::Read { table: Table::Coils, start: 0, count: 1 };
    // known frame: slave 10, exception 02 to function 01
    let reply = h("0A 81 02 B0 53");
    assert_eq!(parse_reply(&req, 10, &reply), Err(ModbusError::Exception { function: 1, code: 2 }));
    let req = Request::WriteRegister { addr: 5, value: 9 };
    let reply = with_crc("01 86 03");
    let e = parse_reply(&req, 1, &reply).unwrap_err();
    assert_eq!(e.exception_code(), Some(3));
    assert!(!e.is_retryable());
    assert!(e.to_string().contains("illegal data value"));
}

#[test]
fn reject_bad_crc() {
    let req = Request::Read { table: Table::InputRegisters, start: 8, count: 1 };
    let mut reply = with_crc("11 04 02 00 0A");
    reply[4] ^= 0x01;
    assert_eq!(parse_reply(&req, 0x11, &reply), Err(ModbusError::Crc));
    let mut reply = with_crc("11 04 02 00 0A");
    let n = reply.len();
    reply[n - 1] ^= 0xFF;
    assert_eq!(parse_reply(&req, 0x11, &reply), Err(ModbusError::Crc));
}

#[test]
fn reject_wrong_address() {
    let req = Request::Read { table: Table::InputRegisters, start: 8, count: 1 };
    let reply = with_crc("12 04 02 00 0A");
    assert_eq!(parse_reply(&req, 0x11, &reply), Err(ModbusError::WrongAddress { expected: 0x11, got: 0x12 }));
}

#[test]
fn reject_wrong_function() {
    let req = Request::Read { table: Table::InputRegisters, start: 8, count: 1 };
    let reply = with_crc("11 03 02 00 0A");
    assert_eq!(parse_reply(&req, 0x11, &reply), Err(ModbusError::WrongFunction { expected: 4, got: 3 }));
    // an exception for another function is a wrong function too
    let reply = with_crc("11 83 02");
    assert_eq!(parse_reply(&req, 0x11, &reply), Err(ModbusError::WrongFunction { expected: 4, got: 0x83 }));
}

#[test]
fn reject_short_and_long_frames() {
    let req = Request::Read { table: Table::InputRegisters, start: 8, count: 2 };
    // too short to be any frame
    assert!(matches!(parse_reply(&req, 0x11, &h("11 04 02")), Err(ModbusError::BadLength { .. })));
    // valid CRC but one register instead of two
    let reply = with_crc("11 04 02 00 0A");
    assert_eq!(parse_reply(&req, 0x11, &reply), Err(ModbusError::BadLength { expected: 9, got: 7 }));
    // byte count disagrees with the frame length
    let reply = with_crc("11 04 03 00 0A 00 0B");
    assert!(matches!(parse_reply(&req, 0x11, &reply), Err(ModbusError::BadLength { .. })));
    // too long
    let reply = with_crc("11 04 04 00 0A 00 0B 00");
    assert!(matches!(parse_reply(&req, 0x11, &reply), Err(ModbusError::BadLength { .. })));
}

#[test]
fn expected_length_from_header() {
    assert_eq!(expected_reply_len(&h("01")), None);
    assert_eq!(expected_reply_len(&h("01 03")), None);
    assert_eq!(expected_reply_len(&h("01 03 06")), Some(11));
    assert_eq!(expected_reply_len(&h("01 83")), Some(5));
    assert_eq!(expected_reply_len(&h("01 06")), Some(8));
    assert_eq!(expected_reply_len(&h("01 10")), Some(8));
}

#[test]
fn timing_from_baud() {
    let t = Timing { baud: 9600 };
    // 3.5 * 11 bits / 9600 = 4.01 ms
    assert_eq!(t.t35().as_micros(), 4010);
    // never below 1.75 ms
    assert_eq!(Timing { baud: 115200 }.t35().as_micros(), 1750);
    assert_eq!(Timing { baud: 19200 }.t35().as_micros(), 2005);
    assert_eq!(Timing { baud: 1200 }.char_time().as_micros(), 9166);
}

#[test]
fn hex_dump() {
    assert_eq!(hex(&[0x01, 0xAB, 0x00]), "01 AB 00");
    assert_eq!(hex(&[]), "");
}
