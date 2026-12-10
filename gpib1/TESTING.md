# GPIB1 power-up and test

Do the common steps in [../TESTING.md](../TESTING.md) C1-C3 first, with
gpib1's parts: **12 V on the tabs** (J5 +12 V, J50 GND), U2 / U3 out of
their sockets and the W5500-EVB-Pico2 off for C3. Circuits and firmware:
[DESIGN.md](DESIGN.md). One instrument on the bus at a time.

## Before power

- [ ] Optional: J1's contact mapping on the loose connector
      ([J1_pin_check.pdf](J1_pin_check.pdf)).
- [ ] U2 (SN75160B) and U3 (SN75161B) the right way round in their
      sockets (notch to the pin-1 mark on the silk); they are not the same
      chip, check the markings.
- [ ] JP1 (shield to GND) open to start.

## Power

- [ ] 12 V, limit 300 mA, everything fitted: note the idle current
      (expect well under 200 mA).
- [ ] D3 12V lights. U4 output (+5V) 4.9-5.1 V.
- [ ] VSYS (module pin 39) with 12 V in and no USB: about 4.45-4.8 V
      (5 V less D2). 3V3 3.25-3.35 V.
- [ ] USB alone, no 12 V: +5V back-fed through U3's inputs reads a few
      hundred mV at most (the console's `status` shows it).

## Firmware

- [ ] Hold BOOTSEL on the module, plug in USB: a drive appears. Copy
      `firmware/build/gpib1.uf2` (`bash tools/build_firmware.sh gpib1`).
- [ ] The PC sees a USB serial port named GPIB1. In a terminal: `help`,
      then `status`: Ethernet ok, +5V about 5.0 V, no instrument.
- [ ] Set the network: `ip a.b.c.d`, `mask ...`, `gw ...`, `save`.
      `status` shows link up with a cable in; the PC pings the address.
- [ ] STATUS LED: fast blink with no Ethernet cable, slow blink with the
      cable but no instrument.
- [ ] `telnet <ip> 5024`: greeting, `SCPI> ` prompt. `*IDN?` prints
      `!ERR -241,...` (no instrument). `!IDN?` answers the bridge's identity.
- [ ] Unplug 12 V with USB in: TX and RX take turns flashing, `> *IDN?` on
      the console gives `!ERR -240,... no 5 V`. 12 V back: they stop.

Raw port from the PC (what the test code does):

```powershell
python -c "import socket;s=socket.create_connection(('192.168.1.200',5025));s.sendall(b'*IDN?\n');print(s.recv(300))"
```

## With an instrument (34465A, 33220A, 8904A, one at a time)

Leave each instrument at whatever address it has: the bridge finds it.

- [ ] Plug in the GPIB cable, instrument on: within 5 s STATUS stays on and
      `!DEV?` (or the telnet greeting) shows its address, kind and `*IDN?`.
- [ ] **34465A:** `*IDN?`; `CONF:VOLT:DC 10`; `READ?` gives a reading;
      `SYST:ERR?` gives `+0,"No error"`. `VOLT:DC:NPLC 100` then `READ?`
      (about 2 s). `FORM REAL,64;:READ?` comes back as a `#` block with
      the binary inside, whole (then `FORM ASC`). `!STB?` and `!SRQ?` answer.
- [ ] **33220A:** `FREQ 1234` then `FREQ?`; `DISP:TEXT "HI?"` shows on its
      display and the bridge doesn't wait for a reply; `DISP:TEXT:CLE`.
- [ ] **8904A:** found as HP-IB (no `*IDN?`, no `ID?`; its error light from
      those is expected, `!CLR` clears it). Its own commands go through
      (set a frequency and see it on the panel); a command that makes it
      send something, then `!READ`. `!LOC` puts it back to local.
- [ ] Switch the instrument off: the next command gives `!ERR -240,...`
      and STATUS blinks; on again, the next command finds it.
- [ ] Change the instrument's address on its front panel: found again.
- [ ] A query it never answers gives `!ERR -365,...` after the timeout
      (`!TMO 1000` makes that quick).
- [ ] TX / RX flash on traffic.
- [ ] JP1 closed and open: no difference to any of the above (it's for
      noise, if there is any).

## 3458A

The translator's 3458A side was written without the manual or the meter
(DESIGN.md, "Firmware"); `!RAW` shows what the meter really says.

- [ ] Found as `3458A`; the front panel keeps reading until the first
      command, then holds (TARM HOLD).
- [ ] `*IDN?` gives `HEWLETT-PACKARD,3458A,0,<rev>`; `SYST:ERR?` gives
      `+0,"No error"` (the `*IDN?` the bridge asked first has been read out).
- [ ] `CONF:VOLT:DC 10`; `READ?`; `SAMP:COUN 5;:READ?` (five, comma
      separated); `MEAS:RES?`; `MEAS:VOLT:AC?`; `CONF?`.
- [ ] `FUNC "RES"` then `FUNC?` gives `"RES"`: checks the bridge's table of
      `FUNC?` numbers (`!RAW FUNC?` shows the raw answer).
- [ ] `!RAW ERRSTR?` after a bad `!RAW XYZ`: the format the bridge expects
      is `<n>,"<text>"`; `SYST:ERR?` then shows it as `+<n>,"<text>"`.
- [ ] `TRIG:SOUR BUS;:INIT`, `*TRG`, `FETC?`: one reading (RMEM's output
      format and TARM SGL with TRIG HOLD).
- [ ] `SAMP:COUN 3;:INIT` then `FETC?`: three readings from memory.
- [ ] `VOLT:NPLC 1000` with `timeout` raised to 60000: `READ?` waits and
      answers. Telnet stays connected.
- [ ] `ABOR` stops a long reading.
- [ ] `!LOC`: the front panel runs again; the next command takes it back.
