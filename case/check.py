#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-P-2.0
"""Checks on the case that need no 3D view and no printer.

    python3 check.py [--shim 0.6] [--out build]

1. The board dimensions in case.scad equal those in hardware/gen/gen_pcb.py.
2. Cross-sections of tray, lid, board and parts (OpenSCAD projection) are
   written as SVG pictures, and the solids are tested for overlap: no part
   of the case may occupy the same space as the board or its components,
   and tray and lid may not overlap each other.
"""

import argparse
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OPENSCAD = os.environ.get("OPENSCAD", "openscad")
COLORS = {"tray": "#5b9bd5", "lid": "#9dc3e6", "board": "#2e7d32",
          "parts": "#555555", "shim": "#f4a742"}


def scad_values(path):
    text = open(path).read()
    return {k: float(v) for k, v in
            re.findall(r"^(\w+)\s*=\s*(-?[\d.]+)\s*;", text, re.M)}


def python_values(path):
    text = open(path).read()
    return {k: float(v) for k, v in
            re.findall(r"^([A-Z_0-9]+)\s*=\s*(-?[\d.]+)\b", text, re.M)}


def check_dimensions():
    scad = scad_values(os.path.join(HERE, "case.scad"))
    board = python_values(os.path.join(HERE, "..", "hardware", "gen", "gen_pcb.py"))
    pairs = [("tongue_w", "TONGUE_W"), ("tongue_l", "TONGUE_L"),
             ("body_w", "BODY_W"), ("body_l", "BODY_L"),
             ("pcb_t", "THICKNESS"), ("rear_round", "REAR_ROUND"),
             ("shoulder_fillet", "SHOULDER_FILLET")]
    bad = 0
    for scad_name, board_name in pairs:
        if abs(scad[scad_name] - board[board_name]) > 1e-9:
            print("MISMATCH %s = %g in case.scad, %s = %g in gen_pcb.py"
                  % (scad_name, scad[scad_name], board_name, board[board_name]))
            bad += 1
    # the LED position comes from the placement table
    text = open(os.path.join(HERE, "..", "hardware", "gen", "gen_pcb.py")).read()
    x, y = re.search(r'"D1":\s*\(([\d.]+),\s*([\d.]+),', text).groups()
    if (float(x), float(y)) != (scad["led_x"], scad["led_y"]):
        print("MISMATCH LED at (%s, %s) on the board, (%g, %g) in case.scad"
              % (x, y, scad["led_x"], scad["led_y"]))
        bad += 1
    print("dimensions: %s" % ("ok" if not bad else "%d mismatches" % bad))
    return bad


def export(which, view, shim, out, extra=()):
    path = os.path.join(out, "cut-%s-%s.svg" % (view, which))
    command = [OPENSCAD, "-o", path, "-D", 'which="%s"' % which,
               "-D", 'view="%s"' % view]
    if shim is not None:
        command += ["-D", "shim_t=%g" % shim]
    for item in extra:
        command += ["-D", item]
    command.append(os.path.join(HERE, "check.scad"))
    result = subprocess.run(command, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, universal_newlines=True)
    # the plane misses this solid
    if ("Current top level object is empty" in result.stdout
            or "Projection() failed" in result.stdout):
        return None
    if result.returncode != 0:
        raise SystemExit(result.stdout)
    return path


def svg_paths(path):
    text = open(path).read()
    box = re.search(r'viewBox="([^"]+)"', text).group(1)
    return [float(v) for v in box.split()], re.findall(r'<path d="([^"]+)"', text)


def polygons(d):
    """Sub-paths of an OpenSCAD SVG path as lists of (x, y)."""
    out = []
    for chunk in d.split("M")[1:]:
        numbers = [float(v) for v in re.findall(r"-?[\d.]+(?:e-?\d+)?", chunk)]
        out.append(list(zip(numbers[0::2], numbers[1::2])))
    return out


def inside(point, rings):
    """Even-odd test against all rings of one solid's section."""
    x, y = point
    hit = False
    for ring in rings:
        for (x1, y1), (x2, y2) in zip(ring, ring[1:] + ring[:1]):
            if (y1 > y) != (y2 > y) and x < x1 + (y - y1) * (x2 - x1) / (y2 - y1):
                hit = not hit
    return hit


def overlap_area(rings_a, rings_b, box, step=0.02):
    """Area (mm^2) where two sections overlap, by sampling."""
    x0, y0, w, h = box
    count = 0
    nx, ny = int(w / step) + 1, int(h / step) + 1
    for i in range(nx):
        x = x0 + (i + 0.5) * step
        for j in range(ny):
            y = y0 + (j + 0.5) * step
            if inside((x, y), rings_a) and inside((x, y), rings_b):
                count += 1
    return count * step * step


def check_sections(shim, out):
    os.makedirs(out, exist_ok=True)
    bad = 0
    solids = ["tray", "lid", "board", "parts", "shim"]
    for view in ["side", "front", "body", "top"]:
        sections = {}
        boxes = []
        for which in solids:
            path = export(which, view, shim, out)
            if path is None:
                continue
            box, paths = svg_paths(path)
            boxes.append(box)
            sections[which] = [ring for d in paths for ring in polygons(d)]
            os.remove(path)
        x0 = min(b[0] for b in boxes)
        y0 = min(b[1] for b in boxes)
        x1 = max(b[0] + b[2] for b in boxes)
        y1 = max(b[1] + b[3] for b in boxes)
        box = [x0 - 0.5, y0 - 0.5, x1 - x0 + 1, y1 - y0 + 1]

        # picture
        scale = 40
        body = []
        for which, rings in sections.items():
            d = " ".join("M " + " L ".join("%.3f,%.3f" % p for p in ring) + " Z"
                         for ring in rings)
            body.append('<path d="%s" fill="%s" fill-opacity="0.8" '
                        'fill-rule="evenodd" stroke="black" stroke-width="0.02"/>'
                        % (d, COLORS[which]))
        svg = ('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" '
               'viewBox="%g %g %g %g"><rect x="%g" y="%g" width="%g" height="%g" '
               'fill="white"/>%s</svg>'
               % (box[2] * scale, box[3] * scale, box[0], box[1], box[2], box[3],
                  box[0], box[1], box[2], box[3], "".join(body)))
        picture = os.path.join(out, "cut-%s.svg" % view)
        with open(picture, "w") as handle:
            handle.write(svg)

        # overlaps
        names = list(sections)
        for i, a in enumerate(names):
            for b in names[i + 1:]:
                if {a, b} == {"board", "parts"}:
                    continue
                area = overlap_area(sections[a], sections[b], box)
                if area > 0.002:
                    print("OVERLAP %s / %s in the %s section: %.3f mm^2"
                          % (a, b, view, area))
                    bad += 1
        print("%s section: %s -> %s" % (view, ", ".join(names), picture))
    print("overlaps: %s" % ("none" if not bad else bad))
    return bad


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--shim", type=float, default=None,
                        help="shim_t in mm; default: the value in case.scad")
    parser.add_argument("--out", default=os.path.join(HERE, "build"))
    args = parser.parse_args()
    problems = check_dimensions()
    problems += check_sections(args.shim, args.out)
    sys.exit(1 if problems else 0)
