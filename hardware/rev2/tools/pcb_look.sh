#!/bin/sh
# Check the board and draw it: DRC summary, a 2D plot (pcb2d.png) and a 3D render (pcb3d.png) in the scratchpad
cd "$(dirname "$0")/.." || exit 1
K="/c/Program Files/KiCad/9.0/bin/kicad-cli.exe"
SP="${TMP:-/tmp}"
B=AVR_BASIC_COMPUTER_REV2.kicad_pcb
"$K" pcb drc --severity-all --schematic-parity -o drc.rpt $B >/dev/null 2>&1
echo "DRC:"; grep -o "^\[[a-z_]*\]" drc.rpt | sort | uniq -c
grep -A3 "^\[\(courtyards_overlap\|silk_over_copper\|copper_edge_clearance\|items_not_allowed\|text_height\|malformed\|clearance\|shorting\|solder_mask\|tracks_crossing\|hole_clearance\|lib_footprint\|footprint_type\|missing_footprint\|extra_footprint\|net_conflict\|duplicate_footprints\)\]" drc.rpt | grep "@\|^\[" | sed 's/^ *//' | head -${1:-40}
"$K" pcb export pdf --layers "F.Cu,B.Cu,F.SilkS,Edge.Cuts,F.Fab,F.Courtyard" --mode-single -o "$SP/pcb.pdf" $B >/dev/null 2>&1 || "$K" pcb export pdf --layers "F.Cu,B.Cu,F.SilkS,Edge.Cuts,F.Fab,F.Courtyard" -o "$SP/pcb.pdf" $B >/dev/null
python tools/crop.py "$SP/pcb.pdf" "$SP/pcb2d.png" 0 0 297 210 1.6 2>/dev/null
"$K" pcb render --side top --width 1600 --height 1100 --quality basic -o "$SP/pcb3d.png" $B >/dev/null 2>&1
# pcb_look.sh N images: also redraw the pictures in images/ and the parts list
if [ "$2" = images ]; then
  for s in top bottom; do
    "$K" pcb render --side $s --width 2400 --height 1600 --quality high --zoom 1.25 -o images/rev2_$s.png $B >/dev/null 2>&1
  done
  "$K" pcb render --width 2400 --height 1600 --quality high --rotate "320,0,335" --zoom 1.1 -o images/rev2_angle.png $B >/dev/null 2>&1
  "$K" pcb export pdf --layers "F.Cu,B.Cu,F.SilkS,Edge.Cuts" -o "$SP/cu2.pdf" $B >/dev/null && python tools/crop.py "$SP/cu2.pdf" images/rev2_copper.png -1 -1 161 101 8 2>/dev/null
  "$K" sch export bom --fields 'Reference,Value,Footprint,Notes,${QUANTITY}' --labels "Refs,Value,Footprint,Notes,Qty" \
    --group-by "Value,Footprint" --ref-range-delimiter "" -o AVR_BASIC_COMPUTER_REV2_BOM.csv AVR_BASIC_COMPUTER_REV2.kicad_sch >/dev/null
fi
