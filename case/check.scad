// Cross-sections of the assembled case, for checking the fit without a
// 3D view. Used by `make check`; see check.py.
//
// SPDX-License-Identifier: CERN-OHL-P-2.0
include <sleeve.scad>   // which includes case.scad
part = "none";

// which solid: tray, lid, shim, board, parts; cradle, sleeve; and for the
// "slide" view: tube (sleeve without its lip), lip, tongue
which = "tray";
// which plane: side (along the plug, through the LED), front (across,
// through the front wall), top (level, just above the board), body
// (across, through the middle of the parts), latch (along the plug, through
// the middle), rear (across, through the block), lip
// (across, through the lip of the sleeve), slide (everything seen along
// the plug, not cut: what overlaps here collides while the sleeve goes on)
view = "side";
// override the position of the cutting plane (mm); -1 = default
at = -1;

module solid() {
    if (which == "tray") tray();
    if (which == "lid") lid();
    if (which == "shim") shim();
    if (which == "cradle") cradle();
    if (which == "sleeve") sleeve();
    if (which == "tube") difference() {
        sleeve();
        translate([-50, lip_y0 - 50, -50]) cube([100, 50 + lip_t + eps, 100]);
    }
    if (which == "lip") intersection() {
        sleeve();
        translate([-50, lip_y0 - 1, -50]) cube([100, 1 + lip_t - eps, 100]);
    }
    if (which == "tongue") intersection() {
        union() {
            shim();
            translate([0, 0, board_z]) linear_extrude(pcb_t) board_2d();
        }
        translate([-50, -1, -50]) cube([100, 1 + tongue_l - 2 * eps, 100]);
    }
    if (which == "board") translate([0, 0, board_z]) linear_extrude(pcb_t) board_2d();
    if (which == "parts") {
        // the two tallest things on the board and the LED
        translate([3.6 - 1.5, 16.2 - 1.5, board_top]) cube([3, 3, 1.1]);
        translate([8.6 - 1.45, 15.1 - 0.8, board_top]) cube([2.9, 1.6, parts_h]);
        translate([led_x - 1.1, led_y - 1, board_top]) cube([2.2, 2, 0.84]);
    }
}

projection(cut = view != "slide") {
    if (view == "side")        // (y, z) at x = at
        multmatrix([[0, 1, 0, 0], [0, 0, 1, 0],
                    [1, 0, 0, -(at < 0 ? led_x : at)], [0, 0, 0, 1]]) solid();
    else if (view == "front")  // (x, z) at y = at
        multmatrix([[1, 0, 0, 0], [0, 0, 1, 0],
                    [0, 1, 0, -(at < 0 ? (front_y + tongue_l - fit) / 2 : at)],
                    [0, 0, 0, 1]]) solid();
    else if (view == "body")   // (x, z) at y = at
        multmatrix([[1, 0, 0, 0], [0, 0, 1, 0],
                    [0, 1, 0, -(at < 0 ? 16.2 : at)], [0, 0, 0, 1]]) solid();
    else if (view == "latch")  // (y, z) at x = at
        multmatrix([[0, 1, 0, 0], [0, 0, 1, 0],
                    [1, 0, 0, -(at < 0 ? body_w / 2 : at)], [0, 0, 0, 1]]) solid();
    else if (view == "lip")    // (x, z) at y = at
        multmatrix([[1, 0, 0, 0], [0, 0, 1, 0],
                    [0, 1, 0, -(at < 0 ? lip_y0 + lip_t / 2 : at)],
                    [0, 0, 0, 1]]) solid();
    else if (view == "rear")   // (x, z) at y = at
        multmatrix([[1, 0, 0, 0], [0, 0, 1, 0],
                    [0, 1, 0, -(at < 0 ? block_y0 + 0.6 : at)],
                    [0, 0, 0, 1]]) solid();
    else if (view == "slide")  // (x, z), silhouette
        multmatrix([[1, 0, 0, 0], [0, 0, 1, 0], [0, 1, 0, 0], [0, 0, 0, 1]]) solid();
    else                       // (x, y) at z = at
        translate([0, 0, -(at < 0 ? board_top + lap_h / 2 : at)]) solid();
}
