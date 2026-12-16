#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-P-2.0
"""Turn KiCad's BOM and placement files into the columns JLCPCB expects,
and zip the gerbers.

    jlcpcb.py <dir with gerbers/, bom.csv, pos.csv> <output dir> <name>

Rotations are KiCad's (counter-clockwise, 0 = as drawn in the library).
JLCPCB's CPL uses the same direction (its pick-and-place help page:
"Positive values are counter clockwise"), but its part library does not
always use the same zero, so the ROTATION_OFFSET table below corrects
those footprints. Check every part in the placement preview before
paying, above all the polarised ones (U1, U2, D1).
"""

import csv
import os
import sys
import zipfile

# footprint name prefix -> degrees to add to KiCad's rotation
# (counter-clockwise; 270 = a quarter turn clockwise seen from the top).
#
# Checked against JLCPCB's placement preview on 2026-12-16 (Standard PCBA):
# without an offset, U1 (MSOP-10) and U2 (SOT-23-6) were drawn a quarter
# turn counter-clockwise from their pads. With 270 their pin 1 lands on the
# pad by the silk triangle (U1 top left, U2 top right). The same values are
# in the rotation table of JLCKicadTools / kicad-jlcpcb-tools ("^SOT-23"
# -90, and 270 for the related "^VSSOP-10_", "^TSSOP-", "^SOIC-").
# D1 and the 0402 parts were right as they are: no entry.
ROTATION_OFFSET = {
    "MSOP-10": 270,
    "SOT-23-6": 270,
}


def read(path):
    with open(path, newline="") as handle:
        return list(csv.DictReader(handle))


def main(source, out, name):
    os.makedirs(out, exist_ok=True)

    # ---- BOM: Comment, Designator, Footprint, LCSC Part # -----------------
    rows = []
    for row in read(os.path.join(source, "bom.csv")):
        if not row["LCSC"]:
            raise SystemExit("no LCSC number for %s" % row["Refs"])
        note = row["MPN"]
        if row.get("LCSC_alt"):
            note += " (alternative: %s)" % row["LCSC_alt"]
        rows.append({
            "Comment": row["Value"],
            "Designator": row["Refs"],
            "Footprint": row["Footprint"].split(":")[-1],
            "LCSC Part #": row["LCSC"],
            "MPN": note,
            "Qty": row["Qty"],
        })
    bom_path = os.path.join(out, "%s-bom-jlcpcb.csv" % name)
    with open(bom_path, "w", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    populated = set()
    for row in rows:
        populated.update(ref.strip() for ref in row["Designator"].split(","))

    # ---- placement: Designator, Mid X, Mid Y, Layer, Rotation --------------
    placed = []
    for row in read(os.path.join(source, "pos.csv")):
        ref = row["Ref"]
        if ref not in populated:
            raise SystemExit("%s is placed but not in the BOM" % ref)
        rotation = float(row["Rot"])
        for prefix, offset in ROTATION_OFFSET.items():
            if row["Package"].startswith(prefix):
                rotation += offset
        placed.append({
            "Designator": ref,
            "Mid X": "%.4fmm" % float(row["PosX"]),
            "Mid Y": "%.4fmm" % float(row["PosY"]),
            "Layer": "Top" if row["Side"].lower().startswith("top") else "Bottom",
            "Rotation": "%g" % (rotation % 360),
        })
    missing = populated - {row["Designator"] for row in placed}
    if missing:
        raise SystemExit("in the BOM but not placed: %s" % sorted(missing))
    cpl_path = os.path.join(out, "%s-cpl-jlcpcb.csv" % name)
    with open(cpl_path, "w", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=list(placed[0]))
        writer.writeheader()
        writer.writerows(placed)

    # ---- gerbers ------------------------------------------------------------
    gerber_dir = os.path.join(source, "gerbers")
    files = sorted(f for f in os.listdir(gerber_dir)
                   if not f.endswith(".gbrjob"))
    zip_path = os.path.join(out, "%s-gerbers.zip" % name)
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED) as archive:
        for filename in files:
            archive.write(os.path.join(gerber_dir, filename), filename)

    print("%s: %d files" % (zip_path, len(files)))
    print("%s: %d lines, %d parts" % (bom_path, len(rows), len(populated)))
    print("%s: %d parts" % (cpl_path, len(placed)))


if __name__ == "__main__":
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    main(*sys.argv[1:])
