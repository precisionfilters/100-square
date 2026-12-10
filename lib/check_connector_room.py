"""Check that every connector on a board leaves room for the mating part and
for fingers, not just a DRC-clean courtyard.

    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" check_connector_room.py io16 tc4 ...

For each connector the mating part's outline (the "envelope") and a grip zone
around it must be free of other parts' courtyards. Copper and silkscreen may
pass underneath. Mounting holes count as their M3 standoff (4 mm radius).

Envelopes (plan view, centred on the footprint):
  1287 quick-connect tab   insulated 1/4" receptacle 8.5 x 6.5 mm; you pinch
                           its wide faces, so 6 mm grip zones on both of those
                           sides (the blade's thickness direction), 1.5 mm at
                           the ends
  20-pin box header        IDC socket the size of the shroud; 4 mm at both ends
                           to pull it, 1.5 mm along the sides
  JST-XH                   housing outline + 3 mm all round
  pin headers (jumpers,    1.5 mm all round (tweezers / a Dupont shell)
  LCD cables)
  thermocouple sockets,    the plug pushes in from outside the board edge, so
  3.5 mm jacks, 4 mm       only the socket itself + 1.5 mm must be clear
  banana sockets
  GPIB receptacle, DC     the plug pushes in from outside the board edge: the
  barrel jack              part itself + 1.5 mm
  RS485 module socket (U4) the module's outline (U4 pin 1 + x -1.4..22.0,
                           y -1.4..14.8, less the notch top right) + 0.8 mm
                           along the long sides and 1.5 mm at the short ends,
                           to grip and pull the module

A grip zone may overlap another connector's grip zone (you unplug one at a
time) and may run off the board edge (fingers can come from outside).
Exit code 1 if anything is in the way.
"""
import math
import os
import sys

import pcbnew

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
HOLES = ((4.0, 4.0), (95.5, 4.0), (4.0, 95.5), (95.5, 95.5))


def mm(v):
    return pcbnew.ToMM(v)


def courtyard(fp):
    cy = fp.GetCourtyard(pcbnew.B_CrtYd if fp.IsFlipped() else pcbnew.F_CrtYd)
    bb = cy.BBox() if cy.OutlineCount() else fp.GetBoundingBox(False)
    return (mm(bb.GetLeft()), mm(bb.GetTop()), mm(bb.GetRight()), mm(bb.GetBottom()))


def rect_hits(a, b):
    return a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]


def circle_hits_rect(cx, cy, r, b):
    nx, ny = min(max(cx, b[0]), b[2]), min(max(cy, b[1]), b[3])
    return math.hypot(nx - cx, ny - cy) < r


def zones(fp):
    """(name, keep-clear rectangles) for a connector, or None."""
    name = fp.GetFPID().GetLibItemName().wx_str()
    pos = fp.GetPosition()
    x, y = mm(pos.x), mm(pos.y)
    rot = round(fp.GetOrientationDegrees()) % 180
    if "QuickFit" in name:
        # blade along Y at rotation 0: receptacle 6.5 wide (X) x 8.5 long (Y)
        hw, hl = 3.25, 4.25
        if rot == 90:
            env = (x - hl, y - hw, x + hl, y + hw)
            grip = [(x - hl - 1.5, y - hw - 6, x + hl + 1.5, y - hw), (x - hl - 1.5, y + hw, x + hl + 1.5, y + hw + 6)]
        else:
            env = (x - hw, y - hl, x + hw, y + hl)
            grip = [(x - hw - 6, y - hl - 1.5, x - hw, y + hl + 1.5), (x + hw, y - hl - 1.5, x + hw + 6, y + hl + 1.5)]
        ends = [(env[0] - 1.5, env[1] - 1.5, env[2] + 1.5, env[3] + 1.5)]
        return "1/4in tab", [env] + ends + grip
    if fp.GetValue() == "RS485MOD":
        p1 = [p for p in fp.Pads() if p.GetNumber() == "1"][0].GetPosition()
        px, py = mm(p1.x), mm(p1.y)
        x0, x1, y0, y1 = px - 1.4, px + 22.0, py - 1.4, py + 14.8
        nx, ny = px + 17.0, py - 0.4         # notch: x > nx, y < ny
        return "RS485 module", [
            (x0, y0, nx, y1), (nx, ny, x1, y1),                  # the module
            (x0, y0 - 0.8, nx, y0), (nx, ny - 0.8, x1, ny),      # top edge (both levels)
            (x0, y1, x1, y1 + 0.8),                              # bottom edge
            (x0 - 1.5, y0, x0, y1), (x1, ny, x1 + 1.5, y1),      # short ends
        ]
    c = courtyard(fp)
    if "IDC-Header" in name:
        w, h = c[2] - c[0], c[3] - c[1]
        if h > w:   # long side along Y: pull room at the top and bottom ends
            return "box header", [(c[0] - 1.5, c[1] - 4, c[2] + 1.5, c[3] + 4)]
        return "box header", [(c[0] - 4, c[1] - 1.5, c[2] + 4, c[3] + 1.5)]
    if "JST_XH" in name:
        return "JST-XH", [(c[0] - 3, c[1] - 3, c[2] + 3, c[3] + 3)]
    if "PinHeader" in name:
        return "pin header", [(c[0] - 1.5, c[1] - 1.5, c[2] + 1.5, c[3] + 1.5)]
    if "Thermocouple" in name:
        return "TC socket", [(c[0] - 1.5, c[1] - 1.5, c[2] + 1.5, c[3] + 1.5)]
    if "Cliff_S16N" in name:
        return "4 mm socket", [(c[0] - 1.5, c[1] - 1.5, c[2] + 1.5, c[3] + 1.5)]
    if "IEEE488" in name:
        return "GPIB socket", [(c[0] - 1.5, c[1] - 1.5, c[2] + 1.5, c[3] + 1.5)]
    if "BarrelJack" in name:
        return "barrel jack", [(c[0] - 1.5, c[1] - 1.5, c[2] + 1.5, c[3] + 1.5)]
    if "Jack_3.5mm" in name:
        return "3.5 mm jack", [(c[0] - 1.5, c[1] - 1.5, c[2] + 1.5, c[3] + 1.5)]
    return None


def check(board):
    path = os.path.join(ROOT, board, f"{board}.kicad_pcb")
    b = pcbnew.LoadBoard(path)
    fps = list(b.GetFootprints())
    cons = [(fp, zones(fp)) for fp in fps]
    cons = [(fp, z) for fp, z in cons if z]
    con_refs = {fp.GetReference() for fp, _ in cons}
    bad = []
    for fp, (kind, rects) in cons:
        ref = fp.GetReference()
        for other in fps:
            oref = other.GetReference()
            if oref == ref or oref.startswith("H"):
                continue
            if other.IsFlipped() != fp.IsFlipped():
                continue    # on the other side of the board: not in a plug's way
            oc = courtyard(other)
            # another connector's own body counts; its grip zone doesn't
            if any(rect_hits(r, oc) for r in rects):
                bad.append(f"{ref} ({kind}): {oref} {other.GetValue()} in the way")
        for hx, hy in HOLES:
            if any(circle_hits_rect(hx, hy, 4.0, r) for r in rects[:2]):
                bad.append(f"{ref} ({kind}): standoff at ({hx}, {hy}) in the way")
    print(f"== {board}: {len(cons)} connectors, {len(bad)} problems")
    for line in sorted(set(bad)):
        print("  ", line)
    return len(bad)


if __name__ == "__main__":
    total = sum(check(bd) for bd in sys.argv[1:])
    sys.exit(1 if total else 0)
