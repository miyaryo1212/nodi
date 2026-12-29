// Nodi: sleeve-style case, an alternative to the tray + lid + shim of
// case.scad (which stays the default). Two parts:
//
//   cradle - the shim and a block behind the board, in one piece. The
//            board is taped to it; the tape only locates and holds it
//            until the sleeve is on. Print it flat.
//   sleeve - a square tube that is the whole outer skin. It slides on
//            from the tip of the plug. Print it standing on its lip.
//   sleeve_test - the last few mm of the sleeve, to try the fit and the
//            click on a cradle before printing the real one.
//
// Forces along the plug:
//   pulling out - the fingers hold the sleeve; its front lip pulls on the
//            shoulders of the board. Solid contact.
//   pushing in  - the thumb is on the block, which stands proud of the
//            sleeve and pushes on the back edge of the board. Solid contact.
//   gripping only the sides while pushing in - the bump on the block sits
//            in a pocket in the sleeve. This holds up to a limit; it is
//            also how the sleeve comes off again.
//
// The dimensions of the board and shim_t / tape_t / fit come from
// case.scad. Same frame: x across, y from the tip to the back, z up from
// the underside of the shim.
//
// SPDX-License-Identifier: CERN-OHL-P-2.0
include <case.scad>

/* [What to render] */
part = "sleeve_print"; // [sleeve_print, cradle, sleeve, sleeve_test, sleeve_assembly, sleeve_open]

/* [Sleeve] */
// wall of the tube: two lines of 0.45
sleeve_t = 0.9;
// gap to the board and cradle, left and right, each side
sleeve_clr = 0.2;
// the same above and below the cradle
sleeve_clr_z = 0.1;
// front lip, in front of the shoulders of the board (4 layers of 0.2)
lip_t = 0.8;
// gap between lip and shoulders
lip_gap = 0.1;
// gap above the plug where it leaves the lip (the board may be 1.76 thick)
mouth_gap = 0.2;
// rails in the upper corners that keep the board down: reach over its edge
rail_over = 0.3;
// gap between rails and board
rail_gap = 0.2;

/* [Block and latch] */
// gap between the board and the block
block_gap = 0.1;
// length of the block along the plug
block_t = 1.8;
// how far the block stands out of the sleeve, for the thumb
proud = 0.3;
// height of the bump on the block, 0 = no latch (2 layers of 0.2)
latch_h = 0.4;
// width of the bump
latch_w = 4;
// depth of the pocket in the sleeve (one of its two lines)
pocket_d = 0.45;
// length of the test ring
test_l = 5;

/* [Hidden] */
block_y0 = board_l + block_gap;
block_y1 = block_y0 + block_t;
sleeve_y1 = block_y1 - proud;
lip_y1 = tongue_l - lip_gap;
lip_y0 = lip_y1 - lip_t;
cav_z0 = -sleeve_clr_z;
cav_z1 = z_roof;                        // room above the parts as in case.scad
block_top = cav_z1 - sleeve_clr_z;
rail_z = board_top + rail_gap;          // underside of the rails
sleeve_z0 = cav_z0 - sleeve_t;
sleeve_z1 = cav_z1 + sleeve_t;
sleeve_x0 = -sleeve_clr - sleeve_t;
sleeve_x1 = body_w + sleeve_clr + sleeve_t;
latch_flat = 0.3;

// extrude a shape drawn in (x, z) from y0 to y1
module along_plug(y0, y1) {
    translate([0, y1, 0]) rotate([90, 0, 0]) linear_extrude(y1 - y0) children();
}

// extrude a shape drawn in (y, z) across, centred on the board
module across_plug(w) {
    translate([(body_w - w) / 2, 0, 0])
        multmatrix([[0, 0, 1, 0], [1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 0, 1]])
            linear_extrude(w) children();
}

// the bump, seen from the side; 45 degrees on both faces. `grow` widens
// it for the pocket.
module latch_2d(h, grow = 0) {
    len = 2 * latch_h + latch_flat;
    y0 = block_y0;
    polygon([[y0 - grow, 0], [y0 + len + grow, 0],
             [y0 + len + grow - h, h], [y0 - grow + h, h]]);
}

module cradle() {
    linear_extrude(shim_t) {
        board_2d();
        // square corners where the plate meets the block
        translate([0, board_l - rear_round]) square([body_w, rear_round + block_gap + eps]);
    }
    difference() {
        union() {
            translate([0, block_y0, 0]) cube([body_w, block_t, board_top]);
            // narrower above the board, to pass between the rails
            x = rail_over + sleeve_clr;
            translate([x, block_y0, 0]) cube([body_w - 2 * x, block_t, block_top]);
        }
        // take the edge off the corners under the thumb
        for (x = [0, body_w])
            translate([x, block_y1, 0]) rotate(45)
                translate([-proud / sqrt(2), -proud / sqrt(2), -1])
                    cube([proud * sqrt(2), proud * sqrt(2), z_roof + 2]);
    }
    if (latch_h > 0)
        translate([0, 0, block_top - eps]) across_plug(latch_w) latch_2d(latch_h);
}

// the inside of the tube, seen along the plug
module cavity_2d() {
    difference() {
        translate([-sleeve_clr, cav_z0])
            square([body_w + 2 * sleeve_clr, cav_z1 - cav_z0]);
        for (x = [-sleeve_clr - 1, body_w - rail_over])
            translate([x, rail_z]) square([sleeve_clr + rail_over + 1, cav_z1]);
    }
}

module sleeve() {
    difference() {
        along_plug(lip_y0, sleeve_y1)
            offset(r = sleeve_t)
                translate([-sleeve_clr, cav_z0])
                    square([body_w + 2 * sleeve_clr, cav_z1 - cav_z0]);
        along_plug(lip_y1, sleeve_y1 + 1) cavity_2d();
        // the plug
        translate([x0 - fit, lip_y0 - 1, cav_z0])
            cube([tongue_w + 2 * fit, lip_t + 1 + eps, board_top + mouth_gap - cav_z0]);
        // clear the rounded inside corners of the board, as in case.scad
        r = fit + 0.2;
        translate([0, 0, cav_z0])
            linear_extrude(board_top + mouth_gap - cav_z0)
                for (x = [x0 - fit, x0 + tongue_w + fit])
                    translate([x, lip_y1 + eps]) polygon([[-r, 0], [r, 0], [0, -r]]);
        if (latch_h > 0) {
            // pocket for the bump: wider than the bump by the play sideways
            translate([0, 0, cav_z1 - eps])
                across_plug(latch_w + 2 * sleeve_clr + 0.2) latch_2d(pocket_d);
            // bevel on the edge that rides up the bump
            across_plug(body_w - 2 * rail_over)
                polygon([[sleeve_y1 - 0.2, cav_z1 - eps], [sleeve_y1 + eps, cav_z1 - eps],
                         [sleeve_y1 + eps, cav_z1 + 0.2]]);
        }
    }
}

// standing on the lip, plug end down
module sleeve_for_printing(from = lip_y0) {
    translate([0, 0, -from]) rotate([90, 0, 0]) children();
}

module sleeve_test() {
    intersection() {
        sleeve();
        translate([-50, sleeve_y1 - test_l, -50]) cube([100, 100, 100]);
    }
}

if (part == "cradle") {
    cradle();
} else if (part == "sleeve") {
    sleeve_for_printing() sleeve();
} else if (part == "sleeve_test") {
    sleeve_for_printing(sleeve_y1 - test_l) sleeve_test();
} else if (part == "sleeve_print") {
    cradle();
    translate([body_w + 6, 12, 0]) sleeve_for_printing() sleeve();
    translate([body_w + 6, 26, 0]) sleeve_for_printing(sleeve_y1 - test_l) sleeve_test();
} else if (part == "sleeve_assembly") {
    color("orange") cradle();
    board_dummy();
    color("lightblue", 0.4) sleeve();
} else if (part == "sleeve_open") {
    // the sleeve pulled off over the plug
    color("orange") cradle();
    board_dummy();
    color("lightblue") translate([0, -26, 0]) sleeve();
}
