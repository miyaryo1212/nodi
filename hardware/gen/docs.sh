#!/bin/sh
# SPDX-License-Identifier: CERN-OHL-P-2.0
#
# Pictures for the documentation -> docs/img/
# Run from hardware/ as:  ./kicad.sh sh gen/docs.sh   (or: make docs)
set -eu
NAME=usb-status-lamp
OUT=../docs/img
mkdir -p "$OUT"

kicad-cli sch export pdf --output "$OUT/schematic.pdf" "$NAME.kicad_sch"
kicad-cli sch export svg --output "$OUT" --exclude-drawing-sheet --no-background-color "$NAME.kicad_sch"
mv "$OUT/$NAME.svg" "$OUT/schematic.svg"

kicad-cli pcb export svg --output "$OUT/board-top.svg" \
    --layers "F.Cu,F.Mask,F.SilkS,Edge.Cuts" \
    --page-size-mode 2 --exclude-drawing-sheet "$NAME.kicad_pcb"
kicad-cli pcb export svg --output "$OUT/board-bottom.svg" \
    --layers "B.Cu,B.SilkS,Edge.Cuts" --mirror \
    --page-size-mode 2 --exclude-drawing-sheet "$NAME.kicad_pcb"
kicad-cli pcb export svg --output "$OUT/board-assembly.svg" \
    --layers "F.Fab,F.Courtyard,Edge.Cuts" \
    --page-size-mode 2 --exclude-drawing-sheet "$NAME.kicad_pcb"

kicad-cli pcb render --output "$OUT/board-render-top.png" --side top \
    --width 900 --height 1200 --quality basic --background opaque \
    "$NAME.kicad_pcb" || echo "3D render skipped"
