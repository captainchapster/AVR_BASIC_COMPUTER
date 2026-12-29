#!/bin/sh
# Build the colour video card with rev 2's generators: schematic, ERC, netlist check, board,
# routing, DRC, pictures and parts list.
#   sh tools/build.sh          everything, routing included (needs JAVA and FREEROUTING_JAR, as for rev 2)
#   sh tools/build.sh place    the board without its tracks
cd "$(dirname "$0")/.." || exit 1
K="/c/Program Files/KiCad/9.0/bin/kicad-cli.exe"
KPY="/c/Program Files/KiCad/9.0/bin/python.exe"
T=../../tools
P=COLOUR_VIDEO_CARD
export DESIGN="$(pwd)/tools"

python $T/gen_sch.py . || exit 1
"$K" sch erc --severity-all -o erc.rpt $P.kicad_sch | tail -1
grep -o "^\[[a-z_]*\]" erc.rpt | sort | uniq -c
"$K" sch export netlist --format kicadsexpr -o $P.net $P.kicad_sch >/dev/null
python $T/check_net.py $P.net || exit 1
"$K" sch export pdf -o ${P}_schematic.pdf $P.kicad_sch >/dev/null

"$KPY" $T/gen_pcb.py ${1:-route} | tail -3 || exit 1
"$K" pcb drc --severity-all --schematic-parity -o drc.rpt $P.kicad_pcb >/dev/null 2>&1
echo "DRC:"; grep -o "^\[[a-z_]*\]" drc.rpt | sort | uniq -c
grep -A3 "^\[[a-z_]*\]" drc.rpt | grep "@\|^\[" | grep -v "^\[unconnected_items\]" | sed 's/^ *//' | head -40

mkdir -p images
for s in top bottom; do
  "$K" pcb render --side $s --width 2000 --height 1300 --quality high --zoom 1.0 -o images/card_$s.png $P.kicad_pcb >/dev/null 2>&1
done
"$K" pcb render --width 2000 --height 1300 --quality high --rotate "320,0,335" --zoom 0.95 -o images/card_angle.png $P.kicad_pcb >/dev/null 2>&1
"$K" sch export bom --fields 'Reference,Value,Footprint,Notes,${QUANTITY}' --labels "Refs,Value,Footprint,Notes,Qty" \
  --group-by "Value,Footprint" --ref-range-delimiter "" -o ${P}_BOM.csv $P.kicad_sch >/dev/null
echo "pictures in images/, parts list in ${P}_BOM.csv"
