//! TCP transport against a simulated bus, and the comms thread end to end.

use std::net::TcpListener;
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use square_test::boards::BoardType;
use square_test::comms::{Command, Comms, Event, Origin, Settings, Target};
use square_test::modbus::{Master, Request, Response, Table};
use square_test::sim::{SimBus, SimSlave, serve_tcp};
use square_test::transport::TcpTransport;

fn start_sim(slaves: Vec<SimSlave>) -> (String, Arc<Mutex<SimBus>>) {
    let listener = TcpListener::bind("127.0.0.1:0").unwrap();
    let addr = listener.local_addr().unwrap().to_string();
    let bus = Arc::new(Mutex::new(SimBus { slaves }));
    let b2 = bus.clone();
    std::thread::spawn(move || serve_tcp(listener, b2));
    (addr, bus)
}

#[test]
fn master_over_tcp() {
    let (addr, bus) = start_sim(vec![SimSlave::new(BoardType::Ui2, 4)]);
    let t = TcpTransport::connect(&addr, 19200, Duration::from_secs(2)).unwrap();
    let mut m = Master::new(Box::new(t)).with_timeout(Duration::from_millis(300));
    assert_eq!(m.read_input(4, 103, 1).unwrap(), vec![3]);
    m.write_registers(4, 10, &square_test::boards::ui2::pack_line("over tcp")).unwrap();
    assert_eq!(bus.lock().unwrap().slaves[0].bank.holding[10], u16::from_be_bytes(*b"ov"));
    m.write_coils(4, 0, &[true, false, true]).unwrap();
    assert_eq!(m.read_coils(4, 0, 3).unwrap(), vec![true, false, true]);
    // nobody at 5
    m.retries = 0;
    m.response_timeout = Duration::from_millis(50);
    assert!(m.read_input(5, 100, 4).is_err());
}

fn wait_for<F: FnMut(&Event) -> bool>(c: &Comms, mut f: F) -> Vec<Event> {
    let t = Instant::now();
    let mut seen = Vec::new();
    while t.elapsed() < Duration::from_secs(10) {
        while let Some(e) = c.try_recv() {
            let done = f(&e);
            seen.push(e);
            if done {
                return seen;
            }
        }
        std::thread::sleep(Duration::from_millis(5));
    }
    panic!("timed out waiting; saw {} events", seen.len());
}

#[test]
fn comms_thread_end_to_end() {
    let (addr, bus) = start_sim(vec![SimSlave::new(BoardType::Io16, 1), SimSlave::new(BoardType::Bat1, 3)]);
    let c = Comms::start(Box::new(|| {}));
    c.send(Command::Configure(Settings {
        timeout: Duration::from_millis(60),
        retries: 0,
        poll_period: Duration::from_millis(50),
        polling: true,
        capture_traffic: true,
    }));
    c.send(Command::Connect(Target::Tcp { host_port: addr, baud: 19200 }));
    wait_for(&c, |e| matches!(e, Event::Connected(_)));

    // scan
    c.send(Command::Scan { from: 1, to: 4 });
    let ev = wait_for(&c, |e| matches!(e, Event::ScanDone { .. }));
    let found: Vec<(u8, u16)> = ev
        .iter()
        .filter_map(|e| match e {
            Event::ScanFound(f) => Some((f.address, f.info.board_code)),
            _ => None,
        })
        .collect();
    assert_eq!(found, vec![(1, 1), (3, 5)]);
    assert!(ev.iter().any(|e| matches!(e, Event::Traffic(_))));

    // a user write and its reply
    c.send(Command::Request { origin: Origin::User(7), slave: 1, req: Request::WriteCoil { addr: 2, on: true } });
    wait_for(&c, |e| matches!(e, Event::Reply { origin: Origin::User(7), result: Ok(Response::WriteOk), .. }));
    assert!(bus.lock().unwrap().slaves[0].bank.coils[2]);

    // polling delivers replies tagged Poll
    c.send(Command::SetPoll(vec![(3, Request::Read { table: Table::InputRegisters, start: 0, count: 14 })]));
    wait_for(&c, |e| matches!(e, Event::Reply { origin: Origin::Poll, slave: 3, result: Ok(_), .. }));
    c.send(Command::SetPoll(vec![]));

    // self test
    c.send(Command::SelfTest { slave: 3, board: BoardType::Bat1 });
    let ev = wait_for(&c, |e| matches!(e, Event::SelfTestDone { .. }));
    let Some(Event::SelfTestDone { checks, .. }) = ev.last() else { unreachable!() };
    assert!(checks.iter().all(|c| c.passed), "{:?}", checks.iter().filter(|c| !c.passed).collect::<Vec<_>>());
    assert!(ev.iter().any(|e| matches!(e, Event::SelfTestStep { .. })));

    // baud change: the comms thread follows the board
    c.send(Command::Request {
        origin: Origin::User(8),
        slave: 1,
        req: Request::WriteRegister { addr: 101, value: 384 },
    });
    wait_for(&c, |e| matches!(e, Event::BaudChanged(38400)));
    assert_eq!(bus.lock().unwrap().slaves[0].baud, 38400);

    c.send(Command::Disconnect);
    wait_for(&c, |e| matches!(e, Event::Disconnected(None)));
}
