#!/bin/sh
# SPDX-License-Identifier: CERN-OHL-P-2.0
#
# Fabrication files for JLCPCB -> hardware/fab/
# Run from hardware/ as:  ./kicad.sh sh gen/fab.sh   (or: make fab)
set -eu
NAME=usb-status-lamp
OUT=fab
TMP=build/fab
rm -rf "$TMP" "$OUT"
mkdir -p "$TMP/gerbers" "$OUT"

# Gerbers: Protel extensions, no X2 attributes (what JLCPCB asks for)
kicad-cli pcb export gerbers --output "$TMP/gerbers/" \
    --layers "F.Cu,B.Cu,F.Paste,F.SilkS,B.SilkS,F.Mask,B.Mask,Edge.Cuts" \
    --no-x2 --no-netlist --subtract-soldermask --check-zones \
    "$NAME.kicad_pcb"
kicad-cli pcb export drill --output "$TMP/gerbers/" --format excellon \
    --drill-origin absolute --excellon-units mm --excellon-separate-th \
    --excellon-zeros-format decimal "$NAME.kicad_pcb"

# Placement and bill of materials, in KiCad's own format first
kicad-cli pcb export pos --output "$TMP/pos.csv" --format csv --units mm \
    --side front --exclude-dnp "$NAME.kicad_pcb"
kicad-cli sch export bom --output "$TMP/bom.csv" \
    --fields 'Reference,Value,Footprint,LCSC,MPN,LCSC_alt,${QUANTITY}' \
    --labels 'Refs,Value,Footprint,LCSC,MPN,LCSC_alt,Qty' \
    --group-by 'Value,Footprint,LCSC' --ref-range-delimiter '' --exclude-dnp \
    "$NAME.kicad_sch"

python3 gen/jlcpcb.py "$TMP" "$OUT" "$NAME"
