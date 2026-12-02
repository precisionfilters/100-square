"""PC-side driver for the TC4 board (Raspberry Pi Pico firmware):
8 inputs, 8 outputs, 4 type-K thermocouples (RS485 Modbus on the board's other port).

    pip install pyserial

    from tc4 import IoBoard

    with IoBoard() as board:          # finds the board's COM port by itself
        board.out[1] = True           # OUT1 on
        if board.inp[2]:              # IN2 high?
            board.out[4] = True
        board.outputs = 0b101         # OUT1 + OUT3 on, the rest off
        print(board.temps)            # [23.25, 24.0, None, 81.5]  (None = fault)
        print(board.tc_faults)        # [None, None, 'OC', None]
        print(board.inputs)           # all 8 inputs as an int, bit 0 = IN1
        print(board.modbus)           # (address, baud, good frames, bad frames)
        board.all_off()

Channels are numbered like the connectors: outputs 1-8, inputs 1-8, TC1-4.  Every call talks to the board
straight away; there is no background thread.
"""
import time

import serial
from serial.tools import list_ports

PICO_VID = 0x2E8A           # Raspberry Pi
PRODUCT = "TC4"       # set in firmware/CMakeLists.txt


def find_port():
    """Return the COM port of the first IO16 board found."""
    ports = list(list_ports.comports())
    for p in ports:
        if p.vid == PICO_VID and PRODUCT in (p.product or p.description or ""):
            return p.device
    for p in ports:                         # fall back to any Pico serial port
        if p.vid == PICO_VID:
            return p.device
    raise IOError("IO16 board not found; is it plugged in?")


def _is_number(text):
    try:
        float(text)
        return True
    except ValueError:
        return False


class _Channels:
    def __init__(self, board, is_output, count):
        self._board = board
        self._is_output = is_output
        self._count = count

    def __len__(self):
        return self._count

    def _check(self, n):
        if not 1 <= n <= self._count:
            raise IndexError(f"channels are numbered 1-{self._count}")

    def __getitem__(self, n):
        self._check(n)
        value = self._board.outputs if self._is_output else self._board.inputs
        return bool(value >> (n - 1) & 1)

    def __setitem__(self, n, on):
        if not self._is_output:
            raise TypeError("inputs are read-only")
        self._check(n)
        self._board._command(f"S {n} {1 if on else 0}")
        bit = 1 << (n - 1)
        self._board._out = (self._board._out | bit) if on else (self._board._out & ~bit)

    def __iter__(self):
        value = self._board.outputs if self._is_output else self._board.inputs
        return (bool(value >> i & 1) for i in range(self._count))

    def __repr__(self):
        return " ".join(f"{n}:{int(v)}" for n, v in zip(range(1, self._count + 1), self))


class IoBoard:
    def __init__(self, port=None, timeout=1.0):
        self.ser = serial.Serial(port or find_port(), 115200, timeout=timeout)
        self.ser.reset_input_buffer()
        self._out = 0
        self._in = 0
        self.on_input_change = None     # optional callback(inputs_int), run by poll()
        self._pending_change = False
        self.out = _Channels(self, True, 8)
        self.inp = _Channels(self, False, 8)
        self.all_off()

    # --- low level -----------------------------------------------------
    def _handle_unsolicited(self, line):
        if line.startswith("I "):
            value = int(line[2:], 16)
            if value != self._in:
                self._in = value
                self._pending_change = True
            return True
        if line == "! WATCHDOG":
            self._out = 0
            return True
        return False

    def _readline(self):
        raw = self.ser.readline()
        if not raw:
            raise TimeoutError("no reply from the IO16 board")
        return raw.decode("ascii", "replace").strip()

    def _command(self, cmd, reply_prefix=None):
        """Send one command; return its reply line (handling events in between)."""
        self.ser.write((cmd + "\n").encode("ascii"))
        while True:
            line = self._readline()
            if not line:
                continue
            if reply_prefix and line.startswith(reply_prefix):
                return line
            if line.startswith("ERR"):
                raise ValueError(f"board rejected {cmd!r}: {line}")
            if reply_prefix is None and line == "OK":
                return line
            if not self._handle_unsolicited(line) and reply_prefix is None:
                return line                  # e.g. the version string

    # --- outputs -------------------------------------------------------
    @property
    def outputs(self):
        """All 8 outputs as an int, bit 0 = OUT1 (as last set)."""
        return self._out

    @outputs.setter
    def outputs(self, value):
        value &= 0xFF
        self._command(f"O {value:02X}")
        self._out = value

    def all_off(self):
        self.outputs = 0

    # --- inputs --------------------------------------------------------
    @property
    def inputs(self):
        """All 8 debounced inputs as an int, bit 0 = IN1 (read fresh)."""
        line = self._command("I?", reply_prefix="I ")
        self._in = int(line[2:], 16)
        return self._in

    # --- RS485 / Modbus settings ----------------------------------------
    @property
    def modbus(self):
        """(address, baud, good_frames, bad_crc_frames) of the RS485 port."""
        line = self._command("M?", reply_prefix="M ")
        a, b, ok, bad = (int(x) for x in line[2:].split())
        return a, b, ok, bad

    def set_modbus(self, address, baud=None):
        """Modbus address (1-247) and optionally baud rate (1200-115200),
        saved in the board's flash."""
        self._command(f"M {int(address)}" + (f" {int(baud)}" if baud else ""))

    # --- thermocouples ----------------------------------------------------
    def _tc_line(self, cmd):
        line = self._command(cmd, reply_prefix=cmd[0] + " ")
        return line[2:].split()

    @property
    def temps(self):
        """TC1-TC4 in deg C (0.25 C steps); None for a channel with a fault."""
        return [None if not _is_number(v) else float(v) for v in self._tc_line("T?")]

    @property
    def tc_faults(self):
        """Per channel: None if OK, else 'OC' (open), 'SCG'/'SCV' (shorted to
        GND/VCC) or 'ERR' (converter not answering)."""
        return [None if _is_number(v) else v for v in self._tc_line("T?")]

    @property
    def cold_junction(self):
        """Temperature of each MAX31855 (the cold junction), deg C."""
        return [None if not _is_number(v) else float(v) for v in self._tc_line("J?")]

    def poll(self):
        """Process any input-change events waiting; return the latest inputs.

        Cheap: doesn't send anything.  Call it in your main loop, or set
        board.on_input_change to a function to be called on each change.
        """
        while self.ser.in_waiting:
            self._handle_unsolicited(self._readline())
        if self._pending_change:
            self._pending_change = False
            if self.on_input_change:
                self.on_input_change(self._in)
        return self._in

    def wait_for_change(self, timeout=None):
        """Block until an input changes (or timeout seconds); return inputs."""
        start, before = time.monotonic(), self._in
        while timeout is None or time.monotonic() - start < timeout:
            if self.ser.in_waiting:
                if self.poll() != before:
                    return self._in
            else:
                time.sleep(0.005)
        return self._in

    # --- settings ------------------------------------------------------
    def watchdog(self, seconds):
        """Board turns all outputs off if it hears nothing for this long.

        0 disables it (the default).  With it on, call ping() (or any
        command) more often than the timeout.
        """
        self._command(f"W {int(seconds * 1000)}")

    def ping(self):
        self._command("P")

    def debounce(self, ms):
        self._command(f"D {int(ms)}")

    def version(self):
        return self._command("V?")

    # --- housekeeping --------------------------------------------------
    def close(self):
        try:
            self.all_off()
        finally:
            self.ser.close()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()


if __name__ == "__main__":
    # quick self-test: print inputs as they change, walk the outputs once
    with IoBoard() as b:
        print("connected:", b.version())
        print("inputs:   ", b.inp)
        print("modbus:    address %d, %d baud, %d good / %d bad frames" % b.modbus)
        print("thermo:   ", b.temps, "faults:", b.tc_faults, "board:", b.cold_junction)
        for n in range(1, 9):
            b.out[n] = True
            time.sleep(0.2)
            b.out[n] = False
        print("watching inputs, Ctrl+C to stop")
        b.on_input_change = lambda v: print(f"inputs:    {v:08b} (IN8..IN1)")
        try:
            while True:
                b.wait_for_change(1.0)
        except KeyboardInterrupt:
            pass
