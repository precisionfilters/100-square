//! Modbus RTU test library for the 100-square board series.
//!
//! * [`modbus`]: RTU master (CRC, frames, reply validation, timeouts, retries)
//! * [`transport`]: serial port, TCP (raw RTU bytes) and in-memory transports
//! * [`boards`]: typed decode/encode of every board's registers (REGISTERS.md)
//! * [`selftest`]: scripted per-board checks
//! * [`sim`]: simulated slaves that answer like the firmware
//! * [`comms`]: a thread that owns the bus and talks over channels
//!
//! Headless use:
//! ```no_run
//! use square_test::{modbus::Master, transport::TcpTransport};
//! use std::time::Duration;
//! let t = TcpTransport::connect("127.0.0.1:5020", 19200, Duration::from_secs(1)).unwrap();
//! let mut m = Master::new(Box::new(t));
//! let shared = m.read_input(1, 100, 4).unwrap();
//! println!("firmware {:#06x}, board type {}", shared[0], shared[3]);
//! ```

pub mod boards;
pub mod comms;
pub mod modbus;
pub mod selftest;
pub mod sim;
pub mod transport;
