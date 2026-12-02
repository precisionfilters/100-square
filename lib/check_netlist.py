"""Check a board's schematic against its PCB, net for net.

    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" check_netlist.py <board>.kicad_pcb <netlist>.net

The netlist comes from `kicad-cli sch export netlist`. Nets are compared as
groups of pins (names are ignored, since the schematic generator may name
wire-only nets differently); single unconnected pins don't count. Mounting
holes are skipped. Exit code 1 on any mismatch.
"""
import re
import sys
from collections import defaultdict

import pcbnew

net_txt = open(sys.argv[2], encoding="utf-8").read()
sch = defaultdict(set)
for m in re.finditer(r'\(net\s+\(code "?\d+"?\)\s+\(name "([^"]*)"\)(.*?)(?=\(net\s+\(code|\Z)', net_txt, re.S):
    for n in re.finditer(r'\(node\s+\(ref "([^"]+)"\)\s+\(pin "([^"]+)"\)', m.group(2)):
        if not n.group(1).startswith("#"):
            sch[m.group(1)].add((n.group(1), n.group(2)))
b = pcbnew.LoadBoard(sys.argv[1])
pcb = defaultdict(set)
for fp in b.GetFootprints():
    if fp.GetReference().startswith("H"):
        continue
    for p in fp.Pads():
        if p.GetNetname():
            pcb[p.GetNetname()].add((fp.GetReference(), p.GetNumber()))
S = {frozenset(v) for v in sch.values() if len(v) > 1}
P = {frozenset(v) for v in pcb.values() if len(v) > 1}
only_p = P - S
only_s = S - P
for x in list(only_p)[:6]:
    name = [k for k, v in pcb.items() if frozenset(v) == x][0]
    print("board net not matched in schematic:", name, sorted(x)[:6])
for x in list(only_s)[:6]:
    print("schematic net not on board:", sorted(x)[:6])
print(f"multi-pin nets: board {len(P)}, schematic {len(S)}, mismatched {len(only_p) + len(only_s)}")
sys.exit(1 if only_p or only_s else 0)
