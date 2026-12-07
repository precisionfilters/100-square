//! Serve simulated boards over TCP (raw RTU frames) so the GUI can be tried
//! without hardware: `cargo run --example sim_bus -- [port] [addr:type,...]`
//! then connect the GUI to "TCP 127.0.0.1:<port>".
//!
//! Defaults: port 5020, boards 1:io16,2:tc4,3:ui2,5:bat1,6:ac2,7:dc3,11:fresh2,12:level16.

use std::net::TcpListener;
use std::sync::{Arc, Mutex};

use square_test::boards::BoardType;
use square_test::sim::{SimBus, SimSlave, serve_tcp};

fn main() {
    let mut args = std::env::args().skip(1);
    let port: u16 = args.next().and_then(|p| p.parse().ok()).unwrap_or(5020);
    let spec = args.next().unwrap_or_else(|| "1:io16,2:tc4,3:ui2,5:bat1,6:ac2,7:dc3,11:fresh2,12:level16".into());
    let mut slaves = Vec::new();
    for item in spec.split(',') {
        let Some((a, t)) = item.split_once(':') else {
            eprintln!("bad board spec '{}', expected addr:type", item);
            std::process::exit(2);
        };
        let addr: u8 = a.trim().parse().expect("address 1-247");
        let kind = BoardType::ALL
            .into_iter()
            .find(|k| k.name() == t.trim())
            .unwrap_or_else(|| panic!("unknown board type '{}'", t));
        slaves.push(SimSlave::new(kind, addr));
    }
    let listener = TcpListener::bind(("127.0.0.1", port)).expect("bind");
    println!("simulated bus on 127.0.0.1:{} with {}", port, spec);
    serve_tcp(listener, Arc::new(Mutex::new(SimBus { slaves })));
}
