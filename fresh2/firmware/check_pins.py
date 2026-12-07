"""Pin check: fresh2's firmware (main.c) against its board file (build_fresh2.py).

Plain Python, no KiCad: the board file is read with `ast`, not run. Only its
plain pin tables (and the small loops that fill PICO_LEFT, U2's and J1's
nets) are evaluated, in an empty namespace.

  python fresh2/firmware/check_pins.py

Checks:
  1. Every `#define NAME <GP>  // <NET>` pin in main.c: the board puts NET on
     that GP's Pico pin.
  2. Every signal net on the Pico's header is used by the firmware.
  3. Each pin can do the job the firmware gives it on the RP2040 (SPI0, I2C0,
     PWM on every OUT pin, no two OUT pins on the same PWM channel); nothing
     on GP23-25 or GP29 (not on the header).
  4. The OUT-SINK bank: OUT_PINS[n-1] is OUTn's pin; the board's DRVn goes to
     ULN2803A U2 input n, whose output (pin 19 - n) is OUTn on J1 pin 2n + 3;
     U2's GND (9) and COM (10, V+) are right.
  5. The MCP3424 channel of S5V, SENSOR 1 / 2 and AUX matches U6's pins and
     the dividers.
  6. The SCL3300 (U7) gets SCK, MOSI, MISO and CSB on its own SCK, MOSI,
     MISO and CSB pins (datasheet pins 8, 7, 6, 5).
Exit code 0 when everything matches.
"""
import ast
import os
import re
import sys
import warnings

HERE = os.path.dirname(os.path.abspath(__file__))
BOARD = os.path.join(HERE, "..", "build_fresh2.py")
FW = os.path.join(HERE, "main.c")

# Raspberry Pi Pico header pin -> GPIO
PICO_GP = {1: 0, 2: 1, 4: 2, 5: 3, 6: 4, 7: 5, 9: 6, 10: 7, 11: 8, 12: 9, 14: 10, 15: 11,
           16: 12, 17: 13, 19: 14, 20: 15, 21: 16, 22: 17, 24: 18, 25: 19, 26: 20, 27: 21,
           29: 22, 31: 26, 32: 27, 34: 28}
POWER = {"GND", "3V3", "VSYS", "VBUS", "+5V", "AGND"}
# RP2040 functions (datasheet, GPIO function table)
SPI0 = {"SCK": {2, 6, 18, 22}, "TX": {3, 7, 19}, "RX": {0, 4, 16}}
I2C0 = {"SDA": {0, 4, 8, 12, 16, 20, 24, 28}, "SCL": {1, 5, 9, 13, 17, 21, 25, 29}}
# MCP3424 package pin -> channel (CHn+; CHn- is the next pin, to GND)
MCP3424_CH = {1: 1, 3: 2, 11: 3, 13: 4}
N_OUT = 8

problems = []


def bad(msg):
    problems.append(msg)
    print("  PROBLEM  " + msg)


def good(msg):
    print("  ok       " + msg)


def need(cond, msg):
    (good if cond else bad)(msg)


# ---- board file ---------------------------------------------------------------------
warnings.filterwarnings("ignore", category=SyntaxWarning)   # "\P" in the board file's docstring
tree = ast.parse(open(BOARD, encoding="utf-8").read())
TABLES = {"PICO_LEFT", "PICO_OUT", "PICO_RIGHT", "uln", "j1", "DIV_X", "DIV_SIG"}


def target_in_tables(t):
    """TABLE or TABLE[...] for one of TABLES."""
    if isinstance(t, ast.Subscript):
        t = t.value
    return isinstance(t, ast.Name) and t.id in TABLES


def touches_tables(node):
    """A top-level assignment to one of TABLES (or into it, j1["1"] = ...),
    or a for loop that only writes into them (PICO_LEFT[p] = f"DRV{n}")."""
    if isinstance(node, ast.Assign):
        return all(target_in_tables(t) for t in node.targets)
    if isinstance(node, ast.For):
        for st in node.body:
            if not isinstance(st, ast.Assign):
                return False
            if not all(isinstance(t, ast.Subscript) and target_in_tables(t) for t in st.targets):
                return False
        return True
    return False


ns = {"__builtins__": {"range": range, "str": str}}
exec(compile(ast.Module(body=[n for n in tree.body if touches_tables(n)], type_ignores=[]), BOARD, "exec"), ns)
parts = {}
for node in tree.body:
    if isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name) \
            and node.targets[0].id == "PARTS" and isinstance(node.value, ast.List):
        for el in node.value.elts:
            if isinstance(el, ast.Tuple) and isinstance(el.elts[0], ast.Constant):
                parts[el.elts[0].value] = el.elts


def part_nets(ref):
    v = parts[ref][5]
    return ns[v.id] if isinstance(v, ast.Name) else ast.literal_eval(v)


pico = {}
for side in ("PICO_LEFT", "PICO_RIGHT"):
    for pin, net in ns[side].items():
        pico[PICO_GP[pin]] = net
div_sig = ns["DIV_SIG"]

# ---- firmware -------------------------------------------------------------------------
src = open(FW, encoding="utf-8").read()
# the pin block: "// ---- pins" up to the blank line, "#define NAME GP  // NET"
block = src[src.index("// ---- pins"):]
block = block[:block.index("\n\n")]
fw_pins = {}
for m in re.finditer(r"^#define\s+(\w+)\s+(\d+)\s*//\s*(\w+)", block, re.M):
    fw_pins[m.group(1)] = (int(m.group(2)), m.group(3))
fw_num = {m.group(1): int(m.group(2)) for m in re.finditer(r"^#define\s+(\w+)\s+(\d+)\b", src, re.M)}
op = re.search(r"OUT_PINS\[N_OUT\]\s*=\s*\{([^}]*)\}", src)
out_pins = [x.strip() for x in op.group(1).replace("\n", " ").split(",")]
ch = {m.group(1): int(m.group(2)) for m in re.finditer(r"\b(CH_\w+)\s*=\s*(\d+)", src)}

print("1. firmware pins against the board's Pico nets")
for name, (gp, net) in sorted(fw_pins.items(), key=lambda x: x[1][0]):
    if pico.get(gp) == net:
        good(f"{name:10s} GP{gp:<2d} = {net}")
    else:
        bad(f"{name} is GP{gp}, which the board wires to {pico.get(gp)!r}, not {net!r}")

print("2. every signal net on the Pico header is used")
used = {gp for gp, _ in fw_pins.values()}
for gp, net in sorted(pico.items()):
    if net in POWER:
        continue
    if gp in used:
        good(f"GP{gp:<2d} {net}")
    else:
        bad(f"GP{gp} ({net}) is on the board but not in the firmware")

print("3. RP2040 functions")
need(fw_num["TILT_SCK"] in SPI0["SCK"], f"GP{fw_num['TILT_SCK']} can be SPI0 SCK")
need(fw_num["TILT_MOSI"] in SPI0["TX"], f"GP{fw_num['TILT_MOSI']} can be SPI0 TX (MOSI)")
need(fw_num["TILT_MISO"] in SPI0["RX"], f"GP{fw_num['TILT_MISO']} can be SPI0 RX (MISO)")
need("spi0" in src and "TILT_SPI spi0" in src, "the firmware uses spi0")
need(fw_num["I2C_SDA"] in I2C0["SDA"], f"GP{fw_num['I2C_SDA']} can be I2C0 SDA")
need(fw_num["I2C_SCL"] in I2C0["SCL"], f"GP{fw_num['I2C_SCL']} can be I2C0 SCL")
need("i2c0" in src, "the firmware uses i2c0")
pwm_ch = {}
for n in range(1, N_OUT + 1):
    gp = fw_num.get(f"OUT{n}_PIN")
    if gp is None:
        bad(f"OUT{n}_PIN not defined")
        continue
    pwm_ch.setdefault(((gp >> 1) & 7, "AB"[gp & 1]), []).append(n)
need(all(len(v) == 1 for v in pwm_ch.values()) and len(pwm_ch) == N_OUT,
     "OUT1-8 each on a PWM channel of its own: " +
     ", ".join(f"OUT{v[0]} {s}{c}" for (s, c), v in sorted(pwm_ch.items(), key=lambda x: x[1][0])))
need("GPIO_FUNC_PWM" in src and "pwm_set_gpio_level(OUT_PINS[i]" in src, "the firmware drives OUT_PINS by PWM")
need(not used & {23, 24, 25, 29}, "nothing on GP23-25 / GP29 (not on the Pico's header)")
need(len(used) == len(fw_pins), "no GPIO used twice")

print("4. OUT-SINK bank: Pico -> ULN2803A U2 -> J1")
uln = part_nets("U2")
j1 = part_nets("J1")
need(out_pins == [f"OUT{n}_PIN" for n in range(1, N_OUT + 1)], "OUT_PINS = OUT1_PIN .. OUT8_PIN, in order")
for n in range(1, N_OUT + 1):
    gp = fw_num.get(f"OUT{n}_PIN")
    drv = pico.get(gp)
    out_j1 = [p for p, net in j1.items() if net == f"OUT{n}"]
    need(drv == f"DRV{n}" and uln.get(str(n)) == drv and uln.get(str(19 - n)) == f"OUT{n}"
         and out_j1 == [str(2 * n + 3)],
         f"OUT{n}: GP{gp} = {drv} -> U2 pin {n} ({uln.get(str(n))}), out pin {19 - n} "
         f"({uln.get(str(19 - n))}) -> J1 pin {','.join(out_j1) or '?'}")
need(uln.get("9") == "GND" and uln.get("10") == "V+", "U2 pin 9 GND, pin 10 (COM, clamp diodes) = V+")
need(j1.get("1") == "V+" and j1.get("3") == "V+", "J1 pins 1 and 3 = V+ (the LEDs' supply)")

print("5. MCP3424 channels")
u6 = part_nets("U6")
ch_net = {}
for pin, chan in MCP3424_CH.items():
    ad = u6[str(pin)]
    ch_net[chan] = div_sig[int(ad[2:])]
need(u6["9"] == "GND" and u6["10"] == "GND" and "MCP_ADDR 0x68" in src, "Adr0 / Adr1 to GND: address 0x68")
for name, net in (("CH_S5V", "S5V"), ("CH_SIG1", "SIG1"), ("CH_SIG2", "SIG2"), ("CH_AUX", "SIG3")):
    chan = ch[name] + 1
    need(ch_net.get(chan) == net, f"{name} = CH{chan} -> {ch_net.get(chan)} (want {net})")

print("6. SCL3300 SPI pins")
u7 = part_nets("U7")
for pin, net in (("5", "CSB"), ("6", "MISO"), ("7", "MOSI"), ("8", "SCK")):
    need(u7[pin] == net, f"U7 pin {pin} = {u7[pin]} (datasheet: {net})")

print()
print("pin check:", "OK" if not problems else f"{len(problems)} PROBLEM(S)")
sys.exit(1 if problems else 0)
