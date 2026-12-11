"""One-page KiCad schematic for a 100-square board, generated from its PCB.

    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" ..\\lib\\make_schematic.py <board>.kicad_pcb "<title>" <rev> [centre=<ref>]

Reads every footprint, its value and the net on each pad from the board, picks
the matching symbol from KiCad's own libraries (or draws a plain box for parts
the libraries don't have), places the symbols in groups on the smallest sheet
that holds them all, and puts a net label on every connected pin (pins with the
same label are connected) and a no-connect flag on every unused pin.  Writes
<board>.kicad_sch next to the board.  Because it is built from the board, the
schematic and the PCB always agree; check with
    kicad-cli sch export netlist / kicad-cli sch erc
"""
import math
import os
import re
import sys
import uuid as uuidlib

import pcbnew

SYMDIR = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "KiCad", "10.0",
                      "share", "kicad", "symbols")

# ---------------------------------------------------------------- S-expressions


def parse_sexpr(text):
    tok = re.compile(r'\(|\)|"(?:[^"\\]|\\.)*"|[^\s()]+')
    stack = [[]]
    for m in tok.finditer(text):
        t = m.group(0)
        if t == "(":
            stack.append([])
        elif t == ")":
            done = stack.pop()
            stack[-1].append(done)
        else:
            stack[-1].append(t)
    return stack[0]


def dump(x, ind=0):
    if not isinstance(x, list):
        return x
    if all(not isinstance(e, list) for e in x):
        return "(" + " ".join(x) + ")"
    out = "(" + " ".join(e for e in x if not isinstance(e, list) and x.index(e) == 0)
    head = []
    rest = []
    for e in x:
        (rest if isinstance(e, list) or rest else head).append(e)
    out = "(" + " ".join(head)
    for e in rest:
        out += "\n" + "\t" * (ind + 1) + dump(e, ind + 1)
    return out + "\n" + "\t" * ind + ")"


def q(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def unq(s):
    return s[1:-1].replace('\\"', '"').replace("\\\\", "\\") if s.startswith('"') else s


def find(node, key):
    return [e for e in node if isinstance(e, list) and e and e[0] == key]


def uid():
    return str(uuidlib.uuid4())


# ---------------------------------------------------------------- symbol library

_libcache = {}


def lib_symbol(libname, name):
    """Return a flattened symbol definition named 'lib:name' (extends resolved)."""
    if libname not in _libcache:
        txt = open(os.path.join(SYMDIR, libname + ".kicad_sym"), encoding="utf-8").read()
        root = parse_sexpr(txt)[0]
        _libcache[libname] = {unq(s[1]): s for s in find(root, "symbol")}
    syms = _libcache[libname]
    s = syms[name]
    ext = find(s, "extends")
    if ext:
        parent = lib_symbol(libname, unq(ext[0][1]))
        pname = unq(parent[1]).split(":", 1)[1]
        props = {unq(p[1]): p for p in find(s, "property")}
        new = [parent[0], q(f"{libname}:{name}")]
        for e in parent[2:]:
            if isinstance(e, list) and e[0] == "property" and unq(e[1]) in props:
                new.append(props.pop(unq(e[1])))
            elif isinstance(e, list) and e[0] == "symbol":
                sub = list(e)
                sub[1] = q(unq(e[1]).replace(pname, name, 1))
                new.append(sub)
            else:
                new.append(e)
        new[2:2] = []
        for p in props.values():
            new.append(p)
        return new
    out = list(s)
    out[1] = q(f"{libname}:{name}")
    return out


def sym_pins(sdef):
    """[(number, name, x, y, angle, unit, electrical_type)] of a flattened symbol."""
    pins = []
    for sub in find(sdef, "symbol"):
        m = re.match(r".*_(\d+)_(\d+)$", unq(sub[1]))
        unit = int(m.group(1)) if m else 1
        for p in find(sub, "pin"):
            at = find(p, "at")[0]
            num = unq(find(p, "number")[0][1])
            nm = unq(find(p, "name")[0][1])
            pins.append((num, nm, float(at[1]), float(at[2]), float(at[3]) if len(at) > 3 else 0.0, unit, p[1]))
    return pins


def sym_bbox(sdef):
    xs, ys = [], []
    for sub in find(sdef, "symbol"):
        for g in sub[2:]:
            if not isinstance(g, list):
                continue
            if g[0] == "rectangle":
                for k in ("start", "end"):
                    v = find(g, k)[0]
                    xs.append(float(v[1])); ys.append(float(v[2]))
            elif g[0] in ("polyline", "bezier"):
                for xy in find(find(g, "pts")[0], "xy"):
                    xs.append(float(xy[1])); ys.append(float(xy[2]))
            elif g[0] == "circle":
                c = find(g, "center")[0]; r = float(find(g, "radius")[0][1])
                xs += [float(c[1]) - r, float(c[1]) + r]; ys += [float(c[2]) - r, float(c[2]) + r]
            elif g[0] == "pin":
                at = find(g, "at")[0]
                xs.append(float(at[1])); ys.append(float(at[2]))
    return min(xs), min(ys), max(xs), max(ys)


def box_symbol(name, pads):
    """A plain rectangle with one pin per pad (left: first half, right: rest)."""
    pads = sorted(pads, key=lambda p: (len(p), p))
    n = len(pads)
    left = pads[: (n + 1) // 2]
    right = pads[(n + 1) // 2:]
    rows = max(len(left), len(right))
    h = rows * 2.54
    top = round(h / 2 / 2.54) * 2.54
    w = 7.62
    body = ["symbol", q(f"{name}_0_1"),
            ["rectangle", ["start", str(-w), str(top + 1.27)], ["end", str(w), str(top - h - 1.27 + 2.54)],
             ["stroke", ["width", "0.254"], ["type", "default"]], ["fill", ["type", "background"]]]]
    pins = ["symbol", q(f"{name}_1_1")]
    for side, lst in ((-1, left), (1, right)):
        for i, num in enumerate(lst):
            x = side * (w + 2.54)
            y = top - i * 2.54
            ang = "0" if side < 0 else "180"
            pins.append(["pin", "passive", "line", ["at", f"{x:.2f}", f"{y:.2f}", ang], ["length", "2.54"],
                         ["name", '"~"', ["effects", ["font", ["size", "1.27", "1.27"]]]],
                         ["number", q(num), ["effects", ["font", ["size", "1.27", "1.27"]]]]])
    return ["symbol", q(f"100square:{name}"),
            ["pin_names", ["offset", "1.016"]], ["exclude_from_sim", "no"], ["in_bom", "yes"], ["on_board", "yes"],
            ["property", '"Reference"', '"U"', ["at", "0", f"{top + 3.81:.2f}", "0"], ["effects", ["font", ["size", "1.27", "1.27"]]]],
            ["property", '"Value"', q(name), ["at", "0", f"{top - h - 1.27:.2f}", "0"], ["effects", ["font", ["size", "1.27", "1.27"]]]],
            ["property", '"Footprint"', '""', ["at", "0", "0", "0"], ["hide", "yes"], ["effects", ["font", ["size", "1.27", "1.27"]]]],
            ["property", '"Datasheet"', '""', ["at", "0", "0", "0"], ["hide", "yes"], ["effects", ["font", ["size", "1.27", "1.27"]]]],
            ["property", '"Description"', '""', ["at", "0", "0", "0"], ["hide", "yes"], ["effects", ["font", ["size", "1.27", "1.27"]]]],
            body, pins, ["embedded_fonts", "no"]]


# ---------------------------------------------------------------- part -> symbol


def pick_symbol(ref, value, fpname):
    v, f = value.upper(), fpname
    if "RaspberryPi_Pico" in f:
        return "MCU_Module", "RaspberryPi_Pico"
    if "SN75160" in v:
        return "Interface", "SN75160BN"
    if "IEEE488" in f:                      # GPIB: contacts 1-12 / 13-24, shell = MP
        return "Connector_Generic_MountingPin", "Conn_02x12_Top_Bottom_MountingPin"
    if "BarrelJack" in f:                   # 1 centre, 2 sleeve, 3 switch
        return "Connector", "Barrel_Jack_Switch"
    if "ULN2803" in v:
        return "Transistor_Array", "ULN2803A"
    if "MCP23017" in v:
        return "Interface_Expansion", "MCP23017x-x-SP"
    if "74AHCT541" in v:
        return "74xx", "74AHCT541"
    if "74HC4051" in v:
        return "74xx", "74HC4051"
    if "3485" in v or "THVD24" in v or v == "RS485MOD":
        # MAX3485 and SP3485 share the pinout and KiCad's parent symbol; the
        # library's MAX3485 entry has an empty footprint field, which trips
        # ERC's lib_symbol_mismatch once flattened, so draw it with SP3485CP's
        # (the Value field keeps the part's own name). The Pico boards' U4 is
        # the socket for the RS485 module (RS485MOD): same pinout, so the
        # same symbol
        return "Interface_UART", "SP3485CP"
    if "MAX31855" in v:
        return "Sensor_Temperature", "MAX31855KASA"
    if "MCP3421" in v:
        return "Analog_ADC", "MCP3421A0T-ECH"
    if "MCP3208" in v:
        return "Analog_ADC", "MCP3208"
    if "MCP73831-2" in v:                    # SOT-23-5: 1 STAT, 2 VSS, 3 VBAT, 4 VDD, 5 PROG
        return "Battery_Management", "MCP73831-2-OT"
    if "DMG2305" in v:                       # P-MOSFET, SOT-23: 1 G, 2 S, 3 D
        return "Transistor_FET", "Q_PMOS_GSD"
    if "NHD-0420H1Z" in v:
        return "Display_Character", "NHD-0420H1Z"
    if "18650" in f:                         # cell holder: 1 = +, 2 = -
        return "Device", "Battery_Cell"
    if "SW_PUSH" in f:
        return "Switch", "SW_Push"
    if "SW_Slide_SPDT" in f:                 # 2 = common
        return "Switch", "SW_SPDT"
    if "INA228" in v:
        return "Sensor_Energy", "INA228"
    if v.startswith("P6KE"):              # unidirectional TVS: pad 1 = K, 2 = A
        return "Device", "D_TVS"
    if "AMC3330" in v:
        return "Isolator_Analog", "AMC3330"
    if v.startswith("LM4040-2.5"):          # TO-92 (pins 1 NC, 2 K, 3 A)
        return "Reference_Voltage", "LM4040LP-2.5"
    if "Jack_3.5mm" in f:
        return "Connector_Audio", "AudioJack3"
    if v.startswith("R-78E5.0-0.5"):
        return "Converter_DCDC", "R-78E5.0-0.5"
    if v.startswith("R-78E"):
        return "Converter_DCDC", "R-78E5.0-1.0"
    if "7805" in v:
        return "Regulator_Linear", "L7805"
    for d in ("1N4001", "1N5819", "1N5822", "1N4148"):
        if d in v:
            return "Diode", d
    if v.startswith("SB5") or v.startswith("SR5"):    # 5 A Schottky, DO-201AD: 1 = K
        return "Device", "D_Schottky"
    if v in ("3V3",) or "ZENER" in v or v.startswith("BZX"):
        return "Device", "D_Zener"
    if "BAT85" in v:
        return "Diode", "BAT85"
    if "BC337" in v:
        return "Transistor_BJT", "BC337"
    if "BC327" in v:
        return "Transistor_BJT", "BC327"
    if "LM338" in v or "LM317" in v:          # TO-220: 1 ADJ, 2 OUT, 3 IN
        return "Regulator_Linear", "LM317_TO-220"
    if "TL431" in v:                          # TO-92: 1 REF, 2 A, 3 K
        return "Reference_Voltage", "TL431LP"
    if v.startswith(("BT151", "BT152")):                 # SCR, TO-220: 1 K, 2 A, 3 G
        return "Device", "Q_SCR_KAG"
    if "LED" in f:
        return "Device", "LED"
    if "R_Array_SIP9" in f:
        return "Device", "R_Network08"
    if "DIP-16" in f and ("X8" in v or "ISOLATED" in v):
        return "Device", "R_Pack08"
    if "Potentiometer" in f:
        return "Device", "R_Potentiometer_Trim"
    if f.startswith("R_Axial") or f.startswith("R_Bare_Metal"):
        return "Device", "R"
    if v.startswith("MF-R"):               # Bourns radial PTCs (on a disc-capacitor outline)
        return "Device", "Polyfuse"
    if f.startswith("C_Disc") or f.startswith("CP_Radial"):
        return "Device", "C"
    if "IDC-Header_2x10" in f:
        return "Connector_Generic", "Conn_02x10_Odd_Even"
    if "PinHeader_2x02" in f:
        return "Connector_Generic", "Conn_02x02_Odd_Even"
    if ("WAGO" in f and "Bridged" in f) or "QuickFit" in f:   # one circuit, one pin
        return "Connector_Generic", "Conn_01x01"
    m = re.search(r"1x(\d+)", f)
    if m and ("PinHeader" in f or "JST" in f or "WAGO" in f):
        return "Connector_Generic", f"Conn_01x{int(m.group(1)):02d}"
    if "FuseHolder" in f or "Fuseholder" in f:
        return "Device", "Fuse"
    if "TerminalBlock" in f and "1x02" in f:
        return "Connector", "Screw_Terminal_01x02"
    if "MountingHole" in f:
        return None
    return "box", fpname


# ---------------------------------------------------------------- build


POWER = {"GND", "3V3", "+5V", "V+", "VSYS", "+12V"}
G = 1.27                                      # schematic connection grid, mm
STUB = 2.54                                   # wire from a power pin to its power symbol


def geometry(p, rot, mirror=False, vflip=False):
    """Pins (num, x, y, outward_dir) and body box of part p placed with
    rotation rot (0 or 90), optionally mirrored left-right, relative to the
    symbol origin, schematic y down.
    outward_dir: 'L', 'R', 'U' or 'D' = the side the pin sticks out to."""
    def tf(x, y):
        sx, sy = x, -y
        for _ in range((rot // 90) % 4):          # each step: 90 degrees counter-clockwise
            sx, sy = sy, -sx
        if mirror:
            sx = -sx
        if vflip:
            sy = -sy
        return sx, sy
    pins = []
    for num, nm, x, y, a, u, *_t in p["pins"]:
        sx, sy = tf(x, y)
        a = (int(a) + rot) % 360
        # lib angle = direction from the pin end towards the body
        out = {0: "L", 180: "R", 90: "D", 270: "U"}[a]
        if mirror:
            out = {"L": "R", "R": "L"}.get(out, out)
        if vflip:
            out = {"U": "D", "D": "U"}.get(out, out)
        pins.append((num, sx, sy, out))
    x0, y0, x1, y1 = sym_bbox(p["sdef"])
    cs = [tf(x, y) for x, y in ((x0, y0), (x0, y1), (x1, y0), (x1, y1))]
    bx0, bx1 = min(c[0] for c in cs), max(c[0] for c in cs)
    by0, by1 = min(c[1] for c in cs), max(c[1] for c in cs)
    return pins, (bx0, by0, bx1, by1)


def set_geometry(p):
    p["gpins"], p["body"] = geometry(p, p["rot"], p["mirror"], p.get("vflip", False))
    # room around the body: pins stick out; power pins get a stub + symbol
    bx0, by0, bx1, by1 = p["body"]
    mx = {"L": 0.0, "R": 0.0, "U": 0.0, "D": 0.0}
    for num, sx, sy, out in p["gpins"]:
        net = p["pads"].get(num, "")
        extra = 6.35 if net in POWER else 2.54
        if out == "L":
            mx["L"] = max(mx["L"], bx0 - sx + extra)
        elif out == "R":
            mx["R"] = max(mx["R"], sx - bx1 + extra)
        elif out == "U":
            mx["U"] = max(mx["U"], by0 - sy + extra)
        else:
            mx["D"] = max(mx["D"], sy - by1 + extra)
    p["box"] = (bx0 - mx["L"] - 1.27, by0 - mx["U"] - 2.54, bx1 + mx["R"] + 1.27, by1 + mx["D"] + 2.54)


FPDIR = os.path.join(os.path.dirname(SYMDIR), "footprints")
SERIES = os.path.dirname(os.path.abspath(__file__))
FP_LIBS = {}
for _lib in os.listdir(FPDIR):
    if _lib.endswith(".pretty"):
        for _f in os.listdir(os.path.join(FPDIR, _lib)):
            FP_LIBS.setdefault(_f[:-10], _lib[:-7])
for _f in os.listdir(os.path.join(SERIES, "rv_series.pretty")):
    FP_LIBS[_f[:-10]] = "rv_series"


def write_lib_tables(board_dir, box_syms):
    """Project library tables (the series footprints and box symbols in ../lib)
    and the shared symbol library with this board's box symbols merged in."""
    open(os.path.join(board_dir, "fp-lib-table"), "w", encoding="utf-8").write(
        '(fp_lib_table\n  (version 7)\n  (lib (name "rv_series")(type "KiCad")'
        '(uri "${KIPRJMOD}/../lib/rv_series.pretty")(options "")(descr "100-square series footprints"))\n)\n')
    open(os.path.join(board_dir, "sym-lib-table"), "w", encoding="utf-8").write(
        '(sym_lib_table\n  (version 7)\n  (lib (name "100square")(type "KiCad")'
        '(uri "${KIPRJMOD}/../lib/100square.kicad_sym")(options "")(descr "100-square series symbols"))\n)\n')
    path = os.path.join(SERIES, "100square.kicad_sym")
    have = {}
    if os.path.exists(path):
        root = parse_sexpr(open(path, encoding="utf-8").read())[0]
        have = {unq(x[1]): x for x in find(root, "symbol")}
    for sd in box_syms:
        x = list(sd)
        x[1] = q(unq(sd[1]).split(":", 1)[1])
        have[unq(x[1])] = x
    out = ["kicad_symbol_lib", ["version", "20241209"], ["generator", '"make_schematic"']]
    out += [have[k] for k in sorted(have)]
    open(path, "w", encoding="utf-8").write(dump(out) + "\n")


def main():
    pcb_path, title, rev = sys.argv[1], sys.argv[2], sys.argv[3]
    # optional "centre=<ref>": draw the flow from that part (boards with no
    # Pico, e.g. a pass-through whose input connector should sit on the left)
    want_centre = next((a.split("=", 1)[1] for a in sys.argv[4:] if a.startswith("centre=")), None)
    board = pcbnew.LoadBoard(pcb_path)
    base = os.path.splitext(pcb_path)[0]
    project = os.path.basename(base)
    parts = []
    for fp in board.GetFootprints():
        ref = fp.GetReference()
        val = fp.GetValue()
        fpname = fp.GetFPID().GetLibItemName().wx_str()
        lib = fp.GetFPID().GetLibNickname().wx_str()
        pads = {}
        for pd in fp.Pads():
            if pd.GetNumber():
                pads.setdefault(pd.GetNumber(), pd.GetNetname() or "")
        pick = pick_symbol(ref, val, fpname)
        if pick is None:
            continue
        lib = lib or FP_LIBS.get(fpname, "")
        parts.append(dict(ref=ref, val=val, fp=f"{lib}:{fpname}" if lib else fpname, pads=pads, pick=pick))

    libsyms = {}
    for p in parts:
        lib, name = p["pick"]
        key = f"{lib}:{name}"
        if key not in libsyms:
            if lib == "box":
                safe = re.sub(r"[^A-Za-z0-9_]", "_", name)
                libsyms[key] = box_symbol(safe, sorted(p["pads"]))
            else:
                libsyms[key] = lib_symbol(lib, name)
        p["sdef"] = libsyms[key]
        p["key"] = unq(libsyms[key][1])
        p["pins"] = [pp for pp in sym_pins(p["sdef"]) if pp[5] in (0, 1)]
        spins = {pp[0] for pp in p["pins"]}
        missing = [n for n, net in p["pads"].items() if net and n not in spins]
        if missing:
            raise SystemExit(f"{p['ref']} ({p['key']}): pads {missing} have nets but no symbol pin")
        vertical2 = len(p["pins"]) == 2 and all(int(pp[4]) % 180 == 90 for pp in p["pins"])
        p["rot"] = 90 if vertical2 else 0
        p["mirror"] = False
        set_geometry(p)

    byref = {p["ref"]: p for p in parts}

    def refnum(r):
        m = re.match(r"([A-Za-z]+)(\d+)", r)
        return (m.group(1), int(m.group(2))) if m else (r, 0)

    # ---- signal graph (power nets left out: they get power symbols)
    netpins = {}
    for p in parts:
        for num, net in p["pads"].items():
            if net and net not in POWER:
                netpins.setdefault(net, []).append((p["ref"], num))
    adj = {p["ref"]: {} for p in parts}
    for net, pl in netpins.items():
        refs = sorted({r for r, n in pl})
        for a in refs:
            for b in refs:
                if a != b:
                    adj[a].setdefault(b, []).append(net)

    # ---- layering: the MCU in the middle, columns outwards to the left/right
    centre = next((p for p in parts if "Pico" in p["key"]), None) or \
        max(parts, key=lambda p: len(adj[p["ref"]]))
    if want_centre:
        centre = byref[want_centre]
        # a connector anchoring the flow faces right, so the signals run
        # left to right away from it
        if all(out == "L" for num, sx, sy, out in centre["gpins"]):
            centre["mirror"] = True
            set_geometry(centre)
    col = {centre["ref"]: 0}
    gp = {num: (sx, sy, out) for num, sx, sy, out in centre["gpins"]}
    queue = []
    for nb, nets in sorted(adj[centre["ref"]].items(), key=lambda kv: refnum(kv[0])):
        sides = []
        for net in nets:
            for r, n in netpins[net]:
                if r == centre["ref"]:
                    sides.append(-1 if gp[n][2] == "L" else 1)
        col[nb] = -1 if sum(sides) < 0 else 1
        queue.append(nb)
    while queue:
        cur = queue.pop(0)
        for nb in sorted(adj[cur], key=refnum):
            if nb not in col:
                col[nb] = col[cur] + (1 if col[cur] > 0 else -1)
                queue.append(nb)
    # parts not tied to the MCU by a signal (e.g. the 12 V -> 5 V supply):
    # their own little flow, drawn in a band above the main one
    rest = [p for p in parts if p["ref"] not in col]
    band = {}
    for p in sorted(rest, key=lambda p: (0 if p["ref"].startswith("J") else 1, refnum(p["ref"]))):
        if p["ref"] in band:
            continue
        band[p["ref"]] = 0
        q2 = [p["ref"]]
        while q2:
            cur = q2.pop(0)
            for nb in sorted(adj[cur], key=refnum):
                if nb not in band and nb not in col:
                    band[nb] = band[cur] + 1
                    q2.append(nb)

    for p in parts:
        c = col.get(p["ref"])
        if c is None or c == 0:
            continue
        if p["rot"] == 0 and len(p["pins"]) > 2:
            p["mirror"] = c < 0                   # inputs of left-side parts face the MCU
            set_geometry(p)
        elif len(p["pins"]) == 2:
            # turn a two-pin part so the end that leads towards the MCU faces it
            want = "R" if c < 0 else "L"
            inner = None
            for num, sx, sy, out in p["gpins"]:
                net = p["pads"].get(num, "")
                if net in netpins and any(abs(col.get(r, 99)) < abs(c) for r, n in netpins[net]):
                    inner = num
                    break
            if inner is None:
                continue
            for rot in (p["rot"], (p["rot"] + 180) % 360):
                p["rot"] = rot
                set_geometry(p)
                if any(num == inner and out == want for num, sx, sy, out in p["gpins"]):
                    break

    # ---- order inside each column by where their wires go, then place
    def pin_abs(p, num):
        for n, sx, sy, out in p["gpins"]:
            if n == num:
                return p["at"][0] + sx, p["at"][1] + sy, out
        return None

    def colw(ps):
        return max(p["box"][2] - p["box"][0] for p in ps)

    cols = {}
    for r, c in col.items():
        cols.setdefault(c, []).append(byref[r])
    # gap between columns: wide enough for the wires that run in it
    def gap(c_inner, c_outer):
        inner = {p["ref"] for p in cols.get(c_inner, [])}
        outer = {p["ref"] for p in cols.get(c_outer, [])}
        n = len({net for r in outer for nb, nets in adj[r].items() if nb in inner for net in nets})
        return 10.16 + 1.27 * n

    # x of each column (left edge of its widest box), the centre column at 0
    xs = {0: 0.0}
    for c in sorted(k for k in cols if k > 0):
        xs[c] = xs[c - 1] + colw(cols[c - 1]) + gap(c - 1, c)
    for c in sorted((k for k in cols if k < 0), reverse=True):
        xs[c] = xs[c + 1] - gap(c + 1, c) - colw(cols[c])

    centre["at"] = (0.0, 0.0)
    placed = {centre["ref"]}
    cbox = centre["box"]
    centre["at"] = (-cbox[0], -cbox[1])

    def place_column(c):
        ps = cols[c]
        inner = c - 1 if c > 0 else c + 1

        def target(p):
            ys = []
            for nb, nets in adj[p["ref"]].items():
                if nb in placed and col.get(nb) == inner:
                    q_ = byref[nb]
                    for net in nets:
                        for r, n in netpins[net]:
                            if r == nb:
                                a = pin_abs(q_, n)
                                if a:
                                    ys.append(a[1])
            return sum(ys) / len(ys) if ys else 1e9
        ps.sort(key=lambda p: (target(p), refnum(p["ref"])))
        y = -1e9
        tfloor = -1e9          # bottom of the previous part's value text
        for p in ps:
            # flip a chip upside down when its wired pins run opposite to the
            # pins they connect to (saves a bundle of crossing wires)
            if len(p["pins"]) > 2:
                pairs = []
                for num, sx, sy, out in p["gpins"]:
                    net = p["pads"].get(num, "")
                    for r, n in netpins.get(net, []):
                        if r != p["ref"] and r in placed and col.get(r) == inner:
                            a = pin_abs(byref[r], n)
                            if a:
                                pairs.append((sy, a[1]))
                if len(pairs) >= 2:
                    ma = sum(a for a, b in pairs) / len(pairs)
                    mb = sum(b for a, b in pairs) / len(pairs)
                    if sum((a - ma) * (b - mb) for a, b in pairs) < 0:
                        p["vflip"] = True
                        set_geometry(p)
            bx0, by0, bx1, by1 = p["box"]
            t = target(p)
            # align the part's first pin that joins the inner column with its target
            off = 0.0
            for num, sx, sy, out in p["gpins"]:
                net = p["pads"].get(num, "")
                if net in netpins and any(col.get(r) == inner for r, n in netpins[net]):
                    off = sy
                    break
            want = (t - off) if t < 1e8 else y - by0
            top = max(want + by0, y)
            oy = top - by0
            # the reference sits 1.27 above the body and the value 2.54 below
            # it (text 1.27 tall): keep this reference clear of the value above
            oy = max(oy, tfloor - p["body"][1] + 1.27 + 0.64 + 0.25)
            # on the centre part's 2.54 grid (rounding down never closes a
            # gap), so the final snap of every part to the grid keeps the gaps
            c0 = centre["at"][1]
            oy = c0 + math.ceil((oy - c0) / 2.54 - 1e-6) * 2.54
            ox = xs[c] - bx0 if c > 0 else xs[c] + colw(ps) - bx1
            p["at"] = (ox, oy)
            y = oy + by1 + 1.27
            tfloor = oy + p["body"][3] + 2.54 + 0.64
            placed.add(p["ref"])

    for c in sorted(cols, key=lambda k: (abs(k), k)):
        if c != 0:
            place_column(c)
    # the supply band above everything, left to right
    if band:
        miny = min(p["at"][1] + p["box"][1] for p in parts if p["ref"] in col)
        minx = min(p["at"][0] + p["box"][0] for p in parts if p["ref"] in col)
        maxx = max(p["at"][0] + p["box"][2] for p in parts if p["ref"] in col)
        # each little circuit is a left-to-right chain; circuits side by side,
        # wrapping into more rows (upwards) when the band gets too wide
        comps, seen = [], set()
        for r in sorted(band, key=lambda r: (0 if r.startswith("J") else 1, refnum(r))):
            if r in seen:
                continue
            comp, todo = [], [r]
            while todo:
                cur = todo.pop(0)
                if cur in seen:
                    continue
                seen.add(cur)
                comp.append(byref[cur])
                todo += [nb for nb in sorted(adj[cur], key=refnum) if nb in band and nb not in seen]
            comps.append(comp)
        # a two-pin part in a chain turns so the pin wired to an earlier part
        # of the chain faces left (the chain reads left to right)
        for comp in comps:
            before = set()
            for p in comp:
                if len(p["pins"]) == 2 and before:
                    inner = None
                    for num, sx, sy, out in p["gpins"]:
                        net = p["pads"].get(num, "")
                        if net in netpins and any(r in before for r, n in netpins[net]):
                            inner = num
                            break
                    if inner is not None:
                        for rot in (p["rot"], (p["rot"] + 180) % 360):
                            p["rot"] = rot
                            set_geometry(p)
                            if any(num == inner and out == "L" for num, sx, sy, out in p["gpins"]):
                                break
                before.add(p["ref"])

        def bw(p):                 # width a part needs: its box, or its labels if wider
            text = 1.35 * max(len(p["ref"]), len(p["val"]))   # KiCad 1.27 mm text, with spacing
            return max(p["box"][2] - p["box"][0], p["body"][0] - p["box"][0] + text)

        rows_, cur, w = [], [], 0.0
        for comp in comps:
            cw = sum(bw(p) for p in comp) + 3.81 * len(comp) + 7.62
            if cur and w + cw > maxx - minx:
                rows_.append(cur)
                cur, w = [], 0.0
            cur.append(comp)
            w += cw
        if cur:
            rows_.append(cur)
        y_bottom = miny - 7.62
        for row in rows_:
            h = max(p["box"][3] - p["box"][1] for comp in row for p in comp)
            x = minx
            for comp in row:
                for p in comp:
                    p["at"] = (x - p["box"][0], y_bottom - h - p["box"][1])
                    x += bw(p) + 3.81
                x += 7.62
            y_bottom -= h + 5.08

    # ---- page: shift onto the sheet, smallest size that holds it
    M = 15.24
    x0 = min(p["at"][0] + p["box"][0] for p in parts)
    y0 = min(p["at"][1] + p["box"][1] for p in parts)
    x1 = max(p["at"][0] + p["box"][2] for p in parts)
    y1 = max(p["at"][1] + p["box"][3] for p in parts)
    W_, H_ = x1 - x0, y1 - y0
    sheets = [("A4", 297, 210), ("A3", 420, 297), ("A2", 594, 420), ("A1", 841, 594), ("A0", 1189, 841)]
    TB_W = 115.0           # title block (bottom right) width, with a little room
    beside = False
    for paper, PW, PH in sheets:
        if W_ + 2 * M <= PW and H_ + 2 * M + 40 <= PH:
            break
        # a narrow drawing can use the full height, kept left of the title block
        if W_ + 2 * M + TB_W <= PW and H_ + 2 * M + 5.08 <= PH:
            beside = True
            break
    else:
        raise SystemExit("does not fit on A0")
    # centred on the sheet, or in the space left of the title block
    dx = M - x0 + ((PW - 2 * M - W_ - (TB_W if beside else 0)) / 2)
    dy = M + 5.08 - y0
    for p in parts:
        # round halves the same way every time (plain round() goes either way
        # on floating-point noise, which can close a gap between two parts)
        p["at"] = (math.floor((p["at"][0] + dx) / 2.54 + 0.5 + 1e-3) * 2.54,
                   math.floor((p["at"][1] + dy) / 2.54 + 0.5 + 1e-3) * 2.54)

    # ---- routing grid
    NX, NY = int(PW / G) + 1, int(PH / G) + 1
    FREE = 0
    node = [[FREE] * NX for _ in range(NY)]      # net id owning the cell outright (pins, bends, ends)
    hor = [[FREE] * NX for _ in range(NY)]       # net id running through horizontally
    ver = [[FREE] * NX for _ in range(NY)]       # ... vertically
    BLOCK = -1
    nets = sorted({n for p in parts for n in p["pads"].values() if n})
    nid = {n: i + 1 for i, n in enumerate(nets)}

    def cell(x, y):
        return int(round(x / G)), int(round(y / G))

    # symbol bodies are walls
    owner = {}
    for p in parts:
        bx0, by0, bx1, by1 = p["body"]
        X, Y = p["at"]
        i0, j0 = cell(X + bx0, Y + by0)
        i1, j1 = cell(X + bx1, Y + by1)
        for j in range(max(j0, 0), min(j1 + 1, NY)):
            for i in range(max(i0, 0), min(i1 + 1, NX)):
                node[j][i] = BLOCK
                owner[(i, j)] = p["ref"]
    # ...but a part's drawing never blocks its own pins' way out
    for p in parts:
        X, Y = p["at"]
        for num, sx, sy, out in p["gpins"]:
            i, j = cell(X + sx, Y + sy)
            di, dj = {"L": (-1, 0), "R": (1, 0), "U": (0, -1), "D": (0, 1)}[out]
            for k in range(1, 5):
                c = (i + k * di, j + k * dj)
                if owner.get(c) == p["ref"] and 0 <= c[0] < NX and 0 <= c[1] < NY:
                    node[c[1]][c[0]] = FREE
                    del owner[c]
    wires, juncs, powers, labels, ncs = [], [], [], [], []
    pin_cells = {}
    for p in parts:
        X, Y = p["at"]
        for num, sx, sy, out in p["gpins"]:
            i, j = cell(X + sx, Y + sy)
            net = p["pads"].get(num, "")
            node[j][i] = nid[net] if net else BLOCK
            pin_cells[(p["ref"], num)] = (i, j, out)
            # the pin line itself, from the end to the body, is a wall
            di, dj = {"L": (1, 0), "R": (-1, 0), "U": (0, 1), "D": (0, -1)}[out]
            k = 1
            while 0 <= i + k * di < NX and 0 <= j + k * dj < NY and node[j + k * dj][i + k * di] != BLOCK and k < 6:
                if node[j + k * dj][i + k * di] == FREE:
                    node[j + k * dj][i + k * di] = BLOCK
                k += 1
            if not net:
                ncs.append((i, j))
            elif net in POWER:
                di, dj = {"L": (-1, 0), "R": (1, 0), "U": (0, -1), "D": (0, 1)}[out]
                n2 = int(STUB / G)
                ei, ej = i + n2 * di, j + n2 * dj
                for k in range(1, n2 + 1):
                    node[j + k * dj][i + k * di] = nid[net]
                wires.append(((i, j), (ei, ej)))
                powers.append((net, ei, ej, out, p["ref"]))
                # the symbol continues outwards from the stub: keep that strip clear
                for k in range(0, 4):
                    for w in (-1, 0, 1):
                        ii = ei + k * di + (w if dj else 0)
                        jj = ej + k * dj + (w if di else 0)
                        if 0 <= jj < NY and 0 <= ii < NX and node[jj][ii] == FREE:
                            node[jj][ii] = BLOCK

    import heapq

    def route(netname, srcs, tree):
        """A* from any src cell to any cell already in tree (same net)."""
        me = nid[netname]
        DIRS = ((1, 0), (-1, 0), (0, 1), (0, -1))
        tx = [c[0] for c in tree]
        ty = [c[1] for c in tree]
        txm, tym = sum(tx) / len(tx), sum(ty) / len(ty)

        def h(i, j):
            return min(abs(i - a) + abs(j - b) for a, b in tree) if len(tree) < 40 else abs(i - txm) + abs(j - tym)
        start = []
        for (i, j, out) in srcs:
            d = {"L": 1, "R": 0, "U": 3, "D": 2}[out]
            start.append((h(i, j), 0.0, i, j, d))
        heapq.heapify(start)
        best = {}
        prev = {}
        for f, g, i, j, d in start:
            best[(i, j, d)] = 0.0
            prev[(i, j, d)] = None
        while start:
            f, g, i, j, d = heapq.heappop(start)
            if g > best.get((i, j, d), 1e18):
                continue
            if (i, j) in tree and prev[(i, j, d)] is not None:
                path = []
                k = (i, j, d)
                while k is not None:
                    path.append(k)
                    k = prev[k]
                return path[::-1]
            for nd, (di, dj) in enumerate(DIRS):
                if nd != d and prev[(i, j, d)] is None:
                    continue                  # leave a pin straight out
                ni, nj = i + di, j + dj
                if not (0 <= ni < NX and 0 <= nj < NY):
                    continue
                o = node[nj][ni]
                if o == BLOCK or (o != FREE and o != me):
                    continue
                along = hor if di else ver
                across = ver if di else hor
                if along[nj][ni] not in (FREE, me):
                    continue
                cost = 1.0
                if across[nj][ni] not in (FREE, me):
                    # crossing another net: straight through only
                    if (ni, nj) in tree:
                        continue
                    cost += 3.0
                if nd != d:
                    # a bend needs the cell to itself
                    if node[j][i] not in (FREE, me) or hor[j][i] not in (FREE, me) or ver[j][i] not in (FREE, me):
                        continue
                    cost += 4.0
                ng = g + cost
                k2 = (ni, nj, nd)
                if ng < best.get(k2, 1e18):
                    best[k2] = ng
                    prev[k2] = (i, j, d)
                    heapq.heappush(start, (ng + h(ni, nj), ng, ni, nj, nd))
        return None

    def commit(netname, path, tree):
        me = nid[netname]
        cells = [(i, j) for i, j, d in path]
        for a, b in zip(cells, cells[1:]):
            if a[1] == b[1]:
                hor[a[1]][a[0]] = hor[b[1]][b[0]] = me
            else:
                ver[a[1]][a[0]] = ver[b[1]][b[0]] = me
        # corners and both ends own their cell
        pts = [cells[0]]
        for a, b, c in zip(cells, cells[1:], cells[2:]):
            if (b[0] - a[0], b[1] - a[1]) != (c[0] - b[0], c[1] - b[1]):
                pts.append(b)
        pts.append(cells[-1])
        for c in pts:
            node[c[1]][c[0]] = me
        end = cells[-1]
        if end not in tree_nodes[netname]:          # landed on the middle of a wire
            juncs.append(end)
        tree_nodes[netname].add(end)
        for a, b in zip(pts, pts[1:]):
            wires.append((a, b))
        for c in cells:
            tree.add(c)

    # route every net; if some can't get through, start again with those
    # first (they get the open channels), keeping the best attempt
    base_state = ([row[:] for row in node], [row[:] for row in hor], [row[:] for row in ver], len(wires), len(juncs))
    order = sorted((n for n in netpins if len(netpins[n]) > 1),
                   key=lambda n: (len(netpins[n]), n))
    best = None
    for attempt in range(5):
        node = [row[:] for row in base_state[0]]
        hor = [row[:] for row in base_state[1]]
        ver = [row[:] for row in base_state[2]]
        del wires[base_state[3]:]
        del juncs[base_state[4]:]
        tree_nodes = {}
        failed = []
        for netname in order:
            pins = sorted(netpins[netname], key=lambda rn: pin_cells[rn][0])
            first = pin_cells[pins[0]]
            tree = {(first[0], first[1])}
            tree_nodes[netname] = {(first[0], first[1])}
            for rn in pins[1:]:
                i, j, out = pin_cells[rn]
                if (i, j) in tree:
                    continue
                path = route(netname, [(i, j, out)], tree)
                if path is None:
                    failed.append((netname, rn))
                    continue
                tree_nodes[netname].add((i, j))
                commit(netname, path, tree)
        if best is None or len(failed) < len(best[0]):
            best = (failed, list(wires), list(juncs))
        if not failed:
            break
        fset = list(dict.fromkeys(n for n, rn in failed))
        order = fset + [n for n in order if n not in fset]
    failed, wires_b, juncs_b = best
    wires[:] = wires_b
    juncs[:] = juncs_b
    # anything the router could not reach: a label at each pin of that net
    fail_nets = sorted({n for n, rn in failed})
    for n in fail_nets:
        for rn in netpins[n]:
            i, j, out = pin_cells[rn]
            labels.append((n, i, j, out))
    for net, pl in netpins.items():
        if len(pl) == 1:                                   # single-pin net (test point etc.)
            i, j, out = pin_cells[pl[0]]
            labels.append((net, i, j, out))

    # ---- write
    sch_uuid = uid()
    pw_gnd = lib_symbol("power", "GND")
    pw_sup = lib_symbol("power", "+5V")
    out = ["kicad_sch", ["version", "20250114"], ["generator", '"eeschema"'], ["generator_version", '"9.0"'],
           ["uuid", q(sch_uuid)], ["paper", q(paper)],
           ["title_block", ["title", q(title)], ["date", q(__import__("datetime").date.today().isoformat())],
            ["rev", q(rev)], ["company", '"100-square"'],
            ["comment", "1", q(f"Generated from {project}.kicad_pcb by lib/make_schematic.py - edit the board script, not this file")],
            ["comment", "2", q("Signals flow left to right" + (" through the Pico" if "Pico" in centre["key"] else ""))]],
           ["lib_symbols"] + list(libsyms.values()) + [pw_gnd, pw_sup, lib_symbol("power", "PWR_FLAG")]]

    def eff(just=None, hide=False):
        e = ["effects", ["font", ["size", "1.27", "1.27"]]] + ([["justify"] + just] if just else [])
        return e

    def fmt(v):
        return f"{v:.2f}"
    for p in parts:
        X, Y = p["at"]
        bx0, by0, bx1, by1 = p["body"]
        # KiCad turns field text with the symbol: store a quarter turn on
        # turned symbols so the reference and value always read horizontally
        fa = "90" if p["rot"] in (90, 270) else "0"
        props = [
            ["property", '"Reference"', q(p["ref"]), ["at", fmt(X + bx0), fmt(Y + by0 - 1.27), fa], eff(["left"])],
            ["property", '"Value"', q(p["val"]), ["at", fmt(X + bx0), fmt(Y + by1 + 2.54), fa], eff(["left"])],
            ["property", '"Footprint"', q(p["fp"]), ["at", fmt(X), fmt(Y), "0"], ["hide", "yes"], eff()],
            ["property", '"Datasheet"', '""', ["at", fmt(X), fmt(Y), "0"], ["hide", "yes"], eff()],
            ["property", '"Description"', '""', ["at", fmt(X), fmt(Y), "0"], ["hide", "yes"], eff()],
        ]
        vf = p.get("vflip", False)
        if p["mirror"] and vf:                    # both mirrors = a half turn
            rot_s, mir = str((p["rot"] + 180) % 360), []
        else:
            rot_s, mir = str(p["rot"]), ([["mirror", "y"]] if p["mirror"] else [["mirror", "x"]] if vf else [])
        inst = ["symbol", ["lib_id", q(p["key"])], ["at", fmt(X), fmt(Y), rot_s]] + mir + [["unit", "1"],
                ["exclude_from_sim", "no"], ["in_bom", "yes"], ["on_board", "yes"], ["dnp", "no"],
                ["uuid", q(uid())]] + props
        for num in sorted({pp[0] for pp in p["pins"]}, key=lambda n: (len(n), n)):
            inst.append(["pin", q(num), ["uuid", q(uid())]])
        inst.append(["instances", ["project", q(project), ["path", q("/" + sch_uuid), ["reference", q(p["ref"])], ["unit", "1"]]]])
        out.append(inst)
    npw = 0
    for net, i, j, o, _ref in powers:
        npw += 1
        lid = "power:GND" if net == "GND" else "power:+5V"
        # GND bars and supply arrows point away from the pin
        rot = ({"D": 0, "U": 180, "L": 270, "R": 90} if net == "GND" else {"U": 0, "D": 180, "L": 90, "R": 270})[o]
        dvx, dvy = {"L": (-1, 0), "R": (1, 0), "U": (0, -1), "D": (0, 1)}[o]
        vx = i * G + dvx * (5.08 if dvx else 0)
        vy = j * G + dvy * 4.6 + (-1.27 if dvx else 0)
        out.append(["symbol", ["lib_id", q(lid)], ["at", fmt(i * G), fmt(j * G), str(rot)], ["unit", "1"],
                    ["exclude_from_sim", "no"], ["in_bom", "yes"], ["on_board", "yes"], ["dnp", "no"],
                    ["uuid", q(uid())],
                    ["property", '"Reference"', q(f"#PWR{npw:03d}"), ["at", fmt(i * G), fmt(j * G), "0"], ["hide", "yes"], eff()],
                    ["property", '"Value"', q(net), ["at", fmt(vx), fmt(vy), "90" if rot in (90, 270) else "0"], eff()],
                    ["property", '"Footprint"', '""', ["at", fmt(i * G), fmt(j * G), "0"], ["hide", "yes"], eff()],
                    ["property", '"Datasheet"', '""', ["at", fmt(i * G), fmt(j * G), "0"], ["hide", "yes"], eff()],
                    ["property", '"Description"', '""', ["at", fmt(i * G), fmt(j * G), "0"], ["hide", "yes"], eff()],
                    ["pin", '"1"', ["uuid", q(uid())]],
                    ["instances", ["project", q(project), ["path", q("/" + sch_uuid), ["reference", q(f"#PWR{npw:03d}")], ["unit", "1"]]]]])
    # PWR_FLAG where power comes in from a connector: every net with power
    # inputs on it but nothing that outputs power (tells ERC the net is fed)
    types = {}
    for p in parts:
        for num, nm, x, y, a, u, et in p["pins"]:
            net = p["pads"].get(num, "")
            if net:
                types.setdefault(net, set()).add(et)
    for net, i, j, o, ref in powers:
        types.setdefault(net, set()).add("power_in")
    nflag = 0
    for net in sorted(types):
        if "power_in" not in types[net] or "power_out" in types[net]:
            continue
        cands = [(0 if ref.startswith("J") else 1, i, j, o) for net2, i, j, o, ref in powers if net2 == net]
        if cands:
            _, i, j, o = min(cands)
            rot = "0" if o in "LR" else "90"          # sticks out sideways from the stub end
        else:
            rn = min(netpins[net], key=lambda rn: (0 if pin_cells[rn][2] in "UD" else 1, rn))
            i, j, o = pin_cells[rn]
            rot = {"U": "0", "D": "180", "L": "90", "R": "270"}[o]
        nflag += 1
        out.append(["symbol", ["lib_id", '"power:PWR_FLAG"'], ["at", fmt(i * G), fmt(j * G), rot], ["unit", "1"],
                    ["exclude_from_sim", "no"], ["in_bom", "yes"], ["on_board", "yes"], ["dnp", "no"],
                    ["uuid", q(uid())],
                    ["property", '"Reference"', q(f"#FLG{nflag:02d}"), ["at", fmt(i * G), fmt(j * G), "0"], ["hide", "yes"], eff()],
                    ["property", '"Value"', '"PWR_FLAG"', ["at", fmt(i * G), fmt(j * G), "0"], ["hide", "yes"], eff()],
                    ["property", '"Footprint"', '""', ["at", fmt(i * G), fmt(j * G), "0"], ["hide", "yes"], eff()],
                    ["property", '"Datasheet"', '""', ["at", fmt(i * G), fmt(j * G), "0"], ["hide", "yes"], eff()],
                    ["property", '"Description"', '""', ["at", fmt(i * G), fmt(j * G), "0"], ["hide", "yes"], eff()],
                    ["pin", '"1"', ["uuid", q(uid())]],
                    ["instances", ["project", q(project), ["path", q("/" + sch_uuid), ["reference", q(f"#FLG{nflag:02d}")], ["unit", "1"]]]]])
    for (a, b) in wires:
        if a == b:
            continue
        out.append(["wire", ["pts", ["xy", fmt(a[0] * G), fmt(a[1] * G)], ["xy", fmt(b[0] * G), fmt(b[1] * G)]],
                    ["stroke", ["width", "0"], ["type", "default"]], ["uuid", q(uid())]])
    for (i, j) in sorted(set(juncs)):
        out.append(["junction", ["at", fmt(i * G), fmt(j * G)], ["diameter", "0"], ["color", "0", "0", "0", "0"], ["uuid", q(uid())]])
    for (i, j) in ncs:
        out.append(["no_connect", ["at", fmt(i * G), fmt(j * G)], ["uuid", q(uid())]])
    for net, i, j, o in labels:
        ang, just = {"L": ("180", ["right", "bottom"]), "R": ("0", ["left", "bottom"]),
                     "D": ("270", ["right", "bottom"]), "U": ("90", ["left", "bottom"])}[o]
        out.append(["label", q(net), ["at", fmt(i * G), fmt(j * G), ang], eff(just), ["uuid", q(uid())]])
    out.append(["sheet_instances", ["path", '"/"', ["page", '"1"']]])
    out.append(["embedded_fonts", "no"])
    open(base + ".kicad_sch", "w", encoding="utf-8").write(dump(out) + "\n")
    write_lib_tables(os.path.dirname(os.path.abspath(pcb_path)),
                     [sd for key, sd in libsyms.items() if key.startswith("box:")])
    print(f"{project}.kicad_sch: {len(parts)} symbols on {paper}; {len(wires)} wires, {len(powers)} power symbols, "
          f"{len(set(juncs))} junctions; label fallback for {len(fail_nets)} nets: {', '.join(fail_nets) or 'none'}")


if __name__ == "__main__":
    main()
