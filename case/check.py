#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-P-2.0
"""Checks on the case that need no 3D view and no printer.

    python3 check.py [--shim 0.6] [--out build]

1. The board dimensions in case.scad equal those in hardware/gen/gen_pcb.py.
2. Cross-sections of tray, lid, board and parts (OpenSCAD projection) are
   written as SVG pictures, and the solids are tested for overlap: no part
   of the case may occupy the same space as the board or its components,
   and tray and lid may not overlap each other.
3. The window in the lid and the stand-ins for D1, U1 and U2 are where the
   placement file (hardware/fab/nodi-cpl-jlcpcb.csv) puts the parts, so a
   model that mirrors the board fails.
"""

import argparse
import csv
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


def placed_parts():
    """Where the CPL puts the top-side parts, in the frame of case.scad.

    In the CPL x points right and y up, seen from the component side. That
    is right-handed with z towards the viewer, like the model, so the two
    differ by a rotation (half a turn: the plug points up in the CPL and
    towards -y in the model) and a shift. A rotation cannot mirror. The
    shift brings J1, whose origin is the middle of the plug's tip, to
    (body_w / 2, 0).
    """
    hardware = os.path.join(HERE, "..", "hardware")
    pcb = open(os.path.join(hardware, "nodi.kicad_pcb")).read()
    plug = pcb[pcb.index('(footprint "nodi:USB_A_Plug_PCB_Edge_1.6mm"'):]
    tip_x, tip_y = map(float, re.search(r"\(at ([\d.]+) ([\d.]+)\)", plug).groups())
    tip_y = -tip_y      # KiCad's y points down, the CPL's up
    middle = scad_values(os.path.join(HERE, "case.scad"))["body_w"] / 2
    parts = {}
    with open(os.path.join(hardware, "fab", "nodi-cpl-jlcpcb.csv"), newline="") as handle:
        for row in csv.DictReader(handle):
            if row["Layer"] == "Top":
                x = float(row["Mid X"].replace("mm", ""))
                y = float(row["Mid Y"].replace("mm", ""))
                parts[row["Designator"]] = (middle - (x - tip_x), -(y - tip_y))
    return parts


def ring_centres(which, view, shim, out):
    """Centres of the outlines in a level section, in the model's (x, y)."""
    path = export(which, view, shim, out)
    if path is None:
        return []
    _, paths = svg_paths(path)
    os.remove(path)
    centres = []
    for ring in [r for d in paths for r in polygons(d)]:
        xs, ys = zip(*ring)
        # y points down in the SVG
        centres.append(((min(xs) + max(xs)) / 2, -(min(ys) + max(ys)) / 2))
    return centres


def check_positions(shim, out):
    """Compares the solids themselves, not the constants they are made from."""
    os.makedirs(out, exist_ok=True)
    placed = placed_parts()
    stand_ins = ring_centres("parts", "top", shim, out)
    openings = ring_centres("lid", "window", shim, out)
    width = scad_values(os.path.join(HERE, "case.scad"))["body_w"]
    bad = 0
    for what, ref, centres in [("window in the lid", "D1", openings),
                               ("stand-in for D1", "D1", stand_ins),
                               ("stand-in for U1", "U1", stand_ins),
                               ("stand-in for U2", "U2", stand_ins)]:
        def found_at(x, y):
            return any(abs(cx - x) < 0.02 and abs(cy - y) < 0.02 for cx, cy in centres)
        x, y = placed[ref]
        if not found_at(x, y):
            print("MISPLACED %s: %s is at (%.2f, %.2f)%s" % (
                what, ref, x, y,
                ", the model has it MIRRORED left/right" if found_at(width - x, y)
                else ", the model has nothing there"))
            bad += 1
    print("positions against the CPL: %s" % ("ok" if not bad else "%d wrong" % bad))
    return bad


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
    problems += check_positions(args.shim, args.out)
    problems += check_sections(args.shim, args.out)
    sys.exit(1 if problems else 0)
