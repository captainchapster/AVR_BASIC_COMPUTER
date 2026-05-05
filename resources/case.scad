// AVR BASIC Computer Case
// ATmega 1284p PCB: 89.53 × 53.52 mm
// Open in OpenSCAD → F6 (render) → Export STL
// Or: openscad -o avr_case_base.stl avr_case.scad -D 'PART="base"'
//              openscad -o avr_case_lid.stl  avr_case.scad -D 'PART="lid"'

PART = "base"; // "base" or "lid"

// ── Parameters ────────────────────────────────────────────────────────────────
BW   = 89.53;   // PCB width
BH   = 53.52;   // PCB height
CLR  = 0.75;    // XY clearance per side
IW   = BW + 2*CLR;  // inner cavity X
IH   = BH + 2*CLR;  // inner cavity Y

WALL = 2.5;
FLOOR= 2.5;
CBOT = 4.0;     // clearance below board
PCB_T= 1.6;
CTOP = 22.0;    // clearance above board
BASE_H = FLOOR + CBOT + PCB_T + CTOP; // 30.1

OW = IW + 2*WALL;   // 96.03
OH = IH + 2*WALL;   // 60.02

board_z = FLOOR + CBOT;  // 6.5

// Standoffs
M2_D  = 2.2;    // M2 clearance bore diameter
CB_D  = 4.5;    // counterbore diameter
CB_Z  = 1.6;    // counterbore depth
SO_OD = 5.0;    // standoff outer diameter
SO_H  = CBOT;   // standoff height

// Lid
CEIL  = 2.0;
LIP   = 1.5;
LIP_C = 0.3;    // lip clearance

// Port baseline: 1.1mm above board bottom
PORT_ZLO = board_z + 1.1;  // 7.6

// DC Barrel Jack
BARREL_CX = 19.6 + WALL + CLR;
BARREL_W  = 12.0;
BARREL_H  = 14.06;

// PS/2
PS2_CX = 41.9 + WALL + CLR;
PS2_W  = 16.0;
PS2_H  = 14.06;

// RCA
RCA_CX = 70.35 + WALL + CLR;
RCA_R  = 7.0;
RCA_CZ = 15;

// Memory expansion header (left wall)
HEADER_CY = 24.89;   // Y centre in case coords
HEADER_W  = 16.0;    // cutout width (Y axis) 
HEADER_CZ = 12.60;   // Z centre
HEADER_H  = 6.0;    // cutout height (Z axis) 

// Mounting holes (board-relative → case coords)
MH = [
    [2.92,  3.10],
    [86.11, 3.10],
    [86.11, 50.22],
    [3.05,  50.22]
];
function mhx(i) = WALL + CLR + MH[i][0];
function mhy(i) = WALL + CLR + MH[i][1];

// Vents (left wall)
VENT_W = 1.0;   // slit length (runs vertically)
VENT_T = 5.0;   // slit thickness
vent_cols_y = [WALL+CLR+3.5, WALL+CLR+9.5];
vent_rows_z = [
    board_z+PCB_T+2.0, board_z+PCB_T+4.0, board_z+PCB_T+6.0,
    board_z+PCB_T+8.0, board_z+PCB_T+10.0, board_z+PCB_T+12.0,
    board_z+PCB_T+14.0
];

// Decorative groove
GZ0 = BASE_H * 0.62;
GZ1 = GZ0 + 3.0;
GD  = 1.5;

$fn = 64;

// ── Modules ───────────────────────────────────────────────────────────────────

module standoff(cx, cy) {
    // Solid pillar sitting on the floor
    translate([cx, cy, FLOOR])
        cylinder(h=SO_H, d=SO_OD);
}

module base() {
    difference() {
        // ── Outer shell ──────────────────────────────────────────────────────
        union() {
            // Main box (solid, will subtract interior)
            cube([OW, OH, BASE_H]);
            // Standoffs
            for (i = [0:3]) standoff(mhx(i), mhy(i));
        }

        // ── Interior cavity ──────────────────────────────────────────────────
        // Upper zone: full width above standoff tops
        translate([WALL, WALL, FLOOR+SO_H])
            cube([IW, IH, BASE_H]);
        // Lower zone (FLOOR..FLOOR+SO_H): full width minus standoff pillars
        translate([WALL, WALL, FLOOR])
            difference() {
                cube([IW, IH, SO_H+0.01]);
                for (i = [0:3])
                    translate([mhx(i)-WALL, mhy(i)-WALL, -0.05])
                        cylinder(h=SO_H+0.15, d=SO_OD);
            }

        // ── Standoff M2 bores & counterbores ─────────────────────────────────
        for (i = [0:3]) {
            cx = mhx(i); cy = mhy(i);
            translate([cx, cy, -0.05])
                cylinder(h=FLOOR+SO_H+0.1, d=M2_D);
            translate([cx, cy, -0.05])
                cylinder(h=CB_Z+0.05, d=CB_D);
        }

        // ── Port cutouts ─────────────────────────────────────────────────────
        // DC Barrel Jack
        translate([BARREL_CX - BARREL_W/2, -0.05, PORT_ZLO])
            cube([BARREL_W, WALL+0.1, BARREL_H]);

        // PS/2
        translate([PS2_CX - PS2_W/2, -0.05, PORT_ZLO])
            cube([PS2_W, WALL+0.1, PS2_H]);

        // RCA
        translate([RCA_CX, -0.05, RCA_CZ])
            rotate([-90, 0, 0])
            cylinder(h=WALL+0.1, r=RCA_R);
        
        // Memory expansion cartridge header (left wall)
        translate([-0.05, HEADER_CY - HEADER_W/2, HEADER_CZ - HEADER_H/2])
            cube([WALL+0.1, HEADER_W, HEADER_H]);

        // ── Vent holes (left wall) ────────────────────────────────────────────
        for (cy = vent_cols_y)
            for (cz = vent_rows_z)
                translate([-0.05, cy - VENT_T/2, cz - VENT_W/2])
                    cube([WALL+0.1, VENT_T, VENT_W]);

        // ── Decorative groove (front face) ────────────────────────────────────
        translate([-0.05, -0.05, GZ0])
            cube([OW+0.1, GD+0.05, GZ1-GZ0]);
    }
}

module lid() {
    LX0 = WALL + LIP_C;
    LX1 = OW - WALL - LIP_C;
    LY0 = WALL + LIP_C;
    LY1 = OH - WALL - LIP_C;

    difference() {
        union() {
            // Top plate
            cube([OW, OH, CEIL]);
            // Locating lip (hangs below)
            translate([LX0, LY0, -LIP])
                cube([LX1-LX0, LY1-LY0, LIP]);
        }
        // M2 holes through lid
        for (i = [0:3]) {
            cx = mhx(i); cy = mhy(i);
            // Bore
            translate([cx, cy, -LIP-0.05])
                cylinder(h=CEIL+LIP+0.1, d=M2_D);
            // Counterbore at top
            translate([cx, cy, CEIL-CB_Z])
                cylinder(h=CB_Z+0.05, d=CB_D);
        }
    }
}

// ── Render ────────────────────────────────────────────────────────────────────
if (PART == "base") base();
else if (PART == "lid") lid();
else {
    base();
    translate([0, OH+5, 0]) lid();
}
