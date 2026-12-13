// Cross-sections of the assembled case, for checking the fit without a
// 3D view. Used by `make check`; see check.py.
//
// SPDX-License-Identifier: CERN-OHL-P-2.0
include <case.scad>
part = "none";

// which solid: tray, lid, shim, board
which = "tray";
// which plane: side (along the plug, through the LED), front (across,
// through the front wall), top (level, just above the board), body
// (across, through the middle of the parts)
view = "side";
// override the position of the cutting plane (mm); -1 = default
at = -1;

module solid() {
    if (which == "tray") tray();
    if (which == "lid") lid();
    if (which == "shim" && shim_t > 0) shim();
    if (which == "board") translate([0, 0, shim_t]) linear_extrude(pcb_t) board_2d();
    if (which == "parts") {
        // the two tallest things on the board and the LED
        translate([3.6 - 1.5, 16.2 - 1.5, board_top]) cube([3, 3, 1.1]);
        translate([8.6 - 1.45, 15.1 - 0.8, board_top]) cube([2.9, 1.6, parts_h]);
        translate([led_x - 1.1, led_y - 1, board_top]) cube([2.2, 2, 0.84]);
    }
}

projection(cut = true) {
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
    else                       // (x, y) at z = at
        translate([0, 0, -(at < 0 ? board_top + lap_h / 2 : at)]) solid();
}
