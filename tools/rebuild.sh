#!/bin/bash
# Regenerate everything that isn't kept in git, for one or more boards, and
# check it. Run from Git Bash:
#
#   bash tools/rebuild.sh                 all boards
#   bash tools/rebuild.sh io16 tc4        just those
#
# For each board:
#   1. build_<board>.py      -> <board>.kicad_pcb (placement, routing, pours, silk)
#   2. KiCad DRC (all severities) must be 0 violations / 0 unconnected
#   3. lib/check_connector_room.py must report 0 problems
#   4. renders: render_top.png, render_bottom.png, render_angle.png
#   5. <board>_gerbers.zip (+ paste layers for any surface-mount pads)
#   6. lib/make_schematic.py -> <board>.kicad_sch, <board>_schematic.pdf,
#      fp-lib-table / sym-lib-table; netlist must match the board
#   7. ERC summary (the known Pico-symbol GND/AGND quirk is expected)
# Needs KiCad 10 (its Python and kicad-cli) and Python 3 for nothing else.
# Exit code 1 if any check fails.

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PY="$LOCALAPPDATA/Programs/KiCad/10.0/bin/python.exe"
CLI="$LOCALAPPDATA/Programs/KiCad/10.0/bin/kicad-cli.exe"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
win() { cygpath -w "$1" 2>/dev/null || echo "$1"; }

# schematic title, revision and generator options per board
declare -A SCH_TITLE=([io16]="100-square IO16" [tc4]="100-square TC4" [ui2]="100-square UI2"
                      [level16]="100-square LEVEL16" [fresh2]="100-square FRESH2" [tilt6]="100-square TILT6" [bat1]="100-square BAT1" [relay4]="100-square RELAY4"
                      [tow7]="100-square TOW7" [ac2]="100-square AC2"
                      [dc3]="100-square DC3" [ohm1]="100-square OHM1" [tach2]="100-square TACH2"
                      [psu1]="100-square PSU1" [lps1]="100-square LPS1" [rs485mod]="100-square RS485 module" [gpib1]="100-square GPIB1" [ipfind1]="100-square IPFIND1")
declare -A SCH_REV=([io16]=v2 [tc4]=v2 [ui2]=v1 [level16]=v1 [fresh2]=v1 [tilt6]=v1 [bat1]=v1 [relay4]=v1 [tow7]=v2 [ac2]=v1 [dc3]=v1 [ohm1]=v1 [tach2]=v1 [psu1]=v1 [lps1]=v1 [rs485mod]=v1 [gpib1]=v1 [ipfind1]=v1)
declare -A SCH_OPT=([tow7]="centre=J1")

boards=("$@")
[ ${#boards[@]} -eq 0 ] && boards=(io16 tc4 ui2 level16 fresh2 tilt6 bat1 relay4 tow7 ac2 dc3 ohm1 tach2 psu1 lps1 rs485mod gpib1 ipfind1)
fail=0
for b in "${boards[@]}"; do
  D="$ROOT/$b"
  echo "== $b"
  # 1. board
  if ! (cd "$D" && "$PY" "build_$b.py" > "$TMP/build_$b.log" 2>&1); then
    echo "   BUILD FAILED"; tail -5 "$TMP/build_$b.log"; fail=1; continue
  fi
  grep -h "FAILURES" "$TMP/build_$b.log" | sed 's/^/   /'
  grep -q "FAILURES: none" "$TMP/build_$b.log" || fail=1
  # 2. DRC
  "$CLI" pcb drc --severity-all --format json -o "$(win "$TMP/drc_$b.json")" "$(win "$D/$b.kicad_pcb")" > /dev/null 2>&1
  "$PY" -c "
import json, sys
d = json.load(open(sys.argv[1]))
v, u = len(d['violations']), len(d['unconnected_items'])
print(f'   DRC {v} violations, {u} unconnected')
for x in d['violations'][:8]: print('     ', x['type'], '|', '; '.join(i['description'] for i in x['items'])[:140])
sys.exit(1 if v or u else 0)" "$(win "$TMP/drc_$b.json")" || fail=1
  # 3. room around connectors
  "$PY" "$(win "$ROOT/lib/check_connector_room.py")" "$b" 2>/dev/null | sed 's/^/   /' || fail=1
  # 4. renders
  (cd "$D" && "$CLI" pcb render --side top -w 1600 -h 1600 --quality high -o render_top.png "$b.kicad_pcb" > /dev/null 2>&1
   "$CLI" pcb render --side bottom -w 1600 -h 1600 --quality high -o render_bottom.png "$b.kicad_pcb" > /dev/null 2>&1
   "$CLI" pcb render --rotate "-45,0,45" -w 1600 -h 1200 --quality high -o render_angle.png "$b.kicad_pcb" > /dev/null 2>&1)
  # 5. Gerbers + drill, zipped; paste layers only where there are SMD pads
  PASTE=$("$PY" -c "
import pcbnew, sys
b = pcbnew.LoadBoard(sys.argv[1])
sides = set()
for fp in b.GetFootprints():
    for p in fp.Pads():
        if p.GetAttribute() == pcbnew.PAD_ATTRIB_SMD:
            sides.add('B.Paste' if fp.IsFlipped() else 'F.Paste')
print(','.join(sorted(sides)))" "$(win "$D/$b.kicad_pcb")" 2>/dev/null | tail -1)
  L="F.Cu,B.Cu,F.Mask,B.Mask,F.Silkscreen,B.Silkscreen,Edge.Cuts"
  [ -n "$PASTE" ] && L="$L,$PASTE"
  G="$TMP/gerb_$b"; mkdir -p "$G"
  "$CLI" pcb export gerbers -l "$L" -o "$(win "$G")/" "$(win "$D/$b.kicad_pcb")" > /dev/null 2>&1
  "$CLI" pcb export drill --format excellon -o "$(win "$G")/" "$(win "$D/$b.kicad_pcb")" > /dev/null 2>&1
  "$PY" -c "
import os, sys, zipfile
g, z, b = sys.argv[1], sys.argv[2], sys.argv[3]
names = sorted(n for n in os.listdir(g) if n.startswith(b))
with zipfile.ZipFile(z, 'w', zipfile.ZIP_DEFLATED) as f:
    for n in names: f.write(os.path.join(g, n), n)
print(f'   Gerbers: {len(names)} files' + (' (with paste)' if any('Paste' in n for n in names) else ''))" \
    "$(win "$G")" "$(win "$D/${b}_gerbers.zip")" "$b" 2>/dev/null | tail -1
  # 6. schematic from the board, then check it against the board
  (cd "$D" && "$PY" ../lib/make_schematic.py "$b.kicad_pcb" "${SCH_TITLE[$b]}" "${SCH_REV[$b]}" ${SCH_OPT[$b]} 2>/dev/null | tail -1 | sed 's/^/   /')
  (cd "$D" && "$CLI" sch export pdf -o "${b}_schematic.pdf" "$b.kicad_sch" > /dev/null 2>&1)
  "$CLI" sch export netlist -o "$(win "$TMP/$b.net")" "$(win "$D/$b.kicad_sch")" > /dev/null 2>&1
  "$PY" "$(win "$ROOT/lib/check_netlist.py")" "$(win "$D/$b.kicad_pcb")" "$(win "$TMP/$b.net")" 2>/dev/null | sed 's/^/   /' || fail=1
  # 7. ERC
  "$CLI" sch erc --severity-all --format json -o "$(win "$TMP/erc_$b.json")" "$(win "$D/$b.kicad_sch")" > /dev/null 2>&1
  "$PY" -c "
import json, sys, collections
d = json.load(open(sys.argv[1]))
c = collections.Counter((x['severity'], x['type']) for s in d['sheets'] for x in s['violations'])
print('   ERC', dict(c) or 'clean')" "$(win "$TMP/erc_$b.json")"
  rm -f "$D"/*.kicad_prl
done
exit $fail
