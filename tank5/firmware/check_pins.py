"""Pin check: tank5's firmware (main.c) against its board file (build_tank5.py).

Plain Python, no KiCad: the board file is read with `ast`, not run.

  python tank5/firmware/check_pins.py

Checks:
  1. Every `#define NAME <GP>  // <NET>` pin in main.c: the board puts NET on
     that GP's Pico pin.
  2. Every signal net on the Pico's header is used by the firmware.
  3. Each pin can do the job the firmware gives it on the RP2040 (SPI0, I2C0,
     ADC input = GP - 26); nothing on GP23-25 or GP29 (not on the header).
  4. The 74HC4051 channel of each probe (PROBE_MUX) matches the board's
     routing of probe n's PM net to the switch's Y input, U2 and U3 apart.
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

HERE = os.path.dirname(os.path.abspath(__file__))
BOARD = os.path.join(HERE, "..", "build_tank5.py")
FW = os.path.join(HERE, "main.c")

# Raspberry Pi Pico header pin -> GPIO
PICO_GP = {1: 0, 2: 1, 4: 2, 5: 3, 6: 4, 7: 5, 9: 6, 10: 7, 11: 8, 12: 9, 14: 10, 15: 11,
           16: 12, 17: 13, 19: 14, 20: 15, 21: 16, 22: 17, 24: 18, 25: 19, 26: 20, 27: 21,
           29: 22, 31: 26, 32: 27, 34: 28}
POWER = {"GND", "3V3", "VSYS", "VBUS", "+5V", "AGND"}
# RP2040 functions (datasheet, GPIO function table)
SPI0 = {"SCK": {2, 6, 18, 22}, "TX": {3, 7, 19}, "RX": {0, 4, 16}}
I2C0 = {"SDA": {0, 4, 8, 12, 16, 20, 24, 28}, "SCL": {1, 5, 9, 13, 17, 21, 25, 29}}
# 74HC4051 package pin -> Y input
HC4051_Y = {13: 0, 14: 1, 15: 2, 12: 3, 1: 4, 5: 5, 2: 6, 4: 7}
# MCP3424 package pin -> channel (CHn+; CHn- is the next pin, to GND)
MCP3424_CH = {1: 1, 3: 2, 11: 3, 13: 4}

problems = []


def bad(msg):
    problems.append(msg)
    print("  PROBLEM  " + msg)


def good(msg):
    print("  ok       " + msg)


# ---- board file ---------------------------------------------------------------------
tree = ast.parse(open(BOARD, encoding="utf-8").read())
top = {}
parts = {}
for node in tree.body:
    if isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name):
        name = node.targets[0].id
        try:
            top[name] = ast.literal_eval(node.value)
        except ValueError:
            pass
        if name == "PARTS" and isinstance(node.value, ast.List):
            for el in node.value.elts:
                if isinstance(el, ast.Tuple) and isinstance(el.elts[0], ast.Constant):
                    parts[el.elts[0].value] = el.elts


def part_nets(ref):
    return ast.literal_eval(parts[ref][5])


pico = {}
for side in ("PICO_LEFT", "PICO_RIGHT"):
    for pin, net in top[side].items():
        pico[PICO_GP[pin]] = net
mux_u2 = {n: int(p) for n, p in top["MUX_PIN_U2"].items()}
mux_u3 = {n: int(p) for n, p in top["MUX_PIN"].items()}
div_sig = top["DIV_SIG"]

# which mux table each switch uses: from the PARTS call mux_nets(out, first, table)
mux_of = {}
for ref in ("U2", "U3"):
    call = parts[ref][5]
    args = [ast.literal_eval(a) if isinstance(a, ast.Constant) else a.id for a in call.args]
    mux_of[ref] = {"out": args[0], "first": args[1],
                   "table": mux_u2 if len(args) > 2 and args[2] == "MUX_PIN_U2" else mux_u3}

# ---- firmware -------------------------------------------------------------------------
src = open(FW, encoding="utf-8").read()
# the pin block: "// ---- pins" up to the blank line, "#define NAME GP  // NET"
block = src[src.index("// ---- pins"):]
block = block[:block.index("\n\n")]
fw_pins = {}
for m in re.finditer(r"^#define\s+(\w+)\s+(\d+)\s*//\s*(\w+)", block, re.M):
    if not m.group(1).endswith("_INPUT"):
        fw_pins[m.group(1)] = (int(m.group(2)), m.group(3))
fw_num = {m.group(1): int(m.group(2)) for m in re.finditer(r"^#define\s+(\w+)\s+(\d+)\b", src, re.M)}
pm = re.search(r"PROBE_MUX\[N_PROBES\]\s*=\s*\{([^}]*)\}", src)
probe_mux = [int(x) for x in pm.group(1).replace("\n", " ").split(",")]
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


def need(cond, msg):
    (good if cond else bad)(msg)


need(fw_num["TILT_SCK"] in SPI0["SCK"], f"GP{fw_num['TILT_SCK']} can be SPI0 SCK")
need(fw_num["TILT_MOSI"] in SPI0["TX"], f"GP{fw_num['TILT_MOSI']} can be SPI0 TX (MOSI)")
need(fw_num["TILT_MISO"] in SPI0["RX"], f"GP{fw_num['TILT_MISO']} can be SPI0 RX (MISO)")
need("spi0" in src and "TILT_SPI spi0" in src, "the firmware uses spi0")
need(fw_num["I2C_SDA"] in I2C0["SDA"], f"GP{fw_num['I2C_SDA']} can be I2C0 SDA")
need(fw_num["I2C_SCL"] in I2C0["SCL"], f"GP{fw_num['I2C_SCL']} can be I2C0 SCL")
need("i2c0" in src, "the firmware uses i2c0")
for pin, inp in (("AIN1_PIN", "AIN1_INPUT"), ("AIN2_PIN", "AIN2_INPUT")):
    need(26 <= fw_num[pin] <= 28 and fw_num[inp] == fw_num[pin] - 26,
         f"{pin} GP{fw_num[pin]} is ADC input {fw_num[inp]}")
need(not used & {23, 24, 25, 29}, "nothing on GP23-25 / GP29 (not on the Pico's header)")
need(len(used) == len(fw_pins), "no GPIO used twice")

print("4. 74HC4051 channel per probe")
for ref in ("U2", "U3"):
    m = mux_of[ref]
    out_gp = [gp for gp, net in pico.items() if net == m["out"]]
    want = [HC4051_Y[m["table"][n]] for n in range(1, 9)]
    first = m["first"]
    got = probe_mux[first - 1:first + 7]
    label = f"{ref} ({m['out']} on GP{out_gp[0] if out_gp else '?'}), probes {first}-{first + 7}"
    if got == want:
        good(f"{label}: Y{' Y'.join(map(str, want))}")
    else:
        bad(f"{label}: firmware {got}, board {want}")
    pin_name = "AIN1_PIN" if m["out"] == "AIN1" else "AIN2_PIN"
    need(out_gp and fw_num[pin_name] == out_gp[0], f"{pin_name} reads {ref}'s output")
mux_fn = next(n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name == "mux_nets")
nets_dict = next(n for n in mux_fn.body if isinstance(n, ast.Assign)).value
sel = {k.value: v.value for k, v in zip(nets_dict.keys, nets_dict.values) if isinstance(v, ast.Constant)}
need(sel["11"] == "MS0" and sel["10"] == "MS1" and sel["9"] == "MS2",
     "select lines S0-S2 (pins 11, 10, 9) = MS0-MS2 on both switches (mux_nets)")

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
