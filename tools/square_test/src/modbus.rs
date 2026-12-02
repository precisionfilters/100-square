//! Modbus RTU master: CRC, request frames, reply parsing and validation, and a
//! [`Master`] that runs requests over any [`Transport`] with timeouts and retries.
//!
//! Frame layout (RTU): address, function code, data..., CRC low byte, CRC high byte.
//! All 16-bit fields inside the PDU are big endian.

use std::fmt;
use std::time::{Duration, Instant};

use crate::transport::Transport;

/// Largest RTU frame (address + PDU of up to 253 bytes + CRC).
pub const MAX_FRAME: usize = 256;

/// Modbus CRC-16 (polynomial 0xA001 reflected, initial value 0xFFFF).
/// The result goes on the wire low byte first.
pub fn crc16(data: &[u8]) -> u16 {
    let mut crc: u16 = 0xFFFF;
    for &b in data {
        crc ^= b as u16;
        for _ in 0..8 {
            crc = if crc & 1 != 0 { (crc >> 1) ^ 0xA001 } else { crc >> 1 };
        }
    }
    crc
}

/// Append the CRC (low byte first) to a frame body.
pub fn append_crc(frame: &mut Vec<u8>) {
    let crc = crc16(frame);
    frame.push(crc as u8);
    frame.push((crc >> 8) as u8);
}

/// True if the last two bytes of `frame` are its correct CRC.
pub fn crc_ok(frame: &[u8]) -> bool {
    frame.len() >= 3 && crc16(frame) == 0
}

/// The four Modbus data tables.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, PartialOrd, Ord)]
pub enum Table {
    Coils,
    DiscreteInputs,
    HoldingRegisters,
    InputRegisters,
}

impl Table {
    pub const ALL: [Table; 4] = [
        Table::Coils,
        Table::DiscreteInputs,
        Table::HoldingRegisters,
        Table::InputRegisters,
    ];

    pub fn name(self) -> &'static str {
        match self {
            Table::Coils => "Coils",
            Table::DiscreteInputs => "Discrete inputs",
            Table::HoldingRegisters => "Holding registers",
            Table::InputRegisters => "Input registers",
        }
    }

    /// Function code used to read this table.
    pub fn read_function(self) -> u8 {
        match self {
            Table::Coils => 1,
            Table::DiscreteInputs => 2,
            Table::HoldingRegisters => 3,
            Table::InputRegisters => 4,
        }
    }

    pub fn is_bits(self) -> bool {
        matches!(self, Table::Coils | Table::DiscreteInputs)
    }

    pub fn is_writable(self) -> bool {
        matches!(self, Table::Coils | Table::HoldingRegisters)
    }

    /// Largest count one read request may ask for.
    pub fn max_read(self) -> u16 {
        if self.is_bits() { 2000 } else { 125 }
    }
}

impl fmt::Display for Table {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(self.name())
    }
}

/// One Modbus request (the PDU, without the slave address).
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Request {
    /// FC 01, 02, 03 or 04.
    Read { table: Table, start: u16, count: u16 },
    /// FC 05.
    WriteCoil { addr: u16, on: bool },
    /// FC 06.
    WriteRegister { addr: u16, value: u16 },
    /// FC 15.
    WriteCoils { start: u16, values: Vec<bool> },
    /// FC 16.
    WriteRegisters { start: u16, values: Vec<u16> },
}

impl Request {
    pub fn function(&self) -> u8 {
        match self {
            Request::Read { table, .. } => table.read_function(),
            Request::WriteCoil { .. } => 5,
            Request::WriteRegister { .. } => 6,
            Request::WriteCoils { .. } => 15,
            Request::WriteRegisters { .. } => 16,
        }
    }

    pub fn is_write(&self) -> bool {
        !matches!(self, Request::Read { .. })
    }

    /// Table, first address and number of items the request touches.
    pub fn span(&self) -> (Table, u16, u16) {
        match self {
            Request::Read { table, start, count } => (*table, *start, *count),
            Request::WriteCoil { addr, .. } => (Table::Coils, *addr, 1),
            Request::WriteRegister { addr, .. } => (Table::HoldingRegisters, *addr, 1),
            Request::WriteCoils { start, values } => (Table::Coils, *start, values.len() as u16),
            Request::WriteRegisters { start, values } => {
                (Table::HoldingRegisters, *start, values.len() as u16)
            }
        }
    }

    /// Check the request against the Modbus limits before it goes on the wire.
    pub fn validate(&self) -> Result<(), ModbusError> {
        let bad = |s: &str| Err(ModbusError::InvalidRequest(s.to_string()));
        match self {
            Request::Read { table, start, count } => {
                if *count == 0 || *count > table.max_read() {
                    return bad(&format!("count must be 1-{}", table.max_read()));
                }
                if *start as u32 + *count as u32 > 0x1_0000 {
                    return bad("range runs past address 65535");
                }
            }
            Request::WriteCoils { start, values } => {
                if values.is_empty() || values.len() > 1968 {
                    return bad("coil count must be 1-1968");
                }
                if *start as u32 + values.len() as u32 > 0x1_0000 {
                    return bad("range runs past address 65535");
                }
            }
            Request::WriteRegisters { start, values } => {
                if values.is_empty() || values.len() > 123 {
                    return bad("register count must be 1-123");
                }
                if *start as u32 + values.len() as u32 > 0x1_0000 {
                    return bad("range runs past address 65535");
                }
            }
            Request::WriteCoil { .. } | Request::WriteRegister { .. } => {}
        }
        Ok(())
    }

    /// The PDU: function code followed by its data.
    pub fn pdu(&self) -> Vec<u8> {
        let mut p = vec![self.function()];
        match self {
            Request::Read { start, count, .. } => {
                p.extend_from_slice(&start.to_be_bytes());
                p.extend_from_slice(&count.to_be_bytes());
            }
            Request::WriteCoil { addr, on } => {
                p.extend_from_slice(&addr.to_be_bytes());
                p.extend_from_slice(&(if *on { 0xFF00u16 } else { 0 }).to_be_bytes());
            }
            Request::WriteRegister { addr, value } => {
                p.extend_from_slice(&addr.to_be_bytes());
                p.extend_from_slice(&value.to_be_bytes());
            }
            Request::WriteCoils { start, values } => {
                p.extend_from_slice(&start.to_be_bytes());
                p.extend_from_slice(&(values.len() as u16).to_be_bytes());
                let packed = pack_bits(values);
                p.push(packed.len() as u8);
                p.extend_from_slice(&packed);
            }
            Request::WriteRegisters { start, values } => {
                p.extend_from_slice(&start.to_be_bytes());
                p.extend_from_slice(&(values.len() as u16).to_be_bytes());
                p.push((values.len() * 2) as u8);
                for v in values {
                    p.extend_from_slice(&v.to_be_bytes());
                }
            }
        }
        p
    }

    /// Complete RTU frame for `slave` including the CRC.
    pub fn frame(&self, slave: u8) -> Vec<u8> {
        let mut f = vec![slave];
        f.extend_from_slice(&self.pdu());
        append_crc(&mut f);
        f
    }

    /// Length of a normal (non-exception) reply frame, CRC included.
    pub fn reply_len(&self) -> usize {
        match self {
            Request::Read { table, count, .. } => {
                let data = if table.is_bits() {
                    (*count as usize).div_ceil(8)
                } else {
                    *count as usize * 2
                };
                3 + data + 2
            }
            _ => 8,
        }
    }
}

impl fmt::Display for Request {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Request::Read { table, start, count } => {
                write!(f, "read {} {}..{}", table.name().to_lowercase(), start, *start as u32 + *count as u32 - 1)
            }
            Request::WriteCoil { addr, on } => write!(f, "write coil {} = {}", addr, if *on { "on" } else { "off" }),
            Request::WriteRegister { addr, value } => write!(f, "write holding {} = {}", addr, value),
            Request::WriteCoils { start, values } => write!(f, "write {} coils from {}", values.len(), start),
            Request::WriteRegisters { start, values } => {
                write!(f, "write {} holding registers from {}", values.len(), start)
            }
        }
    }
}

/// Pack bits LSB first, as FC 01/02/15 do.
pub fn pack_bits(bits: &[bool]) -> Vec<u8> {
    let mut out = vec![0u8; bits.len().div_ceil(8)];
    for (i, &b) in bits.iter().enumerate() {
        if b {
            out[i / 8] |= 1 << (i % 8);
        }
    }
    out
}

/// Unpack `count` bits, LSB first.
pub fn unpack_bits(bytes: &[u8], count: usize) -> Vec<bool> {
    (0..count).map(|i| bytes.get(i / 8).is_some_and(|b| (b >> (i % 8)) & 1 != 0)).collect()
}

/// Successful reply content.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Response {
    Bits(Vec<bool>),
    Registers(Vec<u16>),
    /// A write was acknowledged (or a broadcast was sent).
    WriteOk,
}

impl Response {
    pub fn registers(self) -> Option<Vec<u16>> {
        match self {
            Response::Registers(r) => Some(r),
            _ => None,
        }
    }
    pub fn bits(self) -> Option<Vec<bool>> {
        match self {
            Response::Bits(b) => Some(b),
            _ => None,
        }
    }
}

/// Text for a Modbus exception code.
pub fn exception_name(code: u8) -> &'static str {
    match code {
        1 => "illegal function",
        2 => "illegal data address",
        3 => "illegal data value",
        4 => "slave device failure",
        5 => "acknowledge",
        6 => "slave device busy",
        8 => "memory parity error",
        10 => "gateway path unavailable",
        11 => "gateway target failed to respond",
        _ => "unknown exception",
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum ModbusError {
    /// No (complete) reply within the response timeout. `received` bytes did arrive.
    Timeout { received: usize },
    /// Reply CRC wrong.
    Crc,
    /// Reply came from another slave address.
    WrongAddress { expected: u8, got: u8 },
    /// Reply carries a different function code.
    WrongFunction { expected: u8, got: u8 },
    /// Reply length or byte count does not match the request.
    BadLength { expected: usize, got: usize },
    /// Reply is well formed but does not echo the request (write replies).
    BadEcho,
    /// The slave answered with an exception.
    Exception { function: u8, code: u8 },
    /// The request breaks Modbus limits; nothing was sent.
    InvalidRequest(String),
    /// Transport failure (port gone, connection closed...).
    Io(String),
    /// Not connected.
    NotConnected,
}

impl ModbusError {
    /// Errors worth retrying (line noise, lost frames). Exceptions are real answers.
    pub fn is_retryable(&self) -> bool {
        matches!(
            self,
            ModbusError::Timeout { .. }
                | ModbusError::Crc
                | ModbusError::WrongAddress { .. }
                | ModbusError::WrongFunction { .. }
                | ModbusError::BadLength { .. }
                | ModbusError::BadEcho
        )
    }

    pub fn exception_code(&self) -> Option<u8> {
        match self {
            ModbusError::Exception { code, .. } => Some(*code),
            _ => None,
        }
    }
}

impl fmt::Display for ModbusError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            ModbusError::Timeout { received: 0 } => write!(f, "timeout (no reply)"),
            ModbusError::Timeout { received } => write!(f, "timeout ({} bytes of an incomplete reply)", received),
            ModbusError::Crc => write!(f, "CRC error in reply"),
            ModbusError::WrongAddress { expected, got } => {
                write!(f, "reply from address {} (expected {})", got, expected)
            }
            ModbusError::WrongFunction { expected, got } => {
                write!(f, "reply function {} (expected {})", got, expected)
            }
            ModbusError::BadLength { expected, got } => {
                write!(f, "reply length {} bytes (expected {})", got, expected)
            }
            ModbusError::BadEcho => write!(f, "write reply does not echo the request"),
            ModbusError::Exception { function, code } => {
                write!(f, "exception {:02} ({}) to function {:02}", code, exception_name(*code), function)
            }
            ModbusError::InvalidRequest(s) => write!(f, "invalid request: {}", s),
            ModbusError::Io(s) => write!(f, "I/O error: {}", s),
            ModbusError::NotConnected => write!(f, "not connected"),
        }
    }
}

impl std::error::Error for ModbusError {}

impl From<std::io::Error> for ModbusError {
    fn from(e: std::io::Error) -> Self {
        ModbusError::Io(e.to_string())
    }
}

/// How many bytes a reply frame will have, judging from the bytes so far.
/// `None` until enough of the header has arrived to tell.
pub fn expected_reply_len(partial: &[u8]) -> Option<usize> {
    if partial.len() < 2 {
        return None;
    }
    let fc = partial[1];
    if fc & 0x80 != 0 {
        return Some(5);
    }
    match fc {
        1..=4 => partial.get(2).map(|&n| 3 + n as usize + 2),
        5 | 6 | 15 | 16 => Some(8),
        // Unknown function: wait for the inter-frame gap / timeout.
        _ => None,
    }
}

/// Parse and validate a complete reply `frame` to `req` sent to `slave`.
pub fn parse_reply(req: &Request, slave: u8, frame: &[u8]) -> Result<Response, ModbusError> {
    if frame.len() < 5 {
        return Err(ModbusError::BadLength { expected: req.reply_len(), got: frame.len() });
    }
    if !crc_ok(frame) {
        return Err(ModbusError::Crc);
    }
    if frame[0] != slave {
        return Err(ModbusError::WrongAddress { expected: slave, got: frame[0] });
    }
    let fc = req.function();
    if frame[1] == fc | 0x80 {
        if frame.len() != 5 {
            return Err(ModbusError::BadLength { expected: 5, got: frame.len() });
        }
        return Err(ModbusError::Exception { function: fc, code: frame[2] });
    }
    if frame[1] != fc {
        return Err(ModbusError::WrongFunction { expected: fc, got: frame[1] });
    }
    let expected = req.reply_len();
    if frame.len() != expected {
        return Err(ModbusError::BadLength { expected, got: frame.len() });
    }
    match req {
        Request::Read { table, count, .. } => {
            let n = frame[2] as usize;
            if n != expected - 5 {
                return Err(ModbusError::BadLength { expected, got: frame.len() });
            }
            let data = &frame[3..3 + n];
            if table.is_bits() {
                Ok(Response::Bits(unpack_bits(data, *count as usize)))
            } else {
                Ok(Response::Registers(
                    data.as_chunks::<2>().0.iter().map(|c| u16::from_be_bytes(*c)).collect(),
                ))
            }
        }
        Request::WriteCoil { .. } | Request::WriteRegister { .. } => {
            // Reply echoes the request PDU.
            if frame[1..6] != req.pdu()[..] {
                return Err(ModbusError::BadEcho);
            }
            Ok(Response::WriteOk)
        }
        Request::WriteCoils { .. } | Request::WriteRegisters { .. } => {
            // Reply: function, start, count.
            if frame[1..6] != req.pdu()[..5] {
                return Err(ModbusError::BadEcho);
            }
            Ok(Response::WriteOk)
        }
    }
}

/// Bus timing for a baud rate (11 bits per character for 8N1 + start/stop, as the spec counts).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Timing {
    pub baud: u32,
}

impl Timing {
    pub fn char_time(&self) -> Duration {
        Duration::from_nanos(11_000_000_000 / self.baud.max(1) as u64)
    }
    /// 3.5 character times, at least 1.75 ms (as the spec says above 19200 baud).
    pub fn t35(&self) -> Duration {
        let us = 38_500_000u64 / self.baud.max(1) as u64;
        Duration::from_micros(us.max(1750))
    }
    /// Time to put `n` bytes on the wire.
    pub fn bytes_time(&self, n: usize) -> Duration {
        self.char_time() * n as u32
    }
}

/// Direction of a frame in the traffic log.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Direction {
    Tx,
    Rx,
}

/// One logged frame.
#[derive(Debug, Clone)]
pub struct TrafficEntry {
    pub time: Instant,
    pub dir: Direction,
    pub bytes: Vec<u8>,
    /// Outcome, e.g. "ok", "timeout", "CRC error" (RX side) or the request text (TX side).
    pub note: String,
}

/// Hex dump "01 03 00 00".
pub fn hex(bytes: &[u8]) -> String {
    let mut s = String::with_capacity(bytes.len() * 3);
    for (i, b) in bytes.iter().enumerate() {
        if i > 0 {
            s.push(' ');
        }
        s.push_str(&format!("{:02X}", b));
    }
    s
}

/// Counters kept by the master.
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct Stats {
    /// Frames sent (each retry counts).
    pub sent: u64,
    /// Requests answered correctly (exceptions not included).
    pub ok: u64,
    pub timeouts: u64,
    pub crc_errors: u64,
    pub exceptions: u64,
    /// Wrong address/function/length/echo.
    pub bad_frames: u64,
    pub retries: u64,
}

/// Modbus RTU master over a [`Transport`].
pub struct Master {
    transport: Box<dyn Transport>,
    timing: Timing,
    /// Time from the end of the request to the first byte of the reply.
    pub response_timeout: Duration,
    /// Extra attempts after a timeout or a bad frame (not after an exception).
    pub retries: u32,
    /// Pause after a broadcast so slaves can act before the next frame.
    pub broadcast_delay: Duration,
    last_activity: Option<Instant>,
    stats: Stats,
    capture: bool,
    traffic: Vec<TrafficEntry>,
}

impl Master {
    pub const DEFAULT_BAUD: u32 = 19200;
    pub const DEFAULT_TIMEOUT: Duration = Duration::from_millis(200);

    pub fn new(transport: Box<dyn Transport>) -> Self {
        let baud = transport.baud().unwrap_or(Self::DEFAULT_BAUD);
        Master {
            transport,
            timing: Timing { baud },
            response_timeout: Self::DEFAULT_TIMEOUT,
            retries: 1,
            broadcast_delay: Duration::from_millis(20),
            last_activity: None,
            stats: Stats::default(),
            capture: false,
            traffic: Vec::new(),
        }
    }

    pub fn with_timeout(mut self, t: Duration) -> Self {
        self.response_timeout = t;
        self
    }

    pub fn with_retries(mut self, n: u32) -> Self {
        self.retries = n;
        self
    }

    pub fn baud(&self) -> u32 {
        self.timing.baud
    }

    pub fn timing(&self) -> Timing {
        self.timing
    }

    /// Change the line speed (serial ports switch; TCP only uses it for timing).
    pub fn set_baud(&mut self, baud: u32) -> Result<(), ModbusError> {
        self.transport.set_baud(baud)?;
        self.timing = Timing { baud };
        Ok(())
    }

    pub fn transport_description(&self) -> String {
        self.transport.description()
    }

    pub fn stats(&self) -> Stats {
        self.stats
    }

    pub fn reset_stats(&mut self) {
        self.stats = Stats::default();
    }

    /// Record TX/RX frames for [`Master::take_traffic`].
    pub fn set_capture(&mut self, on: bool) {
        self.capture = on;
        if !on {
            self.traffic.clear();
        }
    }

    pub fn take_traffic(&mut self) -> Vec<TrafficEntry> {
        std::mem::take(&mut self.traffic)
    }

    fn log(&mut self, dir: Direction, bytes: &[u8], note: String) {
        if self.capture {
            self.traffic.push(TrafficEntry { time: Instant::now(), dir, bytes: bytes.to_vec(), note });
            if self.traffic.len() > 10_000 {
                self.traffic.drain(..5_000);
            }
        }
    }

    /// Run one request with retries. `slave` 0 is broadcast: writes only, no reply.
    pub fn execute(&mut self, slave: u8, req: &Request) -> Result<Response, ModbusError> {
        req.validate()?;
        if slave == 0 {
            if !req.is_write() {
                return Err(ModbusError::InvalidRequest("broadcast (address 0) is for writes only".into()));
            }
            self.send(slave, req)?;
            std::thread::sleep(self.broadcast_delay + self.timing.t35());
            self.last_activity = Some(Instant::now());
            self.stats.ok += 1;
            return Ok(Response::WriteOk);
        }
        if slave > 247 {
            return Err(ModbusError::InvalidRequest("slave address must be 0-247".into()));
        }
        let mut attempt = 0;
        loop {
            let r = self.transact_once(slave, req);
            match &r {
                Ok(_) => self.stats.ok += 1,
                Err(ModbusError::Timeout { .. }) => self.stats.timeouts += 1,
                Err(ModbusError::Crc) => self.stats.crc_errors += 1,
                Err(ModbusError::Exception { .. }) => self.stats.exceptions += 1,
                Err(e) if e.is_retryable() => self.stats.bad_frames += 1,
                Err(_) => {}
            }
            match r {
                Err(e) if e.is_retryable() && attempt < self.retries => {
                    attempt += 1;
                    self.stats.retries += 1;
                }
                other => return other,
            }
        }
    }

    fn wait_gap(&self) {
        if let Some(t) = self.last_activity {
            let gap = self.timing.t35();
            let since = t.elapsed();
            if since < gap {
                std::thread::sleep(gap - since);
            }
        }
    }

    fn send(&mut self, slave: u8, req: &Request) -> Result<(), ModbusError> {
        let frame = req.frame(slave);
        self.wait_gap();
        self.transport.clear_input()?;
        self.log(Direction::Tx, &frame, format!("to {}: {}", slave, req));
        self.transport.write_all(&frame)?;
        self.stats.sent += 1;
        Ok(())
    }

    fn transact_once(&mut self, slave: u8, req: &Request) -> Result<Response, ModbusError> {
        self.send(slave, req)?;
        let sent_len = req.frame(slave).len();
        // The request still has to leave the adapter; then the slave has
        // `response_timeout` to start, plus the time the reply takes on the wire.
        let start = Instant::now();
        let first_byte_deadline = start + self.timing.bytes_time(sent_len) + self.response_timeout;
        let mut buf: Vec<u8> = Vec::with_capacity(MAX_FRAME);
        let mut chunk = [0u8; MAX_FRAME];
        let mut deadline = first_byte_deadline;
        let result = loop {
            if let Some(n) = expected_reply_len(&buf)
                && buf.len() >= n
            {
                buf.truncate(n);
                break parse_reply(req, slave, &buf);
            }
            if buf.len() >= MAX_FRAME {
                break Err(ModbusError::BadLength { expected: req.reply_len(), got: buf.len() });
            }
            let now = Instant::now();
            if now >= deadline {
                if buf.is_empty() {
                    break Err(ModbusError::Timeout { received: 0 });
                }
                // Something arrived but not a complete frame as far as we can tell.
                if expected_reply_len(&buf).is_none() && buf.len() >= 5 {
                    break parse_reply(req, slave, &buf);
                }
                break Err(ModbusError::Timeout { received: buf.len() });
            }
            let n = self.transport.read(&mut chunk, deadline - now)?;
            if n > 0 {
                if buf.is_empty() {
                    // Reply started: allow the whole expected frame plus slack for
                    // USB adapter latency (FTDI-style 16 ms timers) and 3.5 char gaps.
                    let budget = self.timing.bytes_time(req.reply_len() + 8)
                        + self.timing.t35() * 2
                        + Duration::from_millis(50);
                    deadline = Instant::now() + budget;
                }
                buf.extend_from_slice(&chunk[..n]);
            }
        };
        self.last_activity = Some(Instant::now());
        let note = match &result {
            Ok(_) => "ok".to_string(),
            Err(e) => e.to_string(),
        };
        if !buf.is_empty() || result.is_err() {
            self.log(Direction::Rx, &buf, note);
        }
        result
    }

    // ---- convenience calls ------------------------------------------------

    pub fn read_coils(&mut self, slave: u8, start: u16, count: u16) -> Result<Vec<bool>, ModbusError> {
        self.read_bits(slave, Table::Coils, start, count)
    }

    pub fn read_discrete(&mut self, slave: u8, start: u16, count: u16) -> Result<Vec<bool>, ModbusError> {
        self.read_bits(slave, Table::DiscreteInputs, start, count)
    }

    pub fn read_holding(&mut self, slave: u8, start: u16, count: u16) -> Result<Vec<u16>, ModbusError> {
        self.read_regs(slave, Table::HoldingRegisters, start, count)
    }

    pub fn read_input(&mut self, slave: u8, start: u16, count: u16) -> Result<Vec<u16>, ModbusError> {
        self.read_regs(slave, Table::InputRegisters, start, count)
    }

    pub fn read_bits(&mut self, slave: u8, table: Table, start: u16, count: u16) -> Result<Vec<bool>, ModbusError> {
        match self.execute(slave, &Request::Read { table, start, count })? {
            Response::Bits(b) => Ok(b),
            _ => Err(ModbusError::InvalidRequest("not a bit table".into())),
        }
    }

    pub fn read_regs(&mut self, slave: u8, table: Table, start: u16, count: u16) -> Result<Vec<u16>, ModbusError> {
        match self.execute(slave, &Request::Read { table, start, count })? {
            Response::Registers(r) => Ok(r),
            _ => Err(ModbusError::InvalidRequest("not a register table".into())),
        }
    }

    pub fn write_coil(&mut self, slave: u8, addr: u16, on: bool) -> Result<(), ModbusError> {
        self.execute(slave, &Request::WriteCoil { addr, on }).map(|_| ())
    }

    pub fn write_register(&mut self, slave: u8, addr: u16, value: u16) -> Result<(), ModbusError> {
        self.execute(slave, &Request::WriteRegister { addr, value }).map(|_| ())
    }

    pub fn write_coils(&mut self, slave: u8, start: u16, values: &[bool]) -> Result<(), ModbusError> {
        self.execute(slave, &Request::WriteCoils { start, values: values.to_vec() }).map(|_| ())
    }

    pub fn write_registers(&mut self, slave: u8, start: u16, values: &[u16]) -> Result<(), ModbusError> {
        self.execute(slave, &Request::WriteRegisters { start, values: values.to_vec() }).map(|_| ())
    }
}
