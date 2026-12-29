#!/bin/sh
# Regenerate the schematic, run ERC, compare the netlist, export the PDF and render crops into the scratchpad
cd "$(dirname "$0")/.." || exit 1
K="/c/Program Files/KiCad/9.0/bin/kicad-cli.exe"
SP="${TMP:-/tmp}"
python tools/gen_sch.py . || exit 1
"$K" sch erc --severity-all -o erc.rpt AVR_BASIC_COMPUTER_REV2.kicad_sch | tail -1
grep -o "^\[[a-z_]*\]" erc.rpt | sort | uniq -c
"$K" sch export netlist --format kicadsexpr -o AVR_BASIC_COMPUTER_REV2.net AVR_BASIC_COMPUTER_REV2.kicad_sch >/dev/null
python tools/check_net.py AVR_BASIC_COMPUTER_REV2.net
"$K" sch export pdf -o AVR_BASIC_COMPUTER_REV2_schematic.pdf AVR_BASIC_COMPUTER_REV2.kicad_sch >/dev/null
python tools/crop.py AVR_BASIC_COMPUTER_REV2_schematic.pdf "$SP/s1.png" 10 12 145 165 2.6 2>/dev/null
python tools/crop.py AVR_BASIC_COMPUTER_REV2_schematic.pdf "$SP/s2.png" 272 12 410 218 2.4 2>/dev/null
python tools/crop.py AVR_BASIC_COMPUTER_REV2_schematic.pdf "$SP/s3.png" 10 160 145 290 2.6 2>/dev/null
python tools/crop.py AVR_BASIC_COMPUTER_REV2_schematic.pdf "$SP/s4.png" 140 12 270 290 2.2 2>/dev/null
