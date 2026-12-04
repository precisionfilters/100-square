"""Footprints for ohm1 that KiCad's library lacks, into rv_series.pretty.

Cliff S16N-2PC (FCR7370R / B / G / L), 4 mm shrouded panel socket,
right-angle PCB mount. From Cliff's datasheet (09/2025 ISS.1, "PCB LAYOUT
COMPONENT SIDE"), distances from LEVEL X (the front face of the collar,
which goes at the board edge; the 14 mm shroud sticks out past it):
  - two 2.2 mm holes on the socket axis, 13.50 and 18.50 mm from LEVEL X:
    the two semicircular contacts (joined by an inserted plug); both are
    wired to the terminal, so either half carries the plug
  - four 1.2 mm holes on a 10.16 mm square, 7.14 and 17.30 mm from LEVEL X
    (13.50 + 3.80 - 10.16 and 13.50 + 3.80), 5.08 mm either side of the
    axis: the body's support pins, plated, no net
  - body 12.0 wide, 33.0 long (14.0 in front of LEVEL X), 12.3 tall, axis
    6.3 mm above the board
Origin: the axis at LEVEL X (the board edge); the socket goes into the
board along -Y at rotation 0, so a socket on the bottom edge sits at
(x, 99.5) with rotation 0.

Same Sky CEM-1206S magnetic buzzer: 12 mm round, 9.5 mm tall, pins 6.5 mm
apart (pin 1 +). KiCad has the 12 mm body only with 7.6 mm pins.

    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" make_ohm1_footprints.py
"""
import os

DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "rv_series.pretty")


def write(name, lines):
    path = os.path.join(DIR, name + ".kicad_mod")
    open(path, "w", encoding="utf-8").write("\n".join(lines) + "\n")
    print("wrote", path)


def line(x1, y1, x2, y2, layer, w):
    return (f'  (fp_line (start {x1:.3f} {y1:.3f}) (end {x2:.3f} {y2:.3f}) '
            f'(stroke (width {w}) (type solid)) (layer "{layer}"))')


def rect(x1, y1, x2, y2, layer, w):
    return (f'  (fp_rect (start {x1:.3f} {y1:.3f}) (end {x2:.3f} {y2:.3f}) '
            f'(stroke (width {w}) (type solid)) (fill none) (layer "{layer}"))')


# ---------------------------------------------------------------- banana socket
NAME = "Cliff_S16N-2PC_4mm_Socket_RightAngle"
BODY_W, BEHIND, FRONT = 12.0, 33.0 - 14.0, 14.0
CONTACTS = (13.50, 18.50)
PEGS = (13.50 + 3.80 - 10.16, 13.50 + 3.80)
SILK_X = 5.08 + 1.0 + 0.27      # support pins' pads (2.0 round) + 0.2 clear + half the line
lines = [
    f'(footprint "{NAME}" (version 20221018) (generator pcbnew) (layer "F.Cu")',
    '  (descr "Cliff Electronic S16N-2PC (FCR7370) 4 mm shrouded panel socket, right-angle PCB mount, '
    '1 kV CAT III 10 A; origin = axis at LEVEL X (board edge), body into the board along -Y; '
    'Cliff datasheet 09/2025 ISS.1")',
    '  (tags "banana 4mm socket shrouded right angle Cliff S16N-2PC FCR7370")',
    '  (attr through_hole)',
    f'  (fp_text reference "REF**" (at 0 {-BEHIND - 1.2:.3f}) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15))))',
    f'  (fp_text value "{NAME}" (at 0 {FRONT / 2:.3f}) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))',
    # fab: body on the board and the shroud past the edge
    rect(-BODY_W / 2, -BEHIND, BODY_W / 2, 0, "F.Fab", 0.1),
    rect(-5.5, 0, 5.5, FRONT, "F.Fab", 0.1),
    # silk: body outline on the board (the edge side left open), kept off
    # the copper: the sides clear of the support pins' pads (which reach the
    # body's sides), the rear broken round the rear contact's pad
    line(-SILK_X, -BEHIND - 0.12, -1.95, -BEHIND - 0.12, "F.SilkS", 0.12),
    line(1.95, -BEHIND - 0.12, SILK_X, -BEHIND - 0.12, "F.SilkS", 0.12),
    line(-SILK_X, -BEHIND - 0.12, -SILK_X, -0.6, "F.SilkS", 0.12),
    line(SILK_X, -BEHIND - 0.12, SILK_X, -0.6, "F.SilkS", 0.12),
    # courtyard: the body on the board (the shroud is off the board)
    rect(-BODY_W / 2 - 0.25, -BEHIND - 0.25, BODY_W / 2 + 0.25, 0, "F.CrtYd", 0.05),
]
for k, d in enumerate(CONTACTS):
    lines.append(f'  (pad "{k + 1}" thru_hole circle (at 0 {-d:.3f}) (size 3.2 3.2) (drill 2.2) (layers "*.Cu" "*.Mask"))')
for d in PEGS:
    for sx in (-5.08, 5.08):
        lines.append(f'  (pad "" thru_hole circle (at {sx:.3f} {-d:.3f}) (size 2.0 2.0) (drill 1.2) (layers "*.Cu" "*.Mask"))')
lines.append(')')
write(NAME, lines)

# ---------------------------------------------------------------- buzzer
NAME = "Buzzer_CEM-1206S_D12mm_RM6.5"
P2 = 6.5
CX = P2 / 2
lines = [
    f'(footprint "{NAME}" (version 20221018) (generator pcbnew) (layer "F.Cu")',
    '  (descr "Same Sky (CUI) CEM-1206S magnetic buzzer, 12 mm diameter, 9.5 mm tall, pins 6.5 mm apart, pin 1 +")',
    '  (tags "buzzer transducer magnetic 12mm CEM-1206S")',
    '  (attr through_hole)',
    f'  (fp_text reference "REF**" (at {CX:.3f} -7.2) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15))))',
    f'  (fp_text value "{NAME}" (at {CX:.3f} 7.2) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))',
    f'  (fp_circle (center {CX:.3f} 0) (end {CX + 6.0:.3f} 0) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))',
    f'  (fp_circle (center {CX:.3f} 0) (end {CX + 6.12:.3f} 0) (stroke (width 0.12) (type solid)) (fill none) (layer "F.SilkS"))',
    f'  (fp_circle (center {CX:.3f} 0) (end {CX + 6.35:.3f} 0) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))',
    line(-1.0, -2.0, 0.0, -2.0, "F.SilkS", 0.12),
    line(-0.5, -2.5, -0.5, -1.5, "F.SilkS", 0.12),
    '  (pad "1" thru_hole rect (at 0 0) (size 1.8 1.8) (drill 0.9) (layers "*.Cu" "*.Mask"))',
    f'  (pad "2" thru_hole circle (at {P2:.3f} 0) (size 1.8 1.8) (drill 0.9) (layers "*.Cu" "*.Mask"))',
    ')',
]
write(NAME, lines)
