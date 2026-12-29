// AVR BASIC COMPUTER Rev 2: the case. A low wedge, as 80s home computers were, in six
// printed parts: the base, the lid, the expansion hatch, the reset plunger, a blanking plate
// for the memory card slot and the cover for the expansion card's window in the back.
//
// Pick what to show or export with PART (openscad -D 'PART="lid"' -o lid.stl case.scad):
//   "assembly" (default) the case closed around the board   "exploded" the parts apart
//   "base" "lid" "hatch" "plunger" "slot_cover" "card_cover" "video_cover" one part, ready to print
//   "show" the printed parts from stl/ put together (quick to draw; EXPLODE = 1 pulls them apart)
//
// The board's parts come from board.scad, which tools/gen_case_data.py writes from the
// KiCad board, so the holes follow the board when it changes.
//
// Coordinates here: x as on the board, y from the FRONT of the case to the back
// (y = 100 - the board's y), z up from the bottom of the base.

include <board.scad>
include <sound_card.scad>

PART = "assembly";
EXPLODE = 0;
VIDEO_CARD = false;   // show(): the colour video card on its posts, with its cover
SOUND_CARD = false;   // show(): the sound card stacked on it
SHOW_LID = true;    // "show" without the lid: the expansion card on its posts

// ---------------------------------------------------------------- settings
WALL     = 2.2;     // wall and lid thickness
GAP      = 1.2;     // board edge to the inside of the walls
STANDOFF = 5.0;     // floor to the underside of the board
FRONT_IN = 16.0;    // room above the board at the front ...
BACK_IN  = 40.0;    // ... and at the back: the top slopes like a wedge, with room for two expansion
                    // cards stacked (the colour card, the sound card on it): 27 was enough for one
BEVEL    = 6.0;     // the chamfer along the front top edge
CORNER   = 4.0;     // radius of the case's corners, seen from above

// The memory card slot. MEASURE YOUR CARDS: these are a guess for a small board with its
// six-pin header along one edge, sliding in flat into the right-angle socket.
CARD_W   = 24.0;    // slot width
CARD_H   = 8.0;     // slot height above the board

// Heights above the board of what passes through the walls (check against the parts bought)
JACK_H   = 11.5;    // DC jack, full face
DIN_Z    = 6.5;     // Mini-DIN keyboard socket, centre
RCA_Z    = 6.5;     // RCA video jack, centre
DSUB_Z   = 6.25;    // joystick D shell, centre (from KiCad's model)
POT_Z    = 6.5;     // volume shaft, centre (Alps RK09K horizontal)
LED_Z    = 3.0;     // power LED, its legs bent so it looks out of the front

SPEAKER_D = 40;     // a 40 mm, 8 ohm speaker under a grille in the top
SPEAKER_H = 6;      // its depth
SPEAKER_AT = [64, 100 - 78];
SPEAKER_RIM = 1.8;  // thickness of the speaker's front rim: the retaining ring sits behind it

// The expansion card (see README.md): its outline on the board, x0 y0 x1 y1 in board mm, and the
// height of its underside above the board (11 mm posts: a 2x10 pin header and an 8.5 mm socket)
CARD = [78, 1, 150, 43];
CARD_LIFT = 11.0;
CARD_T = 1.6;
// The sound card (cards/sound), stacked on the colour card on 12 mm male-female posts: the
// height of its underside above the board. Its outline and parts: sound_card.scad
STACK_POST = 12.0;
SOUND_LIFT = CARD_LIFT + CARD_T + STACK_POST;
SCREW_PILOT = 2.6;  // lid bosses: 2.6 for M3 self-tapping screws, 4.0 for M3 heat-set inserts

$fn = 48;

// ---------------------------------------------------------------- derived sizes
BW = BOARD[0]; BH = BOARD[1]; BT = BOARD[2];
FLOOR = WALL;                       // the floor is as thick as the walls and the top
BB_Z = FLOOR + STANDOFF;            // underside of the board
BT_Z = BB_Z + BT;                   // top of the board: where the lid meets the base
X0 = -GAP - WALL;  X1 = BW + GAP + WALL;     // outside of the walls
Y0 = -GAP - WALL;  Y1 = BH + GAP + WALL;
IX0 = -GAP; IX1 = BW + GAP; IY0 = -GAP; IY1 = BH + GAP;
Z_FRONT = BT_Z + FRONT_IN + WALL;   // outside of the top at the front and back
Z_BACK  = BT_Z + BACK_IN + WALL;
function ztop(y) = Z_FRONT + (Z_BACK - Z_FRONT) * (y - Y0) / (Y1 - Y0);   // outside of the top
function zin(y)  = ztop(y) - WALL;                                        // inside of the top
// the inside of the top, the chamfer at the front included (for the checks)
function zin_real(y) = min(zin(y), ztop(Y0) - BEVEL + (y - Y0) * (ztop(Y0 + BEVEL) - ztop(Y0) + BEVEL) / BEVEL - WALL * 1.42);
SLOPE = atan((Z_BACK - Z_FRONT) / (Y1 - Y0));

function px(r) = part(r)[1];                 // a part's origin, in case coordinates
function py(r) = BH - part(r)[2];
function pin_x(r) = part(r)[6][0];           // the centre of its pins
function pin_y(r) = BH - part(r)[6][1];
function box(r) = let(b = part(r)[4]) [b[0], BH - b[3], b[2], BH - b[1]];   // x0 y0 x1 y1
HOLES = [for (r = ["H1", "H2", "H3", "H4"]) [px(r), py(r)]];

WINDOW_H = zin(IY1) - 1.5 - (BT_Z + CARD_LIFT + CARD_T - 0.5);
// The expansion hatch: over the expansion card
HATCH = [76, BH - 44, 151, IY1];             // x0 y0 x1 y1: the opening in the top

// ---------------------------------------------------------------- shapes
module rrect(x0, y0, x1, y1, r) {
    translate([x0 + r, y0 + r]) offset(r = r) square([x1 - x0 - 2 * r, y1 - y0 - 2 * r]);
}

module profile() {                          // the wedge, seen from the side: y across, z up
    polygon([[Y0, 0], [Y1, 0], [Y1, ztop(Y1)], [Y0 + BEVEL, ztop(Y0 + BEVEL)], [Y0, ztop(Y0) - BEVEL]]);
}

module wedge(inset) {                       // the whole case as a solid, or the space inside it
    intersection() {
        linear_extrude(Z_BACK + 1)
            rrect(X0 + inset, Y0 + inset, X1 - inset, Y1 - inset, max(0.5, CORNER - inset));
        rotate([90, 0, 90]) translate([0, 0, X0 - 1]) linear_extrude(X1 - X0 + 2)
            offset(delta = -inset) profile();
    }
}

module shell() { difference() { wedge(0); wedge(WALL); } }

// On the sloping top: children drawn in the plane of the top at board point (x, y)
module on_top(x, y) { translate([x, y, ztop(y)]) rotate([SLOPE, 0, 0]) children(); }

module label(s, size = 3.2, depth = 0.6) {
    translate([0, 0, -depth]) linear_extrude(depth * 2)
        text(s, size = size, font = "Liberation Sans:style=Bold", halign = "center", valign = "center");
}
module front_label(x, z, s, size = 2.6) { translate([x, Y0, z]) rotate([90, 0, 0]) label(s, size); }
BEVEL_ANGLE = atan2(ztop(Y0 + BEVEL) - (ztop(Y0) - BEVEL), BEVEL);
module bevel_label(x, s, size = 2.4) {          // on the chamfer along the front top edge
    translate([x, Y0 + BEVEL / 2, (ztop(Y0) - BEVEL + ztop(Y0 + BEVEL)) / 2]) rotate([BEVEL_ANGLE, 0, 0]) label(s, size);
}
module back_label(x, z, s, size = 2.6)  { translate([x, Y1, z]) rotate([90, 0, 180]) label(s, size); }
module right_label(y, z, s, size = 2.6) { translate([X1, y, z]) rotate([90, 0, 90]) label(s, size); }
module left_label(y, z, s, size = 2.6)  { translate([X0, y, z]) rotate([90, 0, -90]) label(s, size); }

// A hole through a wall: front/back walls are along x, left/right along y.
// From z0 to z1 above the board; a notch when it starts at the board, so the lid slides on.
module front_cut(x0, x1, z0, z1) { translate([x0, Y0 - 1, BT_Z + z0]) cube([x1 - x0, WALL + GAP + 1.5, z1 - z0]); }
module back_cut(x0, x1, z0, z1)  { translate([x0, IY1 - 0.5, BT_Z + z0]) cube([x1 - x0, WALL + 1.5, z1 - z0]); }
module right_cut(y0, y1, z0, z1) { translate([IX1 - 0.5, y0, BT_Z + z0]) cube([WALL + 1.5, y1 - y0, z1 - z0]); }
module left_cut(y0, y1, z0, z1)  { translate([X0 - 1, y0, BT_Z + z0]) cube([WALL + GAP + 1.5, y1 - y0, z1 - z0]); }
module front_hole(x, z, d) { translate([x, Y0 - 1, BT_Z + z]) rotate([-90, 0, 0]) cylinder(d = d, h = WALL + GAP + 1.5); }
module back_hole(x, z, d)  { translate([x, IY1 - 0.5, BT_Z + z]) rotate([-90, 0, 0]) cylinder(d = d, h = WALL + 1.5); }

module cutouts() {
    // back, left to right: power in, power switch, keyboard, video, the expansion slot
    jb = box("J1");  back_cut(jb[0] + 0.3, jb[2] - 0.3, -0.2, JACK_H);
    sw = box("SW2"); back_cut(sw[0] + 2.0, sw[2] - 1.0, -0.2, 5.2);
    back_hole(pin_x("J3"), DIN_Z, 13.5);
    back_hole(pin_x("J2"), RCA_Z, 11.0);
    // the window for the expansion card's own sockets, above the card
    translate([CARD[0] + 1, IY1 - 0.5, BT_Z + CARD_LIFT + CARD_T - 0.5]) cube([CARD[2] - CARD[0] - 2, WALL + 1.5, WINDOW_H]);
    // the user port and the ISP header: their plugs go in from behind
    j11 = box("J11"); back_cut(j11[0] + 0.8, j11[2] - 0.8, -0.2, 4.5);
    j8 = box("J8");   back_cut(j8[0] + 1.2, j8[2] - 1.2, -0.2, 9.8);
    // right: the joystick's D shell (its flange sits against the inside of the wall)
    right_cut(pin_y("J4") - 10.5, pin_y("J4") + 10.5, -0.2, DSUB_Z + 6.0);
    // left: the FTDI cable plugs onto the serial pins
    j7 = box("J7"); left_cut(j7[1], j7[3], -0.2, 4.5);
    // front: volume shaft, memory card slot, INT/CARD switch, power LED
    front_hole(pin_x("RV1"), POT_Z, 7.5);
    translate([0, 0, 0]) front_cut(pin_x("RV1") - 3.75, pin_x("RV1") + 3.75, -0.2, POT_Z);  // so the lid slides on
    front_cut(pin_x("J5") - CARD_W / 2, pin_x("J5") + CARD_W / 2, -0.2, CARD_H);
    s3 = box("SW3"); front_cut(s3[0] + 1.6, s3[0] + 9.4, -0.2, 5.2);
    front_hole(pin_x("D2"), LED_Z, 3.3);
}

// Where the lid's labels go
module labels() {
    zb = BT_Z + 15.5;
    back_label((box("J1")[0] + box("J1")[2]) / 2, zb, "9V DC", 2.3);
    back_label((box("SW2")[0] + box("SW2")[2]) / 2 + 1.5, BT_Z + 8.0, "POWER", 2.0);
    back_label(pin_x("J3"), zb, "KEYBOARD", 2.3);
    back_label(pin_x("J2"), zb, "VIDEO", 2.3);

    right_label(pin_y("J4"), BT_Z + 16, "JOYSTICK");
    left_label((box("J7")[1] + box("J7")[3]) / 2, BT_Z + 9, "SERIAL");
    bevel_label(pin_x("RV1"), "VOLUME");
    bevel_label(pin_x("J5") + 1, "MEMORY CARD", 2.2);
    bevel_label((box("SW3")[0] + box("SW3")[2]) / 2 - 2.5, "CARD INT", 2.0);
    bevel_label(pin_x("D2"), "POWER");
    on_top(pin_x("SW1"), pin_y("SW1") + 9.5) label("RESET", 2.6);
    // the badge, in front of the hatch, with four stripes under it
    on_top(122, 44) label("AVR BASIC COMPUTER", 5.2);
    for (i = [0:3]) on_top(122, 37 - i * 2.4) translate([-33, -0.6, -0.6]) cube([66, 1.2, 1.2]);
}

// ---------------------------------------------------------------- the base
module base() {
    difference() {
        union() {
            intersection() {
                shell();
                translate([X0 - 1, Y0 - 1, 0]) cube([X1 - X0 + 2, Y1 - Y0 + 2, BT_Z]);
            }
            for (h = HOLES) translate([h[0], h[1], 0]) cylinder(d = 7.5, h = BB_Z);   // standoffs
        }
        for (h = HOLES) translate([h[0], h[1], 0]) {
            translate([0, 0, -1]) cylinder(d = 3.4, h = BB_Z + 2);        // M3 screw, from below
            translate([0, 0, -1]) cylinder(d = 6.4, h = 4);               // its head, sunk in
        }
        cutouts();
        // vents in the floor, under the regulator and the CPU
        for (i = [0:5]) translate([px("U2") - 4 + i * 3, BH - 36, -1]) cube([1.6, 16, FLOOR + 2]);
        for (i = [0:9]) translate([62 + i * 4, BH - 52, -1]) cube([1.6, 12, FLOOR + 2]);
        // pockets for stick-on rubber feet
        for (f = [[14, 14], [BW - 14, 14], [14, BH - 14], [BW - 14, BH - 14]])
            translate([f[0], f[1], -1]) cylinder(d = 12.5, h = 1.6);
        // labels on the back, under the lid
        back_label((box("J11")[0] + box("J11")[2]) / 2, BT_Z - 4.2, "USER PORT", 2.3);
        back_label((box("J8")[0] + box("J8")[2]) / 2, BT_Z - 4.2, "ISP", 2.3);
        // the underside: name and the screws
        translate([BW / 2, BH / 2, 0.4]) rotate([0, 180, 0]) label("AVR BASIC COMPUTER  REV 2", 4);
    }
}

// ---------------------------------------------------------------- the lid
module boss(h) { translate([h[0], h[1], BT_Z]) cylinder(d = 7.0, h = zin(h[1]) - BT_Z + 0.5); }

module lid_solid() {
    difference() {
        union() {
            intersection() {
                shell();
                translate([X0 - 1, Y0 - 1, BT_Z]) cube([X1 - X0 + 2, Y1 - Y0 + 2, Z_BACK + 1]);
            }
            intersection() { union() { for (h = HOLES) boss(h); } wedge(0.6); }   // inside the case only
            // the ledge the hatch rests on
            intersection() { hatch_prism(2.5); band(WALL - 0.1, WALL + 1.6); }
            speaker_holder();
            // the plunger's guide tube
            intersection() {
                translate([pin_x("SW1"), pin_y("SW1"), BT_Z + 7.5]) cylinder(d = 8.4, h = Z_BACK);
                below_top();
            }
        }
        for (h = HOLES) translate([h[0], h[1], BT_Z - 1]) cylinder(d = SCREW_PILOT, h = 12);
        hatch_prism(0);                                                   // the hatch opening
        cutouts();
        labels();
        // speaker grille: slots across the top
        for (i = [-3:3]) on_top(SPEAKER_AT[0], SPEAKER_AT[1] + i * 4.6)
            translate([0, 0, -5]) linear_extrude(10)
                offset(r = 0.9) square([sqrt(pow(SPEAKER_D * 0.42, 2) - pow(i * 4.6, 2)) * 2 - 1.8, 0.2], center = true);
        // vents over the regulator
        for (i = [0:5]) on_top(px("U2") - 6 + i * 3.2, py("U2") + 10)
            translate([0, 0, -5]) linear_extrude(10) square([1.6, 18], center = true);
        // reset: a recess in the top, the plunger inside it, so it is hard to press by accident
        on_top(pin_x("SW1"), pin_y("SW1")) translate([0, 0, -2]) cylinder(d = 10, h = 5);
        translate([pin_x("SW1"), pin_y("SW1"), BT_Z]) cylinder(d = 5.3, h = Z_BACK);
        // the finger notch to lift the hatch
        on_top((HATCH[0] + HATCH[2]) / 2, HATCH[1]) translate([0, 0, -1.2]) scale([2, 1, 1]) cylinder(d = 9, h = 5);
    }
}
module lid() { lid_solid(); }

// The speaker is held by a twist-lock, like a bayonet lens mount: three hooked posts under the
// top, and a printed retaining ring (PART "speaker_ring") on the back of the speaker's rim whose
// three tabs turn under the hooks. Nothing has to bend. Everything is drawn in the plane of the
// sloping top (z = 0 its outside, -WALL its inside), as the speaker lies flat against it.
module sector(a, w, r) { polygon([[0, 0], for (s = [-w / 2 : w / 8 : w / 2]) [r * cos(a + s), r * sin(a + s)]]); }
module annulus(r0, r1) { difference() { circle(r = r1); circle(r = r0); } }
SPK_R = SPEAKER_D / 2;
RING_T = 1.2;                                   // the retaining ring's thickness
LUG_TOP = -(WALL + SPEAKER_RIM + RING_T + 0.2); // the hooks' upper face, just under the ring's tabs
POSTS = [90, 210, 330];                         // where the posts are, degrees
module speaker_holder() {
    on_top(SPEAKER_AT[0], SPEAKER_AT[1]) {
        for (a = POSTS) {
            // the post, from the inside of the top down past the ring
            translate([0, 0, LUG_TOP - 1.2]) linear_extrude(-LUG_TOP + 1.2 - WALL + 0.3)
                intersection() { sector(a, 24, SPK_R + 6); annulus(SPK_R + 3.0, SPK_R + 4.6); }
            // its hook, reaching in over the ring's tab; turning the ring slides the tab under it
            translate([0, 0, LUG_TOP - 1.2]) linear_extrude(1.2)
                intersection() { sector(a, 24, SPK_R + 6); annulus(SPK_R + 1.2, SPK_R + 4.6); }
        }
        // six small ribs that centre the speaker, above the ring
        for (a = [30 : 60 : 330]) translate([0, 0, -(WALL + SPEAKER_RIM - 0.3)]) linear_extrude(SPEAKER_RIM - 0.3 + 0.3)
            intersection() { sector(a, 6, SPK_R + 3); annulus(SPK_R + 0.3, SPK_R + 1.0); }
    }
}
module speaker_ring() {             // flat, to print: it lies on the back of the speaker's rim
    linear_extrude(RING_T) {
        annulus(SPK_R - 2.5, SPK_R + 0.6);
        for (a = POSTS) intersection() { sector(a + 30, 20, SPK_R + 6); annulus(SPK_R, SPK_R + 2.7); }   // the tabs
    }
    for (a = [0, 180]) rotate(a) translate([SPK_R - 1.9, -2, RING_T]) cube([1.6, 4, 2.5]);            // grips to turn it
}

// Depth below the outside of the top: band(a, b) is the part of the case from a to b mm under it
module outside() { difference() { translate([X0 - 5, Y0 - 5, -5]) cube([X1 - X0 + 10, Y1 - Y0 + 10, Z_BACK + 20]); wedge(0); } }
module band(a, b) {
    intersection() {
        wedge(0);
        difference() { translate([0, 0, -b]) outside(); translate([0, 0, -a]) outside(); }
    }
}
module top_slab() { band(0, WALL); }
module below_top() { translate([0, 0, -WALL + 0.3]) wedge(0); }   // the space under the inside of the top
// The hatch opening, grown by g mm at the front and sides (the back is always the wall)
module hatch_prism(g) {
    translate([HATCH[0] - g, HATCH[1] - g, -1]) cube([HATCH[2] - HATCH[0] + 2 * g, HATCH[3] - HATCH[1] + g, Z_BACK + 5]);
}

// ---------------------------------------------------------------- the hatch
module hatch_plate(c) {             // the opening, c mm smaller all round
    translate([HATCH[0] + c, HATCH[1] + c, -1]) cube([HATCH[2] - HATCH[0] - 2 * c, HATCH[3] - HATCH[1] - 2 * c, Z_BACK + 5]);
}
module hatch() {
    difference() {
        union() {
            intersection() { top_slab(); hatch_plate(0.25); }
            // a skirt just inside the opening, at the front and sides, that keeps it in place
            intersection() {
                difference() {
                    hatch_plate(0.25);
                    hatch_plate(1.45);
                    translate([HATCH[0] - 5, HATCH[3] - 8, -1]) cube([HATCH[2] - HATCH[0] + 10, 20, Z_BACK + 5]);
                }
                band(WALL - 0.1, WALL + 2.5);
            }
        }
        labels();
        on_top((HATCH[0] + HATCH[2]) / 2, HATCH[1] + 22) label("EXPANSION", 3.6);
    }
}

// ---------------------------------------------------------------- the reset plunger
// It stands on the button, flange down, and the lid's guide tube slides over it
PL_TOP = ztop(pin_y("SW1")) - 2.0 - 0.6;     // 0.6 below the floor of the recess
PL_BOT = BT_Z + part("SW1")[5] + 0.3;        // just above the button
module plunger() {
    cylinder(d = 4.8, h = PL_TOP - PL_BOT);
    cylinder(d = 7.6, h = 1.2);
}

// ---------------------------------------------------------------- the card slot cover
// For when no card is fitted: keeps dust out of the socket
module slot_cover() {
    cube([CARD_W - 0.4, WALL + GAP, CARD_H - 0.4]);
    translate([-1.5, -1.2, -1.5]) cube([CARD_W - 0.4 + 3, 1.2, CARD_H - 0.4 + 3]);
}

// ---------------------------------------------------------------- the expansion window's cover
// It pushes into the window in the back from outside. A card with its own sockets needs a cover
// with holes for them: copy this and add them.
module card_cover(text = "EXPANSION", text_x = undef) {
    w = CARD[2] - CARD[0] - 2; h = WINDOW_H;
    difference() {
        union() {
            translate([0.2, 0, 0.2]) cube([w - 0.4, WALL, h - 0.4]);
            translate([-1.5, WALL, -1.5]) cube([w + 3, 1.2, h + 3]);              // the flange outside
            for (x = [w * 0.25, w * 0.75]) translate([x - 4, -0.8, h - 0.2]) cube([8, 0.8 + WALL * 0.5, 0.5]);  // catches
        }
        translate([is_undef(text_x) ? w / 2 : text_x, WALL + 1.2, h / 2]) rotate([90, 0, 180]) label(text, 3.2, 0.5);
    }
}

// The colour video card's VGA socket (cards/colour_video; a DE-15 HD, the DE-9's shell): its centre, from the card's left edge, and the
// height of the middle of its shell above the card. Its flange sits against the inside of the cover.
VIDEO_DSUB = [41.6, 6.25];
// Its cover: one opening for the plug's D shroud and the two jack-screw posts. A plug's face stops on
// the posts, 4.8 mm out from the flange, so it mates fully through the 3.4 mm of cover.
module video_cover() {
    x = CARD[0] + VIDEO_DSUB[0] - (CARD[0] + 1); z = 0.5 + VIDEO_DSUB[1];
    difference() {
        card_cover("VGA", 62);
        translate([x, -2, z]) rotate([-90, 0, 0]) linear_extrude(WALL + 5) {
            offset(r = 1.5) square([20 - 3, 11 - 3], center = true);       // the plug's shroud
            for (s = [-1, 1]) translate([s * 12.5, 0]) circle(d = 6, $fn = 32);   // the posts
            square([25, 4], center = true);
        }
    }
}

// ---------------------------------------------------------------- the board, for looking at
module board_model() {
    color("#1d5a3a") translate([0, 0, BB_Z]) linear_extrude(BT) rrect(0, 0, BW, BH, 3);
    for (p = PARTS) if (p[5] > 0) {
        b = p[4];
        tall = p[5] > 9;
        color(tall ? "#333333" : "#555555")
            translate([b[0] + 0.4, BH - b[3] + 0.4, BT_Z]) cube([b[2] - b[0] - 0.8, b[3] - b[1] - 0.8, p[5]]);
    }
    color("#999999") translate([SPEAKER_AT[0], SPEAKER_AT[1], zin(SPEAKER_AT[1]) - SPEAKER_H]) cylinder(d = SPEAKER_D, h = SPEAKER_H - 0.5);
}
module card_model() {               // an expansion card, on its posts
    c = [CARD[0], BH - CARD[3], CARD[2], BH - CARD[1]];
    color("#2f5d8a") translate([c[0], c[1], BT_Z + CARD_LIFT]) linear_extrude(CARD_T) rrect(c[0] - c[0], 0, c[2] - c[0], c[3] - c[1], 2);
    color("#222222") translate([pin_x("J10") - 2.6, pin_y("J10") - 12.7, BT_Z + 2.5]) cube([5.2, 25.4, CARD_LIFT - 2.5]);   // its socket
    for (r = ["H5", "H6", "H7", "H8"]) color("#c8a040") translate([px(r), py(r), BT_Z]) cylinder(d = 5.5, h = CARD_LIFT, $fn = 6);
    color("#333333") translate([c[0] + 10, c[1] + 6, BT_Z + CARD_LIFT + CARD_T]) cube([52, 15, 6.5]);    // a DIP-40 in its socket
    if (VIDEO_CARD) {                // the colour video card's VGA socket: body, flange, shell
        x = CARD[0] + VIDEO_DSUB[0]; top = BT_Z + CARD_LIFT + CARD_T;
        color("#222222") translate([x - 15.4, IY1 - 8.9, top]) cube([30.8, 8.5, 12.5]);
        color("#aaaaaa") translate([x - 15.4, IY1 - 0.4, top]) cube([30.8, 0.4, 12.5]);
        color("#cccccc") translate([x, IY1, top + VIDEO_DSUB[1]]) rotate([-90, 0, 0]) linear_extrude(6.1) square([16.3, 7.9], center = true);
    }
}

module sound_card_model() {         // the sound card on 12 mm posts over the colour card
    z = BT_Z + SOUND_LIFT;
    function at(x, y) = [CARD[0] + x, BH - (CARD[1] + y)];
    color("#2f6a4a") translate([0, 0, z]) linear_extrude(CARD_T) polygon([for (q = SOUND_CARD_OUTLINE) at(q[0], q[1])]);
    for (p = SOUND_CARD_PARTS) if (p[5] > 0 && p[0][0] != "H") {
        b = p[4]; a = at(b[0], b[3]);
        color(p[0][0] == "U" ? "#333333" : "#777777")
            translate([a[0] + 0.4, a[1] + 0.4, z + CARD_T]) cube([b[2] - b[0] - 0.8, b[3] - b[1] - 0.8, p[5]]);
    }
    j = SOUND_CARD_PARTS[search(["J1"], SOUND_CARD_PARTS)[0]][4]; ja = at(j[0], j[3]);   // its socket, underneath
    color("#222222") translate([ja[0] + 0.3, ja[1] + 0.3, z - 8.5]) cube([j[2] - j[0] - 0.6, j[3] - j[1] - 0.6, 8.5]);
    for (r = ["H5", "H6", "H7", "H8"]) {
        color("#c8a040") translate([px(r), py(r), BT_Z + CARD_LIFT + CARD_T]) cylinder(d = 5.5, h = STACK_POST, $fn = 6);
        color("#bbbbbb") translate([px(r), py(r), z + CARD_T]) cylinder(d = 5.6, h = 2.1);
    }
}

// ---------------------------------------------------------------- checks, printed to the console
for (p = PARTS) if (p[5] > 0) {
    // the volume pot's outline includes its shaft, which goes through the front wall: its body
    // starts at board y 96.3
    y_front = p[0] == "RV1" ? BH - 96.3 : BH - p[4][3];
    room = zin_real(max(y_front, IY0)) - (BT_Z + p[5]);
    if (room < 1.5) echo(str("CHECK: ", p[0], " is ", room, " mm under the top"));
}
under = [for (p = PARTS) let(b = p[4], cx = (b[0] + b[2]) / 2, cy = BH - (b[1] + b[3]) / 2)
         if (norm([cx - SPEAKER_AT[0], cy - SPEAKER_AT[1]]) < SPEAKER_D / 2 + 3) p[5]];
echo(str("speaker: ", zin(SPEAKER_AT[1]) - SPEAKER_H - BT_Z - max(under), " mm above the tallest part under it"));
// the sound card's parts, each at its front edge (card coordinates: on the board at CARD[0], CARD[1])
sound_room = [for (p = SOUND_CARD_PARTS) if (p[5] > 0)
              [zin_real(BH - (CARD[1] + p[4][3])) - (BT_Z + SOUND_LIFT + CARD_T + p[5]), p[0]]];
for (r = sound_room) if (r[0] < 1.0) echo(str("CHECK: sound card ", r[1], " is ", r[0], " mm under the top"));
echo(str("sound card: ", min([for (r = sound_room) r[0]]), " mm under the top at the closest (",
         sound_room[search(min([for (r = sound_room) r[0]]), sound_room, 1, 0)[0]][1], ")"));
echo(str("expansion card: ", zin(BH - CARD[3]) - (BT_Z + CARD_LIFT + CARD_T), " mm for parts on it at its front edge, ",
         zin(BH - CARD[1]) - (BT_Z + CARD_LIFT + CARD_T), " at the back; window ", WINDOW_H, " mm tall"));
echo(str("plunger length ", PL_TOP - PL_BOT, " mm; case ", X1 - X0, " x ", Y1 - Y0, " mm, ",
         Z_FRONT, " mm high at the front, ", Z_BACK, " at the back"));

// ---------------------------------------------------------------- what to show
BEIGE = "#d9cfb4"; DARK = "#8a7f6a";
// Printing: the lid and the hatch are turned over and tilted so that the sloping top lies flat on the
// bed, and they print with no supports. unprint() puts a printed part back where it goes.
PRINT_Z = (Z_FRONT - Y0 * tan(SLOPE)) * cos(SLOPE);
module print_flat() { translate([0, 0, PRINT_Z]) rotate([180, 0, 0]) rotate([-SLOPE, 0, 0]) children(); }
module unprint() { rotate([SLOPE, 0, 0]) rotate([180, 0, 0]) translate([0, 0, -PRINT_Z]) children(); }
module from_stl(name) { import(str("stl/", name, ".stl"), convexity = 10); }
module show() {
    e = EXPLODE;
    color(BEIGE) from_stl("base");
    translate([0, 0, e * 30]) board_model();
    if (SHOW_LID) translate([0, 0, e * 70]) {
        color(BEIGE) unprint() from_stl("lid");
        color(DARK) translate([0, 0, e * 25]) unprint() from_stl("hatch");
        color(DARK) translate([pin_x("SW1"), pin_y("SW1"), PL_BOT - e * 40]) from_stl("plunger");
    }
    translate([0, 0, e * 50]) card_model();
    if (SOUND_CARD) translate([0, 0, e * 65]) sound_card_model();
    if (SHOW_LID) color(DARK) translate([0, 0, e * 60]) on_top(SPEAKER_AT[0], SPEAKER_AT[1])
        translate([0, 0, -(WALL + SPEAKER_RIM + RING_T)]) rotate(-30) speaker_ring();
    color(DARK) translate([CARD[0] + 1, IY1 + e * 30, BT_Z + CARD_LIFT + CARD_T - 0.5])
        if (VIDEO_CARD) from_stl("video_cover_placed"); else card_cover();
    // a knob on the volume shaft and a memory card in its slot, for the look of it
    color("#2b2b2b") translate([pin_x("RV1"), Y0 - 9 - e * 20, BT_Z + POT_Z + e * 30]) rotate([-90, 0, 0]) cylinder(d = 14, h = 9);
    color("#3a6ea5") translate([pin_x("J5") - 11, Y0 - 14 - e * 40, BT_Z + 1.2 + e * 30]) cube([22, 22, 1.6]);
}
if (PART == "base") base();
else if (PART == "show") show();
else if (PART == "lid") print_flat() lid();
else if (PART == "hatch") print_flat() hatch();
else if (PART == "plunger") plunger();
else if (PART == "slot_cover") rotate([90, 0, 0]) slot_cover();
else if (PART == "speaker_holder") speaker_holder();   // just the twist-lock's posts, to look at
else if (PART == "speaker_ring") speaker_ring();
else if (PART == "speaker_view") intersection() {      // the speaker locked in, seen from inside the lid
    union() {
        color(BEIGE) unprint() from_stl("lid");
        on_top(SPEAKER_AT[0], SPEAKER_AT[1]) {
            color("#777777") translate([0, 0, -WALL - SPEAKER_RIM]) linear_extrude(SPEAKER_RIM) annulus(SPK_R - 4, SPK_R);
            color("#999999") translate([0, 0, -WALL - SPEAKER_H]) cylinder(r = SPK_R - 4, h = SPEAKER_H);
            color("#3a6ea5") translate([0, 0, -(WALL + SPEAKER_RIM + RING_T)]) rotate(-30) speaker_ring();
        }
    }
    translate([SPEAKER_AT[0] - 30, SPEAKER_AT[1] - 30, 0]) cube([60, 60, 60]);
}
else if (PART == "card_cover") translate([0, 0, WALL + 1.2]) rotate([-90, 0, 0]) card_cover();   // flange down
else if (PART == "video_cover") translate([0, 0, WALL + 1.2]) rotate([-90, 0, 0]) video_cover(); // flange down
else if (PART == "video_cover_placed") video_cover();          // as it sits, for show()
else if (PART == "exploded") {
    color(BEIGE) base();
    board_model();
    color(BEIGE) translate([0, 0, 45]) lid();
    color(DARK) translate([0, 0, 75]) hatch();
    color(DARK) translate([pin_x("SW1"), pin_y("SW1"), PL_BOT + 30]) plunger();
} else {
    color(BEIGE) base();
    board_model();
    color(BEIGE) lid();
    color(DARK) hatch();
    color(DARK) translate([pin_x("SW1"), pin_y("SW1"), PL_BOT]) plunger();
}
