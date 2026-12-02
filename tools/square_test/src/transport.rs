//! Byte transports for the RTU master: a serial port (USB-RS485 adapter), a TCP
//! client carrying raw RTU frames (for simulated boards), and an in-memory
//! transport for tests.

use std::collections::VecDeque;
use std::io::{self, Read, Write};
use std::net::{TcpStream, ToSocketAddrs};
use std::time::Duration;

/// A half-duplex byte pipe to the bus.
pub trait Transport: Send {
    /// Send all bytes.
    fn write_all(&mut self, data: &[u8]) -> io::Result<()>;
    /// Read what is available, waiting up to `timeout` for the first byte.
    /// Returns 0 if nothing arrived in time.
    fn read(&mut self, buf: &mut [u8], timeout: Duration) -> io::Result<usize>;
    /// Throw away anything already received (stale bytes, echoes).
    fn clear_input(&mut self) -> io::Result<()>;
    /// Change the line speed. Transports without a line speed ignore it.
    fn set_baud(&mut self, _baud: u32) -> io::Result<()> {
        Ok(())
    }
    /// The line speed, if the transport has one.
    fn baud(&self) -> Option<u32> {
        None
    }
    /// Human readable description ("COM5 @ 19200", "tcp 127.0.0.1:5020").
    fn description(&self) -> String;
}

// ---- serial port ----------------------------------------------------------

/// List the serial ports on this machine with a short description.
pub fn list_serial_ports() -> Vec<(String, String)> {
    match serialport::available_ports() {
        Ok(ports) => ports
            .into_iter()
            .map(|p| {
                let desc = match p.port_type {
                    serialport::SerialPortType::UsbPort(u) => {
                        let mut d = format!("USB {:04X}:{:04X}", u.vid, u.pid);
                        if let Some(prod) = u.product {
                            d = format!("{} {}", d, prod);
                        }
                        d
                    }
                    serialport::SerialPortType::PciPort => "PCI".into(),
                    serialport::SerialPortType::BluetoothPort => "Bluetooth".into(),
                    serialport::SerialPortType::Unknown => String::new(),
                };
                (p.port_name, desc)
            })
            .collect(),
        Err(_) => Vec::new(),
    }
}

/// Serial port, 8N1.
pub struct SerialTransport {
    port: Box<dyn serialport::SerialPort>,
    name: String,
    baud: u32,
}

impl SerialTransport {
    pub fn open(name: &str, baud: u32) -> io::Result<Self> {
        let port = serialport::new(name, baud)
            .data_bits(serialport::DataBits::Eight)
            .parity(serialport::Parity::None)
            .stop_bits(serialport::StopBits::One)
            .flow_control(serialport::FlowControl::None)
            .timeout(Duration::from_millis(10))
            .open()
            .map_err(io::Error::other)?;
        Ok(SerialTransport { port, name: name.to_string(), baud })
    }
}

impl Transport for SerialTransport {
    fn write_all(&mut self, data: &[u8]) -> io::Result<()> {
        self.port.write_all(data)?;
        self.port.flush()
    }

    fn read(&mut self, buf: &mut [u8], timeout: Duration) -> io::Result<usize> {
        self.port.set_timeout(timeout.max(Duration::from_millis(1))).map_err(io::Error::other)?;
        match self.port.read(buf) {
            Ok(n) => Ok(n),
            Err(e) if e.kind() == io::ErrorKind::TimedOut || e.kind() == io::ErrorKind::WouldBlock => Ok(0),
            Err(e) => Err(e),
        }
    }

    fn clear_input(&mut self) -> io::Result<()> {
        self.port.clear(serialport::ClearBuffer::Input).map_err(io::Error::other)
    }

    fn set_baud(&mut self, baud: u32) -> io::Result<()> {
        self.port.set_baud_rate(baud).map_err(io::Error::other)?;
        self.baud = baud;
        Ok(())
    }

    fn baud(&self) -> Option<u32> {
        Some(self.baud)
    }

    fn description(&self) -> String {
        format!("{} @ {}", self.name, self.baud)
    }
}

// ---- TCP (raw RTU frames over a socket) -----------------------------------

/// TCP client that carries the same raw RTU bytes as the serial line (not
/// Modbus/TCP). `baud` is only used for the master's timing.
pub struct TcpTransport {
    stream: TcpStream,
    peer: String,
    baud: u32,
}

impl TcpTransport {
    pub fn connect(host_port: &str, baud: u32, timeout: Duration) -> io::Result<Self> {
        let mut last_err = io::Error::new(io::ErrorKind::NotFound, "address did not resolve");
        for addr in host_port.to_socket_addrs()? {
            match TcpStream::connect_timeout(&addr, timeout) {
                Ok(stream) => {
                    stream.set_nodelay(true)?;
                    return Ok(TcpTransport { stream, peer: host_port.to_string(), baud });
                }
                Err(e) => last_err = e,
            }
        }
        Err(last_err)
    }
}

impl Transport for TcpTransport {
    fn write_all(&mut self, data: &[u8]) -> io::Result<()> {
        self.stream.write_all(data)?;
        self.stream.flush()
    }

    fn read(&mut self, buf: &mut [u8], timeout: Duration) -> io::Result<usize> {
        self.stream.set_read_timeout(Some(timeout.max(Duration::from_millis(1))))?;
        match self.stream.read(buf) {
            Ok(0) => Err(io::Error::new(io::ErrorKind::UnexpectedEof, "connection closed by peer")),
            Ok(n) => Ok(n),
            Err(e) if e.kind() == io::ErrorKind::TimedOut || e.kind() == io::ErrorKind::WouldBlock => Ok(0),
            Err(e) => Err(e),
        }
    }

    fn clear_input(&mut self) -> io::Result<()> {
        self.stream.set_nonblocking(true)?;
        let mut scratch = [0u8; 512];
        let r = loop {
            match self.stream.read(&mut scratch) {
                Ok(0) => break Err(io::Error::new(io::ErrorKind::UnexpectedEof, "connection closed by peer")),
                Ok(_) => continue,
                Err(e) if e.kind() == io::ErrorKind::WouldBlock => break Ok(()),
                Err(e) => break Err(e),
            }
        };
        self.stream.set_nonblocking(false)?;
        r
    }

    fn set_baud(&mut self, baud: u32) -> io::Result<()> {
        self.baud = baud;
        Ok(())
    }

    fn baud(&self) -> Option<u32> {
        Some(self.baud)
    }

    fn description(&self) -> String {
        format!("tcp {}", self.peer)
    }
}

// ---- in-memory (tests, simulations) ---------------------------------------

/// Answers each complete request frame written to it. Returning `None` means
/// "no reply" (a timeout for the master).
pub type Responder = Box<dyn FnMut(&[u8]) -> Option<Vec<u8>> + Send>;

/// In-memory transport: every `write_all` is handed to a responder whose
/// answer becomes readable at once.
pub struct MemoryTransport {
    responder: Responder,
    rx: VecDeque<u8>,
    baud: u32,
    /// Every frame written, for inspection by tests.
    pub written: Vec<Vec<u8>>,
}

impl MemoryTransport {
    pub fn new(responder: Responder) -> Self {
        MemoryTransport { responder, rx: VecDeque::new(), baud: 19200, written: Vec::new() }
    }
}

impl Transport for MemoryTransport {
    fn write_all(&mut self, data: &[u8]) -> io::Result<()> {
        self.written.push(data.to_vec());
        if let Some(reply) = (self.responder)(data) {
            self.rx.extend(reply);
        }
        Ok(())
    }

    fn read(&mut self, buf: &mut [u8], timeout: Duration) -> io::Result<usize> {
        if self.rx.is_empty() {
            // Nothing will arrive: behave like a quiet line.
            std::thread::sleep(timeout.min(Duration::from_millis(2)));
            return Ok(0);
        }
        let n = buf.len().min(self.rx.len());
        for (i, b) in self.rx.drain(..n).enumerate() {
            buf[i] = b;
        }
        Ok(n)
    }

    fn clear_input(&mut self) -> io::Result<()> {
        self.rx.clear();
        Ok(())
    }

    fn set_baud(&mut self, baud: u32) -> io::Result<()> {
        self.baud = baud;
        Ok(())
    }

    fn baud(&self) -> Option<u32> {
        Some(self.baud)
    }

    fn description(&self) -> String {
        "memory".into()
    }
}
