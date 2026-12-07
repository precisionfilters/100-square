"""Pin check: level16's firmware (main.c) against its board file (build_level16.py).

Plain Python, no KiCad: the board file is read with `ast`, not run.

  python level16/firmware/check_pins.py

Checks:
  1. Every `#define NAME <GP>  // <NET>` pin in main.c: the board puts NET on
     that GP's Pico pin.
  2. Every signal net on the Pico's header is used by the firmware.
  3. Each pin can do the job the firmware gives it on the RP2040 (ADC input =
     GP - 26); nothing on GP23-25 or GP29 (not on the header); no GPIO twice.
  4. The 74HC4051 channel of each probe (PROBE_MUX) matches the board's
     routing of probe n's PM net to the switch's Y input, U2 (MUX_PIN_U2,
     probes 1-8) and U3 (MUX_PIN, probes 9-16) apart; each switch's output
     goes to the ADC pin the firmware reads for that bank, and both switches'
     select lines are MS0-MS2.
Exit code 0 when everything matches.
"""
import ast
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
BOARD = os.path.join(HERE, "..", "build_level16.py")
FW = os.path.join(HERE, "main.c")

# Raspberry Pi Pico header pin -> GPIO
PICO_GP = {1: 0, 2: 1, 4: 2, 5: 3, 6: 4, 7: 5, 9: 6, 10: 7, 11: 8, 12: 9, 14: 10, 15: 11,
           16: 12, 17: 13, 19: 14, 20: 15, 21: 16, 22: 17, 24: 18, 25: 19, 26: 20, 27: 21,
           29: 22, 31: 26, 32: 27, 34: 28}
POWER = {"GND", "3V3", "VSYS", "VBUS", "+5V", "AGND"}
# 74HC4051 package pin -> Y input
HC4051_Y = {13: 0, 14: 1, 15: 2, 12: 3, 1: 4, 5: 5, 2: 6, 4: 7}

problems = []


def bad(msg):
    problems.append(msg)
    print("  PROBLEM  " + msg)


def good(msg):
    print("  ok       " + msg)


def need(cond, msg):
    (good if cond else bad)(msg)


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

pico = {}
for side in ("PICO_LEFT", "PICO_RIGHT"):
    for pin, net in top[side].items():
        pico[PICO_GP[pin]] = net
tables = {"MUX_PIN": {n: int(p) for n, p in top["MUX_PIN"].items()},
          "MUX_PIN_U2": {n: int(p) for n, p in top["MUX_PIN_U2"].items()}}

# which mux table each switch uses: from the PARTS call mux_nets(out, first[, table])
mux_of = {}
for ref in ("U2", "U3"):
    call = parts[ref][5]
    if not (isinstance(call, ast.Call) and getattr(call.func, "id", "") == "mux_nets"):
        bad(f"{ref}'s nets are not a mux_nets(...) call")
        continue
    args = list(call.args)
    for kw in call.keywords:      # mux_nets(z=..., first=..., mux_pin=...) works too
        idx = {"z": 0, "first": 1, "mux_pin": 2}[kw.arg]
        while len(args) <= idx:
            args.append(None)
        args[idx] = kw.value
    out = ast.literal_eval(args[0])
    first = ast.literal_eval(args[1])
    table = args[2].id if len(args) > 2 and args[2] is not None else "MUX_PIN"
    mux_of[ref] = {"out": out, "first": first, "table_name": table, "table": tables[table]}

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

print("1. firmware pins against the board's Pico nets")
for name, (gp, net) in sorted(fw_pins.items(), key=lambda x: x[1][0]):
    if pico.get(gp) == net:
        good(f"{name:10s} GP{gp:<2d} = {net}")
    else:
        bad(f"{name} is GP{gp}, which the board wires to {pico.get(gp)!r}, not {net!r}")
for name in ("MUX_S0", "MUX_S1", "MUX_S2", "RS485_DE", "RS485_RX", "RS485_TX", "AIN1_PIN", "AIN2_PIN",
             "DRIVE_PIN"):
    need(name in fw_pins, f"{name} is in the firmware's pin block")

print("2. every signal net on the Pico header is used")
used = [gp for gp, _ in fw_pins.values()]
for gp, net in sorted(pico.items()):
    if net in POWER:
        continue
    if gp in used:
        good(f"GP{gp:<2d} {net}")
    else:
        bad(f"GP{gp} ({net}) is on the board but not in the firmware")

print("3. RP2040 functions")
for pin, inp in (("AIN1_PIN", "AIN1_INPUT"), ("AIN2_PIN", "AIN2_INPUT")):
    need(26 <= fw_num[pin] <= 28 and fw_num[inp] == fw_num[pin] - 26,
         f"{pin} GP{fw_num[pin]} is ADC input {fw_num[inp]}")
need(not set(used) & {23, 24, 25, 29}, "nothing on GP23-25 / GP29 (not on the Pico's header)")
need(len(set(used)) == len(used), "no GPIO used twice")
need("mb_init(RS485_TX, RS485_RX, RS485_DE" in src, "RS485 pins passed to mb_init as TX, RX, DE")

print("4. 74HC4051 channel per probe")
need(len(probe_mux) == 16 and sorted(probe_mux[:8]) == list(range(8)) and sorted(probe_mux[8:]) == list(range(8)),
     "PROBE_MUX: 16 entries, each bank uses Y0-Y7 once")
for ref, want_out, want_first, want_table in (("U2", "AIN1", 1, "MUX_PIN_U2"), ("U3", "AIN2", 9, "MUX_PIN")):
    m = mux_of.get(ref)
    if not m:
        continue
    need(m["out"] == want_out and m["first"] == want_first and m["table_name"] == want_table,
         f"{ref} = mux_nets({m['out']!r}, {m['first']}, {m['table_name']}) "
         f"(want {want_out}, probes {want_first}-{want_first + 7}, {want_table})")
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
    need(bool(out_gp) and fw_num[pin_name] == out_gp[0], f"{pin_name} reads {ref}'s output")
mux_fn = next(n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name == "mux_nets")
nets_dict = next(n for n in mux_fn.body if isinstance(n, ast.Assign)).value
sel = {k.value: v.value for k, v in zip(nets_dict.keys, nets_dict.values) if isinstance(v, ast.Constant)}
need(sel.get("11") == "MS0" and sel.get("10") == "MS1" and sel.get("9") == "MS2" and sel.get("3") is None,
     "select lines S0-S2 (pins 11, 10, 9) = MS0-MS2 on both switches; pin 3 (Z) per switch (mux_nets)")

print()
print("pin check:", "OK" if not problems else f"{len(problems)} PROBLEM(S)")
sys.exit(1 if problems else 0)
