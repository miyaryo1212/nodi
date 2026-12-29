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
// (across, through the middle of the parts), window (level, through the
// thinned part of the roof)
view = "side";
// override the position of the cutting plane (mm); -1 = default
at = -1;

module solid() {
    if (which == "tray") tray();
    if (which == "lid") lid();
    if (which == "shim") shim();
    if (which == "board") translate([0, 0, board_z]) linear_extrude(pcb_t) board_2d();
    if (which == "parts") {
        chips_dummy();
        led_dummy();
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
                    [0, 1, 0, -(at < 0 ? u1_at[1] : at)], [0, 0, 0, 1]]) solid();
    else if (view == "window") // (x, y) at z = at
        translate([0, 0, -(at < 0 ? z_roof + (roof_t - window_t) / 2 : at)]) solid();
    else                       // (x, y) at z = at
        translate([0, 0, -(at < 0 ? board_top + lap_h / 2 : at)]) solid();
}
