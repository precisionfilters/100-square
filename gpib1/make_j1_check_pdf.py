"""Make J1_pin_check.pdf: a bench check of the L-com CIB24SRA's contact-to-pin
mapping against gpib1's footprint (lib/make_gpib1_footprints.py).

    python make_j1_check_pdf.py
"""
import os

from reportlab.lib import colors
from reportlab.lib.pagesizes import letter
from reportlab.pdfgen import canvas

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "J1_pin_check.pdf")

PW, PH = letter
M = 54                      # page margin, pt
HI = colors.HexColor("#d62728")     # highlighted contacts
HI2 = colors.HexColor("#1f77b4")
GREY = colors.HexColor("#888888")
KEY = {1: HI, 12: HI2, 13: colors.HexColor("#2ca02c"), 24: colors.HexColor("#9467bd")}

c = canvas.Canvas(OUT, pagesize=letter)
c.setTitle("GPIB1 J1 (L-com CIB24SRA) pin check")


def text(x, y, s, size=10, font="Helvetica", col=colors.black, anchor="l"):
    c.setFont(font, size)
    c.setFillColor(col)
    {"l": c.drawString, "c": c.drawCentredString, "r": c.drawRightString}[anchor](x, y, s)
    c.setFillColor(colors.black)


def para(x, y, lines, size=10, lead=13.5, font="Helvetica"):
    for ln in lines:
        if ln.startswith("**"):
            text(x, y, ln.strip("*"), size, "Helvetica-Bold")
        else:
            text(x, y, ln, size, font)
        y -= lead
    return y


# ------------------------------------------------------------------ page 1
y = PH - M
text(M, y, "GPIB1: J1 pin check (L-com CIB24SRA)", 17, "Helvetica-Bold")
y -= 20
text(M, y, "A check on the LOOSE connector (from the DigiKey order), before the gerbers go to JLC. About 5 minutes.", 10.5, col=GREY)
y -= 26
y = para(M, y, [
    "**Why",
    "L-com's drawing numbers the contacts on the socket face, but not which PCB pin each one comes out",
    "on. The board assumes the top row of the face (1-12) comes down as the row of pins farthest from",
    "the face, with 1 at the left seen from above. If that is wrong, the GPIB side of the board is",
    "mirrored or swapped and the board won't talk to the meter. Built GPIB boards (xyphro's UsbGpib)",
    "support the assumption; this check makes it certain.",
    "",
    "**You need",
    "One CIB24SRA connector, loose: not soldered, nothing powered (not the 3458A's own GPIB socket).",
    "A multimeter on continuity (beep), and a thin wire to reach into a contact: a cut resistor lead",
    "or a straightened paperclip. Calipers for the optional part B.",
])

# --- Step 1: face view
y -= 6
text(M, y, "Step 1. Find contacts 1, 12, 13 and 24 on the face", 12, "Helvetica-Bold")
y -= 15
para(M, y, ["Hold it with the solder pins pointing down and look into the socket:"])
y -= 14

S = 5.2                         # pt per mm for the face view
cx = PW / 2
top = y - 36
pitch = 2.16 * S
row_gap = 4.3 * S
w_top, w_bot = 30.0 * S, 27.0 * S      # D-shaped shell, wider at the top
h = 15.0 * S
c.setStrokeColor(colors.black)
c.setLineWidth(1.2)
p = c.beginPath()
p.moveTo(cx - w_top / 2, top)
p.lineTo(cx + w_top / 2, top)
p.lineTo(cx + w_bot / 2, top - h)
p.lineTo(cx - w_bot / 2, top - h)
p.close()
c.drawPath(p)
# flange and screwlocks
fl_w, fl_h = 54.8 * S, 19.0 * S
c.setLineWidth(0.6)
c.rect(cx - fl_w / 2, top - h / 2 - fl_h / 2, fl_w, fl_h)
for sx in (-1, 1):
    c.circle(cx + sx * 23.4 * S, top - h / 2, 2.6 * S)
    c.circle(cx + sx * 23.4 * S, top - h / 2, 1.2 * S)
row_y = (top - h / 2 + row_gap / 2, top - h / 2 - row_gap / 2)
for row, base in ((0, 1), (1, 13)):
    for k in range(12):
        n = base + k
        x = cx + (5.5 - k) * pitch          # 1 / 13 at the right looking in
        yy = row_y[row]
        col = KEY.get(n)
        c.setFillColor(col or colors.white)
        c.setStrokeColor(col or colors.black)
        c.rect(x - 0.7 * S, yy - 1.0 * S, 1.4 * S, 2.0 * S, fill=1)
        if col:
            lab_y = yy + 3.0 * S if row == 0 else yy - 4.6 * S
            text(x, lab_y, str(n), 9, "Helvetica-Bold", col, "c")
c.setStrokeColor(colors.black)
# pins down
pin_top = top - h / 2 - fl_h / 2
for k in range(12):
    x = cx + (5.5 - k) * pitch
    c.line(x, pin_top, x, pin_top - 5 * S)
text(cx + fl_w / 2 + 6, pin_top - 4 * S, "solder pins point down", 9, col=GREY)
text(cx, top + 6.5 * S, "FACE VIEW: looking into the socket", 9.5, "Helvetica-Bold", anchor="c")
y = pin_top - 5 * S - 18
y = para(M, y, [
    "Contact 1 is the RIGHT end of the TOP row, 12 the left end; 13 is the right end of the bottom row,",
    "24 the left. Some connectors have the numbers moulded beside the corners: check they agree.",
])

# --- Step 2
y -= 6
text(M, y, "Step 2. Put one meter probe on contact 1", 12, "Helvetica-Bold")
y -= 15
y = para(M, y, [
    "The contacts are springs inside narrow slots. Push the thin wire into contact 1's slot so it touches",
    "the spring, and clip or hold the probe on the wire. Check the meter beeps on that wire alone.",
])

# --- Step 3: bench view
y -= 6
text(M, y, "Step 3. Turn it round and find the pin that beeps", 12, "Helvetica-Bold")
y -= 15
y = para(M, y, [
    "Stand it on the bench, pins down, FACE POINTING AWAY FROM YOU, and look down on it. This is how",
    "it sits on the board seen from above. Touch the other probe to the pins until it beeps.",
])

S2 = 5.6
cx = PW / 2
face_y = y - 46
body_w = 54.8 * S2
c.setLineWidth(1.0)
c.setStrokeColor(colors.black)
# shell / screwlocks in front of the face (dashed)
c.setDash(3, 2)
c.rect(cx - 15.5 * S2, face_y, 31.0 * S2, 8.5 * S2 * 0.55)
c.setDash()
text(cx, face_y + 8.5 * S2 * 0.55 + 5, "FACE (socket opening): points AWAY from you", 9.5, "Helvetica-Bold", anchor="c")
# body
c.rect(cx - body_w / 2, face_y - 16.1 * S2, body_w, 16.1 * S2)
# bracket holes
for sx in (-1, 1):
    c.circle(cx + sx * 23.4 * S2, face_y - 11.55 * S2, 1.6 * S2)
rows = ((9.4, 13, "far row (face side)"), (13.7, 1, "near row (your side)"))
for d, base, label in rows:
    yy = face_y - d * S2
    for k in range(12):
        n = base + k
        x = cx + (-5.5 + k) * 2.16 * S2           # footprint: 1 / 13 at the left
        col = KEY.get(n)
        c.setFillColor(col or colors.white)
        c.setStrokeColor(col or colors.black)
        c.circle(x, yy, 0.75 * S2, fill=1)
        if col:
            ly = yy + 1.5 * S2 if base == 13 else yy - 2.9 * S2
            text(x, ly, str(n), 9, "Helvetica-Bold", col, "c")
    c.setStrokeColor(colors.black)
    text(cx + body_w / 2 + 6, yy - 3, label, 8.5, col=GREY)
you_y = face_y - 16.1 * S2 - 24
text(cx, you_y, "YOU: looking down from here", 9.5, "Helvetica-Bold", anchor="c")
c.line(cx, you_y + 12, cx, you_y + 20)
c.line(cx, you_y + 20, cx - 3, you_y + 15)
c.line(cx, you_y + 20, cx + 3, you_y + 15)
text(cx, you_y - 13, "BENCH VIEW from above: the colours show the pin each contact SHOULD beep on",
     9, col=GREY, anchor="c")
c.showPage()

# ------------------------------------------------------------------ page 2
y = PH - M
text(M, y, "Results", 15, "Helvetica-Bold")
y -= 22
y = para(M, y, [
    "Do contact 1 first, then 12, 13 and 24. Each should beep on the pin shown, and only that one.",
])
y -= 8
cols = [M, M + 70, M + 245, M + 420]
heads = ["Contact", "Should beep on (bench view)", "Beeped on", "OK?"]
for x, hd in zip(cols, heads):
    text(x, y, hd, 10, "Helvetica-Bold")
y -= 6
c.line(M, y, PW - M, y)
rows = [(1, "row nearest you, LEFT end"), (12, "row nearest you, RIGHT end"),
        (13, "row farther from you, LEFT end"), (24, "row farther from you, RIGHT end")]
for n, exp in rows:
    y -= 24
    text(cols[0] + 4, y, str(n), 11, "Helvetica-Bold", KEY[n])
    text(cols[1], y, exp, 10)
    c.setStrokeColor(GREY)
    c.line(cols[2], y - 3, cols[3] - 15, y - 3)
    c.rect(cols[3] + 2, y - 3, 12, 12)
    c.setStrokeColor(colors.black)
y -= 14
c.line(M, y, PW - M, y)
y -= 24
y = para(M, y, [
    "**All four match",
    "The footprint is right: send the gerbers. Tell Claude so DESIGN.md open item 2 can be closed.",
    "",
    "**Any one doesn't match",
    "Don't send the gerbers. Note which pin each contact beeped on (which row, and how many pins from",
    "the left end) and tell Claude: the footprint gets fixed and the board rebuilt first.",
    "",
    "**Also worth a beep (optional)",
    "Shell to each metal bracket by the screw holes: should beep. The board ties the shell, through",
    "the bracket and the 4-40 screws, to its SHIELD net (R7 1M || C7 10n to GND, or JP1).",
])

y -= 10
text(M, y, "B. Optional: measure the footprint (calipers)", 13, "Helvetica-Bold")
y -= 18
y = para(M, y, [
    "From L-com's drawing; the board uses these numbers. Within about 0.2 mm is fine.",
])
y -= 6
mcols = [M, M + 300, M + 400]
for x, hd in zip(mcols, ["Measurement", "Board uses", "Measured"]):
    text(x, y, hd, 10, "Helvetica-Bold")
y -= 6
c.line(M, y, PW - M, y)
meas = [
    ("Bracket screw holes, centre to centre", "46.8 mm"),
    ("Pin 1 to pin 12 (11 pitches)", "23.76 mm"),
    ("Row to row (pin 1 to pin 13)", "4.3 mm"),
    ("Face of the bracket to the pin row nearer it (13-24)", "9.4 mm"),
    ("Face of the bracket to the screw holes", "11.55 mm"),
    ("Pin diameter (board holes are 0.9 mm)", "0.81 mm max"),
    ("Bracket hole diameter (board holes are 3.3 mm)", "3.18 mm"),
]
for name, val in meas:
    y -= 22
    text(mcols[0], y, name, 10)
    text(mcols[1], y, val, 10)
    c.setStrokeColor(GREY)
    c.line(mcols[2], y - 3, PW - M, y - 3)
    c.setStrokeColor(colors.black)
y -= 30
para(M, y, [
    "Generated by gpib1/make_j1_check_pdf.py from the footprint in lib/make_gpib1_footprints.py",
    "(IEEE488_L-com_CIB24SRA_Horizontal) and L-com's drawing rev H.",
], size=8.5, lead=11)
c.save()
print("saved", OUT)
