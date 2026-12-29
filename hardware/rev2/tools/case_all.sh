#!/bin/sh
# Rebuild the case: the board's and the sound card's data, the STL files, their check, and the pictures.
# Needs OpenSCAD (2021.01 or later): set OPENSCAD to it, e.g. "C:/Program Files/OpenSCAD/openscad.com"
cd "$(dirname "$0")/../case" || exit 1
OS="${OPENSCAD:-openscad}"
"C:/Program Files/KiCad/9.0/bin/python.exe" ../tools/gen_case_data.py | tail -1
DESIGN="$(cd ../cards/sound/tools && pwd)" "C:/Program Files/KiCad/9.0/bin/python.exe" ../tools/gen_case_data.py | tail -1
mkdir -p stl images
for P in base lid hatch plunger slot_cover card_cover video_cover video_cover_placed speaker_ring; do
  "$OS" -D "PART=\"$P\"" -o stl/$P.stl case.scad 2>&1 | grep "ECHO\|WARNING\|ERROR" &
done
wait
python ../tools/stl_check.py stl/*.stl
V="--preview --colorscheme=Tomorrow"
"$OS" -D 'PART="show"' $V --imgsize=2000,1300 --camera=80,50,10,58,0,25,400 -o images/case_front.png case.scad >/dev/null 2>&1
"$OS" -D 'PART="show"' $V --imgsize=2000,1300 --camera=80,50,10,62,0,205,400 -o images/case_back.png case.scad >/dev/null 2>&1
"$OS" -D 'PART="show"' $V --imgsize=2000,1300 --camera=80,50,10,75,0,145,400 -o images/case_back_right.png case.scad >/dev/null 2>&1
"$OS" -D 'PART="show"' -D SHOW_LID=false $V --imgsize=2000,1300 --camera=100,50,10,55,0,30,330 -o images/case_card.png case.scad >/dev/null 2>&1
"$OS" -D 'PART="show"' -D EXPLODE=1 $V --imgsize=2000,1500 --camera=80,50,55,62,0,25,520 -o images/case_exploded.png case.scad >/dev/null 2>&1
"$OS" -D 'PART="show"' -D SHOW_LID=false -D VIDEO_CARD=true $V --imgsize=2000,1300 --camera=105,60,20,62,0,160,300 -o images/case_video_card.png case.scad >/dev/null 2>&1
"$OS" -D 'PART="show"' -D VIDEO_CARD=true $V --imgsize=2000,1300 --camera=115,90,20,75,0,160,230 -o images/case_video_back.png case.scad >/dev/null 2>&1
"$OS" -D 'PART="show"' -D SHOW_LID=false -D VIDEO_CARD=true -D SOUND_CARD=true $V --imgsize=2000,1300 --camera=105,60,20,62,0,160,300 -o images/case_sound_card.png case.scad >/dev/null 2>&1
echo pictures in case/images
