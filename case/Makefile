# usb-status-lamp case (OpenSCAD)
#
#   make          STL files -> stl/
#   make check    board dimensions agree with the PCB; nothing collides
#   make clean
#
# The shim under the board is part of the plug (1.6 mm board + tape + shim
# makes the thickness of a USB-A plug), so the tray is always made for a
# shim, and both carry its thickness in their names. Another thickness:
#   make SHIM=0.8
# or open case.scad in OpenSCAD and use the Customizer.
#
# SPDX-License-Identifier: CERN-OHL-P-2.0

OPENSCAD ?= openscad
SHIM     ?= 0.6

STL := stl/lid.stl stl/shim-$(SHIM)mm.stl stl/tray-shim-$(SHIM)mm.stl

.PHONY: all check clean

all: $(STL)

stl/lid.stl: case.scad
	@mkdir -p stl
	$(OPENSCAD) -o $@ -D 'part="lid"' $<

stl/shim-$(SHIM)mm.stl: case.scad
	@mkdir -p stl
	$(OPENSCAD) -o $@ -D 'part="shim"' -D shim_t=$(SHIM) $<

stl/tray-shim-$(SHIM)mm.stl: case.scad
	@mkdir -p stl
	$(OPENSCAD) -o $@ -D 'part="tray"' -D shim_t=$(SHIM) $<

check:
	python3 check.py --shim $(SHIM) --out build

clean:
	rm -rf build
