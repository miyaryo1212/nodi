# Nodi case (OpenSCAD)
#
#   make          STL files -> stl/ (the case, and the sleeve variant)
#   make sleeve   only the STL files of the sleeve variant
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
# the alternative in sleeve.scad; its height follows the shim, so all three do
SLEEVE_STL := stl/cradle-shim-$(SHIM)mm.stl stl/sleeve-shim-$(SHIM)mm.stl \
              stl/sleeve-test-shim-$(SHIM)mm.stl

.PHONY: all sleeve check clean

all: $(STL) $(SLEEVE_STL)

sleeve: $(SLEEVE_STL)

stl/lid.stl: case.scad
	@mkdir -p stl
	$(OPENSCAD) -o $@ -D 'part="lid"' $<

stl/shim-$(SHIM)mm.stl: case.scad
	@mkdir -p stl
	$(OPENSCAD) -o $@ -D 'part="shim"' -D shim_t=$(SHIM) $<

stl/tray-shim-$(SHIM)mm.stl: case.scad
	@mkdir -p stl
	$(OPENSCAD) -o $@ -D 'part="tray"' -D shim_t=$(SHIM) $<

stl/cradle-shim-$(SHIM)mm.stl: sleeve.scad case.scad
	@mkdir -p stl
	$(OPENSCAD) -o $@ -D 'part="cradle"' -D shim_t=$(SHIM) $<

stl/sleeve-shim-$(SHIM)mm.stl: sleeve.scad case.scad
	@mkdir -p stl
	$(OPENSCAD) -o $@ -D 'part="sleeve"' -D shim_t=$(SHIM) $<

stl/sleeve-test-shim-$(SHIM)mm.stl: sleeve.scad case.scad
	@mkdir -p stl
	$(OPENSCAD) -o $@ -D 'part="sleeve_test"' -D shim_t=$(SHIM) $<

check:
	python3 check.py --shim $(SHIM) --out build

clean:
	rm -rf build
