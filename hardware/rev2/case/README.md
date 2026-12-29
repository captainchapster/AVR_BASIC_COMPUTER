# Rev 2 case: draft

A 3D-printed case for the [Rev 2 board](../README.md): a low wedge, like the home computers of the 80s, 167 × 107 mm, 27 mm high at the front and 51 mm at the back. The keyboard is a separate PS/2 keyboard, so the case only has to hold the board.

It hasn't been printed yet. Measure the few things under "Check before printing" first.

![Front](images/case_front.png)

![Back](images/case_back_right.png)

![Exploded](images/case_exploded.png)

![An expansion card on its posts](images/case_card.png)

![The colour video card's VGA socket through its cover](images/case_video_back.png)

![The sound card stacked on the colour card](images/case_sound_card.png)

## Where everything is

- **Front:** the volume knob, the memory card slot with its CARD / INT switch beside it, and the power light. The front labels are on the chamfer along the top edge.
- **Top:** a recessed reset button, sunk into the top so it's hard to press by accident; the speaker grille; and the name badge with its stripes.
- **The expansion hatch**, at the back of the top. It lifts off to fit an expansion card: the card goes in through it, plugs onto the system bus and screws to four posts (see the [board's README](../README.md#expansion-cards) for a card's size). A card's own sockets come out through the EXPANSION window in the back, which has a cover when no card is fitted. There is room for two cards stacked: the [sound card](../cards/sound/README.md) on the colour video card, on 12 mm posts. The back is 40 mm high inside for them (`BACK_IN`; it was 27 mm with room for one), and the case checks every part on the sound card against the sloping top: the closest, the front screw heads, have 1.3 mm.
- **Back:** power in (9 V), the power switch, the keyboard, the video, and under the expansion window the ISP header (the USBasp plugs in here, with the case closed) and the user port.
- **Sides:** the joystick on the right, and the FTDI serial cable on the left.
- **Vents** over and under the regulator, and under the CPU.

## The parts

| File | What | Print |
|---|---|---|
| `stl/base.stl` | The tray the board screws to | Floor down |
| `stl/lid.stl` | The top and walls | As exported: turned over and tilted so the sloping top lies flat on the bed. No supports |
| `stl/hatch.stl` | The expansion hatch | As exported, top on the bed |
| `stl/plunger.stl` | The reset button's plunger | Flange down |
| `stl/slot_cover.stl` | A plug for the card slot when no card is in | As exported |
| `stl/card_cover.stl` | The cover for the expansion window in the back. A card with sockets of its own needs one with holes for them, made from `card_cover()` in `case.scad` | As exported, flange down |
| `stl/video_cover.stl` | The window's cover for the [colour video card](../cards/colour_video/README.md), with the opening for its VGA socket and jack-screw posts | As exported, flange down |
| `stl/speaker_ring.stl` | The ring that locks the speaker in | Flat |

PLA or PETG, 0.2 mm layers, 3 walls and 20% infill all work. The lid needs a bed of at least 170 × 110 mm. A beige or cream filament gives the 80s look.

**To buy:**
- 4 × M3 × 12 mm self-tapping screws (pan head).
- A 40 mm, 8 Ω speaker, 0.5 to 1 W, no more than 6 mm deep, with a 2-pin JST-XH plug (2.5 mm pitch) on about 15 cm of wire. Not JST-PH, which is smaller and won't fit J9.
- A knob for the volume pot's 6 mm shaft.
- 4 stick-on rubber feet, 12 mm across.

For an expansion card: 4 × M3 × 11 mm brass hex standoffs (female-female) and 8 × M3 × 6 mm screws.

## Putting it together

1. Bend the power LED's legs so that it looks forwards, about 3 mm above the board, lined up with its hole in the front wall. Do this before soldering it.
2. Put the board on the base's four posts, and stand the plunger on the reset button, flange down.
3. Lay the speaker face down under the lid's grille, between the six small ribs. Put the retaining ring on the back of its rim, with its tabs between the three hooked posts, and turn it about 30° by its two grips until the tabs are under the hooks. Plug the speaker's wires into J9.
4. Put the lid on. It goes on from above, and its tube slides down over the plunger. The connectors that come through the walls (joystick, FTDI pins, switches, volume shaft) sit in slots that are open at the bottom.
5. Turn it over and drive the four screws up through the base and the board's mounting holes into the lid. This clamps the board between the two halves.
6. Put the hatch in place, push the expansion window's cover in from behind, then fit the knob and the feet.

**The expansion card's posts** screw into H5-H8 from under the main board, so fit the four standoffs when you build it (or open the case once to add them later). The screw heads sit in the gap between the board and the base. After that, a card goes in through the hatch: plug it onto the bus, screw it to the standoffs, and swap the window's cover for the card's own.

## Check before printing

1. **Your memory cards.** The slot is 24 mm wide and 8 mm tall (`CARD_W`, `CARD_H` at the top of `case.scad`), and the card slides in flat with its header pointing into the socket. I don't know what your cards look like, so measure one and change those two numbers.
2. **The heights of the holes in the back and sides.** The keyboard and video sockets have no 3D model in KiCad, so I used typical datasheet heights. The joystick port's height comes from KiCad's model, and the volume pot's from its datasheet. All of them are settings at the top of `case.scad`. Check them against the parts you buy.
3. **The speaker:** it clears the parts under it by 4 mm. A deeper speaker needs `SPEAKER_H` changed, and a speaker whose front rim isn't 1.8 mm thick needs `SPEAKER_RIM` changed, or the ring won't lock it tight. `case.scad` prints a warning if anything is too close.

## How it's made

Everything comes from `case.scad` in OpenSCAD. It reads `board.scad`, which `tools/gen_case_data.py` writes from the KiCad board: every part's outline, its height (from its 3D model where KiCad has one) and the centre of its pins. So the holes follow the board when parts move. When you render it, OpenSCAD prints a warning for any part that comes within 1.5 mm of the top.

```sh
OPENSCAD="C:/Program Files/OpenSCAD/openscad.com" sh ../tools/case_all.sh
```

This regenerates `board.scad`, the STL files and the pictures, and checks that each part is a single solid. Open `case.scad` in OpenSCAD to look around it, or set `PART` to see one part on its own.
