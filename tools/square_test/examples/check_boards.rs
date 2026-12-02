//! Headless check: connect to boards (serial port or TCP), identify each one
//! and run the same self test as the GUI's "Self test" button. No window.
//!
//!   cargo run --release --example check_boards -- 127.0.0.1:5021 127.0.0.1:5022
//!   cargo run --release --example check_boards -- COM5 --addr 1,2,3
//!
//! A target containing ':' is TCP (e.g. a virtual board from
//! lib/firmware/hosttest/build_vboards.sh), anything else a serial port at
//! 19200. Exit code 1 if any check fails or a board doesn't answer.

use std::time::Duration;

use square_test::boards::BoardType;
use square_test::modbus::Master;
use square_test::selftest;
use square_test::transport::{SerialTransport, TcpTransport, Transport};

fn main() {
    let mut targets = Vec::new();
    let mut addrs: Vec<u8> = vec![1];
    let mut args = std::env::args().skip(1);
    while let Some(a) = args.next() {
        if a == "--addr" {
            let list = args.next().expect("--addr 1,2,3");
            addrs = list.split(',').map(|x| x.trim().parse().expect("address 1-247")).collect();
        } else {
            targets.push(a);
        }
    }
    if targets.is_empty() {
        eprintln!("usage: check_boards <COMn | host:port>... [--addr 1,2,3]");
        std::process::exit(2);
    }
    let mut failed = 0;
    for t in &targets {
        let transport: Box<dyn Transport> = if t.contains(':') {
            Box::new(TcpTransport::connect(t, 19200, Duration::from_secs(2)).expect("TCP connect"))
        } else {
            Box::new(SerialTransport::open(t, 19200).expect("open serial port"))
        };
        let mut m = Master::new(transport);
        for &a in &addrs {
            let id = match m.read_input(a, 100, 4) {
                Ok(v) => v,
                Err(e) => {
                    println!("{t} addr {a}: no answer ({e:?})");
                    failed += 1;
                    continue;
                }
            };
            let Some(kind) = BoardType::from_code(id[3]) else {
                println!("{t} addr {a}: unknown board type {}", id[3]);
                failed += 1;
                continue;
            };
            println!("== {t} addr {a}: {} firmware {}.{}", kind.name(), id[0] >> 8, id[0] & 0xFF);
            let checks = selftest::run(&mut m, a, kind, &mut |_| {});
            for c in &checks {
                println!("  {}  {:<40} {}", if c.passed { "pass" } else { "FAIL" }, c.name, c.detail);
            }
            let bad = checks.iter().filter(|c| !c.passed).count();
            println!("  {} passed, {} failed", checks.len() - bad, bad);
            failed += bad;
        }
    }
    std::process::exit(if failed > 0 { 1 } else { 0 });
}
