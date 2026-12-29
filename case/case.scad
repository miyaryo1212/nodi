// Nodi: printed case
//
// Two shells that close around the back of the board, leaving the plug
// free. Made for translucent PETG: the whole case glows, and the roof is
// thinned to a window right above the LED.
//
//   tray  - floor and walls. The board lies in it; its shoulders sit
//           behind the front wall, so pulling the case pulls the board.
//   lid   - roof. Print it upside down (roof on the bed): the window is
//           then the first layers.
//   shim  - plate under the board. Not optional: the board is 1.6 mm,
//           and a USB-A plug is about 2.2 mm from the outside of its
//           shell to the face of its contacts (2.235 nominal). A bare
//           1.6 mm board sits loose in the socket and its contacts may
//           not touch; the shim makes up the difference. Print it flat
//           and stick it under the board with thin double-sided tape
//           (tape_t). The tray is deeper by shim_t + tape_t.
//
// Fit of the plug = pcb_t + tape_t + shim_t, aimed at 2.2 .. 2.3 mm.
// The board comes 1.44 .. 1.76 mm thick (1.6 mm +-10 %), and the printed
// shim is only as exact as the printer's first layer (+-0.05 mm or
// worse), so the thickness of the printed shim now directly sets how the
// plug fits. To tune it: measure the board at the plug and the printed
// shim with calipers, stick them together and measure again. Too loose
// (contacts flicker, plug wobbles): a thicker shim_t; too tight: a
// thinner one. Change shim_t in steps of one layer, reprint shim and tray.
//
// Model frame: y from the tip of the plug to the back, z up, x across from
// the RIGHT edge of the board (seen from above, plug pointing away).
// KiCad and hardware/gen/gen_pcb.py measure x from the LEFT edge: their y
// points down the sheet, so with z towards the viewer their frame is
// left-handed, and this one is right-handed. Using their (x, y) here as it
// is mirrors the board. Take every position from the board through
// from_pcb(), below; `make check` compares the result with the CPL.
//
// SPDX-License-Identifier: CERN-OHL-P-2.0

/* [What to render] */
// "print" lays every part flat, ready to slice
part = "print"; // [print, tray, lid, shim, assembly, section]

/* [Printing] */
// outer walls (0.8 .. 1.2)
wall = 1.2;
// under the board
floor_t = 1.0;
// above the parts
roof_t = 1.0;
// roof left above the LED
window_t = 0.4;
// diameter of the thinned area above the LED
window_d = 3.4;
// gap between board and case, each side
fit = 0.15;
// gap in the joint between tray and lid; smaller = tighter
lap_fit = 0.1;
// height of the ridges that click the lid onto the tray, 0 = none
snap_h = 0.25;
// plate under the board, sets the plug thickness (see the top); 0.6 = 3 layers of 0.2
shim_t = 0.6; // [0.2:0.05:1.0]
// double-sided tape between shim and board
tape_t = 0.1; // [0:0.01:0.2]

/* [Board: keep in step with hardware/gen/gen_pcb.py] */
tongue_w = 12.0;
tongue_l = 13.0;
body_w = 14.0;
body_l = 8.0;
pcb_t = 1.6;
// rounding of the two back corners
rear_round = 1.0;
// inside corner where plug and body meet (left by the milling bit)
shoulder_fillet = 0.5;
// centres of the parts, exactly as in PLACEMENT in gen_pcb.py (x from the
// LEFT edge); only for from_pcb(), never to be used directly
d1_pcb = [3.2, 19.35];    // LED
u1_pcb = [3.6, 16.2];     // MSOP-10
u2_pcb = [8.6, 15.1];     // SOT-23-6
// tallest part on the board (SOT-23-6: 1.45 max)
parts_h = 1.45;

/* [Details] */
// length of plug left outside the case
exposed_l = 12.0;
// air above the tallest part
parts_gap = 0.35;
// height of the joint between tray and lid
lap_h = 1.0;
// gap between the lid's front wall and the top of the board
tongue_gap = 0.1;
// rounding of the outer corners
corner_r = 1.5;

/* [Hidden] */
$fn = 48;
eps = 0.01;
board_l = tongue_l + body_l;
// position on the board (gen_pcb.py) -> model; the only place that does this
function from_pcb(p) = [body_w - p[0], p[1]];
led_x = from_pcb(d1_pcb)[0];
led_y = from_pcb(d1_pcb)[1];
u1_at = from_pcb(u1_pcb);
u2_at = from_pcb(u2_pcb);
x0 = (body_w - tongue_w) / 2;           // side of the plug
board_z = shim_t + tape_t;              // z of the underside of the board
board_top = board_z + pcb_t;            // z of the component side
z_split = board_top;                    // where tray and lid meet
z_roof = board_top + parts_h + parts_gap;   // underside of the roof
lap_w = wall / 2;                       // each half of the joint
front_y = exposed_l;                    // front face of the case
out_x0 = -fit - wall;
out_x1 = body_w + fit + wall;
out_y1 = board_l + fit + wall;

// ---- the board, seen from above --------------------------------------------

module body_2d() {
    hull() {
        translate([0, tongue_l]) square([body_w, eps]);
        for (x = [rear_round, body_w - rear_round])
            translate([x, board_l - rear_round]) circle(rear_round);
    }
}

module board_2d() {
    translate([x0, 0]) square([tongue_w, tongue_l + eps]);
    body_2d();
}

// ---- shared shapes -----------------------------------------------------------

// outline of the case from above
module shell_2d() {
    hull()
        for (x = [out_x0 + corner_r, out_x1 - corner_r],
             y = [front_y + corner_r, out_y1 - corner_r])
            translate([x, y]) circle(corner_r);
}

// the space the board and shim need, with clearance
module board_space_2d() {
    offset(delta = fit) board_2d();
}

// The inside corners of the board are rounded (shoulder_fillet), so the
// corners of the front wall next to the plug are cut back a little: the
// wall then bears on the flat part of the shoulders, not on the rounding.
module slot_relief_2d() {
    r = fit + 0.2;
    for (x = [x0 - fit, x0 + tongue_w + fit])
        translate([x, tongue_l - fit])
            polygon([[-r, 0], [r, 0], [0, -r]]);
}

// A ridge along each side of the tray's inner wall; the lid has the
// matching groove. `grow` makes the shape a little larger for the groove.
module snap_2d(grow = 0) {
    half = 0.3 + grow;
    polygon([[eps, -half], [-snap_h - grow, 0], [eps, half]]);
}

module snaps(grow = 0) {
    if (snap_h > 0) {
        face = lap_w + lap_fit / 2;   // outer face of the tray's inner wall
        zc = z_split + lap_h * 0.55;
        y_mid = tongue_l + body_l / 2;
        len = body_l * 0.6 + 2 * grow;
        for (side = [0, 1])
            translate([side ? out_x1 - face : out_x0 + face,
                       y_mid + len / 2, zc])
                mirror([side, 0, 0])
                    rotate([90, 0, 0])
                        linear_extrude(len) snap_2d(grow);
    }
}

// ---- tray --------------------------------------------------------------------

module tray() {
    difference() {
        union() {
            // floor and full-thickness walls up to the top of the board
            translate([0, 0, -floor_t])
                linear_extrude(floor_t + z_split) shell_2d();
            // inner half of the walls, rising into the lid
            translate([0, 0, z_split - eps])
                linear_extrude(lap_h + eps)
                    intersection() {
                        offset(delta = -lap_w - lap_fit / 2) shell_2d();
                        // not across the front, where the plug comes out
                        translate([out_x0, tongue_l - fit])
                            square([out_x1 - out_x0, out_y1]);
                    }
            snaps();
        }
        // the board
        linear_extrude(z_split + lap_h + 1) {
            board_space_2d();
            slot_relief_2d();
        }
        // the plug leaves through the front wall
        translate([x0 - fit, front_y - 1, 0])
            cube([tongue_w + 2 * fit, 2, z_split + lap_h + 1]);
    }
}

// ---- lid ---------------------------------------------------------------------

module lid() {
    difference() {
        translate([0, 0, z_split])
            linear_extrude(z_roof + roof_t - z_split) shell_2d();
        // room for the parts
        translate([0, 0, z_split - eps])
            linear_extrude(z_roof - z_split + eps)
                intersection() {
                    board_space_2d();
                    translate([out_x0, tongue_l - fit])
                        square([out_x1 - out_x0, out_y1]);
                }
        // recess that takes the tray's inner wall
        translate([0, 0, z_split - eps])
            linear_extrude(lap_h + 0.1 + eps)
                intersection() {
                    offset(delta = -lap_w + lap_fit / 2) shell_2d();
                    translate([out_x0, tongue_l - fit])
                        square([out_x1 - out_x0, out_y1]);
                }
        snaps(0.05);
        // the plug passes under the front wall
        translate([x0 - fit, front_y - 1, z_split - eps])
            cube([tongue_w + 2 * fit, tongue_l - front_y + 1 + eps,
                  tongue_gap + eps]);
        // window above the LED
        translate([led_x, led_y, z_roof - eps])
            cylinder(d = window_d, h = roof_t - window_t + eps);
    }
}

// ---- shim ----------------------------------------------------------------------

module shim() {
    linear_extrude(shim_t) board_2d();
}

// ---- stand-ins, for looking only ----------------------------------------------

// a box centred on `at`, standing on the board
module part_box(at, size) {
    translate([at[0] - size[0] / 2, at[1] - size[1] / 2, board_top]) cube(size);
}

// the two tallest things on the board
module chips_dummy() {
    part_box(u1_at, [3, 3, 1.1]);
    part_box(u2_at, [2.9, 1.6, parts_h]);
}

module led_dummy() {
    part_box([led_x, led_y], [2.2, 2, 0.84]);
}

module board_dummy() {
    color("darkgreen") translate([0, 0, board_z]) linear_extrude(pcb_t) board_2d();
    color("gold") for (x = [3.5, 10.5])
        translate([x - 0.75, 1, board_top]) cube([1.5, 7.5, 0.03]);
    color("gold") for (x = [6, 8])
        translate([x - 0.5, 2, board_top]) cube([1, 6.5, 0.03]);
    color("dimgray") chips_dummy();
    color("white") led_dummy();
}

// ---- what to show --------------------------------------------------------------

lid_h = z_roof + roof_t;

module lid_for_printing() {
    // roof on the bed
    translate([0, 0, lid_h]) rotate([0, 180, 0]) lid();
}

if (part == "tray") {
    translate([0, 0, floor_t]) tray();
} else if (part == "lid") {
    lid_for_printing();
} else if (part == "shim") {
    shim();
} else if (part == "print") {
    translate([0, 0, floor_t]) tray();
    translate([2 * out_x1 + 3, 0, 0]) lid_for_printing();
    translate([-(body_w + 6), 0, 0]) shim();
} else if (part == "assembly") {
    color("lightblue", 0.5) tray();
    color("lightblue", 0.35) lid();
    color("orange") shim();
    board_dummy();
} else if (part == "section") {
    // cut along the plug, through the LED
    difference() {
        union() {
            color("lightblue") tray();
            color("skyblue") lid();
            color("orange") shim();
            board_dummy();
        }
        translate([led_x, -5, -5]) cube([40, 60, 20]);
    }
}
