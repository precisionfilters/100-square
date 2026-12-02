//! The comms thread: owns the transport and the [`Master`], runs requests,
//! scans, polling and self tests, and reports back over a channel so the GUI
//! never blocks on the bus.

use std::collections::VecDeque;
use std::sync::mpsc::{self, Receiver, RecvTimeoutError, Sender};
use std::thread::JoinHandle;
use std::time::{Duration, Instant};

use crate::boards::{self, BoardType, SharedInfo};
use crate::modbus::{Master, ModbusError, Request, Response, Stats, TrafficEntry};
use crate::selftest::{self, Check};
use crate::transport::{SerialTransport, TcpTransport, Transport};

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Target {
    Serial { port: String, baud: u32 },
    /// Raw RTU over TCP; `baud` sets the master's timing only.
    Tcp { host_port: String, baud: u32 },
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Settings {
    pub timeout: Duration,
    pub retries: u32,
    pub poll_period: Duration,
    pub polling: bool,
    pub capture_traffic: bool,
}

impl Default for Settings {
    fn default() -> Self {
        Settings {
            timeout: Master::DEFAULT_TIMEOUT,
            retries: 1,
            poll_period: Duration::from_millis(500),
            polling: true,
            capture_traffic: true,
        }
    }
}

/// Who asked for a request, so the reply can be routed.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Origin {
    Poll,
    /// A request from the UI; the number lets the caller match the reply.
    User(u64),
}

#[derive(Debug, Clone)]
pub enum Command {
    Connect(Target),
    Disconnect,
    Configure(Settings),
    /// Requests polled every `poll_period` (replaces the list).
    SetPoll(Vec<(u8, Request)>),
    Request { origin: Origin, slave: u8, req: Request },
    /// Read input 100-103 at each address in the range.
    Scan { from: u8, to: u8 },
    Cancel,
    SelfTest { slave: u8, board: BoardType },
    /// Change the master's own baud rate (after a board's baud changed).
    SetBaud(u32),
    ResetStats,
    Shutdown,
}

#[derive(Debug, Clone)]
pub struct Found {
    pub address: u8,
    pub info: SharedInfo,
}

#[derive(Debug, Clone)]
pub enum Event {
    Connected(String),
    ConnectFailed(String),
    Disconnected(Option<String>),
    Reply { origin: Origin, slave: u8, req: Request, result: Result<Response, ModbusError> },
    ScanProgress { address: u8, from: u8, to: u8 },
    ScanFound(Found),
    ScanDone { cancelled: bool },
    SelfTestStep { slave: u8, check: Check },
    SelfTestDone { slave: u8, checks: Vec<Check> },
    Traffic(Vec<TrafficEntry>),
    Stats(Stats),
    BaudChanged(u32),
}

pub struct Comms {
    tx: Sender<Command>,
    rx: Receiver<Event>,
    handle: Option<JoinHandle<()>>,
}

impl Comms {
    /// Start the comms thread. `notify` is called after events are queued
    /// (e.g. to wake the GUI).
    pub fn start(notify: Box<dyn Fn() + Send>) -> Self {
        let (tx, cmd_rx) = mpsc::channel();
        let (ev_tx, rx) = mpsc::channel();
        let handle = std::thread::Builder::new()
            .name("modbus comms".into())
            .spawn(move || Worker::new(cmd_rx, ev_tx, notify).run())
            .expect("spawn comms thread");
        Comms { tx, rx, handle: Some(handle) }
    }

    pub fn send(&self, c: Command) {
        let _ = self.tx.send(c);
    }

    pub fn try_recv(&self) -> Option<Event> {
        self.rx.try_recv().ok()
    }
}

impl Drop for Comms {
    fn drop(&mut self) {
        let _ = self.tx.send(Command::Shutdown);
        if let Some(h) = self.handle.take() {
            let _ = h.join();
        }
    }
}

struct Worker {
    cmd_rx: Receiver<Command>,
    ev_tx: Sender<Event>,
    notify: Box<dyn Fn() + Send>,
    master: Option<Master>,
    settings: Settings,
    poll: Vec<(u8, Request)>,
    last_poll: Option<Instant>,
    /// Commands that arrived while a long job (scan, self test) ran.
    backlog: VecDeque<Command>,
    last_stats: Stats,
    shutdown: bool,
}

impl Worker {
    fn new(cmd_rx: Receiver<Command>, ev_tx: Sender<Event>, notify: Box<dyn Fn() + Send>) -> Self {
        Worker {
            cmd_rx,
            ev_tx,
            notify,
            master: None,
            settings: Settings::default(),
            poll: Vec::new(),
            last_poll: None,
            backlog: VecDeque::new(),
            last_stats: Stats::default(),
            shutdown: false,
        }
    }

    fn emit(&self, e: Event) {
        let _ = self.ev_tx.send(e);
        (self.notify)();
    }

    fn run(mut self) {
        while !self.shutdown {
            let cmd = if let Some(c) = self.backlog.pop_front() {
                Some(c)
            } else {
                let wait = self.time_to_next_poll();
                match self.cmd_rx.recv_timeout(wait) {
                    Ok(c) => Some(c),
                    Err(RecvTimeoutError::Timeout) => None,
                    Err(RecvTimeoutError::Disconnected) => break,
                }
            };
            match cmd {
                Some(c) => self.handle(c),
                None => self.do_poll(),
            }
            self.flush_traffic();
        }
    }

    fn time_to_next_poll(&self) -> Duration {
        if self.master.is_none() || !self.settings.polling || self.poll.is_empty() {
            return Duration::from_millis(200);
        }
        match self.last_poll {
            None => Duration::ZERO,
            Some(t) => (t + self.settings.poll_period).saturating_duration_since(Instant::now()),
        }
    }

    fn apply_settings(&mut self) {
        if let Some(m) = self.master.as_mut() {
            m.response_timeout = self.settings.timeout;
            m.retries = self.settings.retries;
            m.set_capture(self.settings.capture_traffic);
        }
    }

    fn handle(&mut self, c: Command) {
        match c {
            Command::Connect(target) => {
                self.master = None;
                let t: Result<Box<dyn Transport>, String> = match &target {
                    Target::Serial { port, baud } => SerialTransport::open(port, *baud)
                        .map(|t| Box::new(t) as Box<dyn Transport>)
                        .map_err(|e| format!("{}: {}", port, e)),
                    Target::Tcp { host_port, baud } => {
                        TcpTransport::connect(host_port, *baud, Duration::from_secs(3))
                            .map(|t| Box::new(t) as Box<dyn Transport>)
                            .map_err(|e| format!("{}: {}", host_port, e))
                    }
                };
                match t {
                    Ok(t) => {
                        let m = Master::new(t);
                        let d = m.transport_description();
                        self.master = Some(m);
                        self.apply_settings();
                        self.last_poll = None;
                        self.emit(Event::Connected(d));
                    }
                    Err(e) => self.emit(Event::ConnectFailed(e)),
                }
            }
            Command::Disconnect => {
                if self.master.take().is_some() {
                    self.emit(Event::Disconnected(None));
                }
            }
            Command::Configure(s) => {
                self.settings = s;
                self.apply_settings();
            }
            Command::SetPoll(p) => {
                self.poll = p;
                self.last_poll = None;
            }
            Command::Request { origin, slave, req } => self.request(origin, slave, req),
            Command::Scan { from, to } => self.scan(from, to),
            Command::Cancel => {}
            Command::SelfTest { slave, board } => self.self_test(slave, board),
            Command::SetBaud(b) => {
                if let Some(m) = self.master.as_mut() {
                    match m.set_baud(b) {
                        Ok(()) => self.emit(Event::BaudChanged(b)),
                        Err(e) => {
                            let msg = e.to_string();
                            self.master = None;
                            self.emit(Event::Disconnected(Some(msg)));
                        }
                    }
                }
            }
            Command::ResetStats => {
                if let Some(m) = self.master.as_mut() {
                    m.reset_stats();
                }
                self.last_stats = Stats::default();
                self.emit(Event::Stats(Stats::default()));
            }
            Command::Shutdown => self.shutdown = true,
        }
    }

    /// Run one request; drops the connection on transport errors.
    fn exec(&mut self, slave: u8, req: &Request) -> Result<Response, ModbusError> {
        let Some(m) = self.master.as_mut() else {
            return Err(ModbusError::NotConnected);
        };
        let r = m.execute(slave, req);
        if let Err(ModbusError::Io(msg)) = &r {
            let msg = msg.clone();
            self.master = None;
            self.emit(Event::Disconnected(Some(msg)));
        }
        r
    }

    fn request(&mut self, origin: Origin, slave: u8, req: Request) {
        let result = self.exec(slave, &req);
        // A board switches its baud rate right after acknowledging holding 101:
        // follow it at once so the next frame goes out at the new rate.
        let new_baud = match (&req, &result) {
            (Request::WriteRegister { addr: boards::HOLD_BAUD, value }, Ok(_)) => boards::reg_to_baud(*value),
            (Request::WriteRegisters { start, values }, Ok(_))
                if *start <= boards::HOLD_BAUD && (*start as usize + values.len()) > boards::HOLD_BAUD as usize =>
            {
                boards::reg_to_baud(values[(boards::HOLD_BAUD - start) as usize])
            }
            _ => None,
        };
        self.emit(Event::Reply { origin, slave, req, result });
        if let Some(b) = new_baud
            && self.master.as_ref().is_some_and(|m| m.baud() != b)
        {
            self.handle(Command::SetBaud(b));
        }
    }

    fn do_poll(&mut self) {
        if self.master.is_none() || !self.settings.polling || self.poll.is_empty() {
            return;
        }
        self.last_poll = Some(Instant::now());
        let items = self.poll.clone();
        for (slave, req) in items {
            // user requests go first; anything else ends this poll round
            let mut stop = false;
            while let Ok(c) = self.cmd_rx.try_recv() {
                match c {
                    Command::Request { origin, slave, req } => self.request(origin, slave, req),
                    other => {
                        self.backlog.push_back(other);
                        stop = true;
                        break;
                    }
                }
            }
            if stop || self.master.is_none() {
                break;
            }
            self.request(Origin::Poll, slave, req);
            if self.master.is_none() {
                break;
            }
        }
    }

    /// Check for Cancel without losing other commands.
    fn cancelled(&mut self) -> bool {
        while let Ok(c) = self.cmd_rx.try_recv() {
            match c {
                Command::Cancel => return true,
                Command::Shutdown | Command::Disconnect => {
                    self.backlog.push_back(c);
                    return true;
                }
                other => self.backlog.push_back(other),
            }
        }
        false
    }

    fn scan(&mut self, from: u8, to: u8) {
        let (from, to) = (from.clamp(1, 247), to.clamp(1, 247));
        let mut cancelled = false;
        for a in from..=to {
            if self.cancelled() || self.master.is_none() {
                cancelled = true;
                break;
            }
            self.emit(Event::ScanProgress { address: a, from, to });
            let req = Request::Read {
                table: crate::modbus::Table::InputRegisters,
                start: boards::INPUT_SHARED,
                count: boards::INPUT_SHARED_COUNT,
            };
            match self.exec(a, &req) {
                Ok(Response::Registers(r)) => {
                    if let Some(info) = SharedInfo::decode(&r) {
                        self.emit(Event::ScanFound(Found { address: a, info }));
                    }
                }
                Ok(_) => {}
                Err(_) => {}
            }
            self.flush_traffic();
        }
        self.emit(Event::ScanDone { cancelled });
    }

    fn self_test(&mut self, slave: u8, board: BoardType) {
        let Some(mut m) = self.master.take() else {
            self.emit(Event::SelfTestDone {
                slave,
                checks: vec![Check { name: "Connect".into(), passed: false, detail: "not connected".into() }],
            });
            return;
        };
        let tx = self.ev_tx.clone();
        let checks = {
            let notify = &self.notify;
            let mut progress = |c: &Check| {
                let _ = tx.send(Event::SelfTestStep { slave, check: c.clone() });
                notify();
            };
            selftest::run(&mut m, slave, board, &mut progress)
        };
        self.master = Some(m);
        self.emit(Event::SelfTestDone { slave, checks });
    }

    fn flush_traffic(&mut self) {
        let Some(m) = self.master.as_mut() else { return };
        let t = m.take_traffic();
        let s = m.stats();
        if !t.is_empty() {
            self.emit(Event::Traffic(t));
        }
        if s != self.last_stats {
            self.last_stats = s;
            self.emit(Event::Stats(s));
        }
    }
}
