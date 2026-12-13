# usb-status-lamp case (OpenSCAD)
#
#   make          STL files -> stl/
#   make check    board dimensions agree with the PCB; nothing collides
#   make clean
#
# Other sizes: open case.scad in OpenSCAD and use the Customizer, or e.g.
#   openscad -o stl/tray-shim-0.2mm.stl -D 'part="tray"' -D shim_t=0.2 case.scad
#
# SPDX-License-Identifier: CERN-OHL-P-2.0

OPENSCAD ?= openscad
SHIM     ?= 0.3

STL := stl/tray.stl stl/lid.stl stl/shim-$(SHIM)mm.stl stl/tray-shim-$(SHIM)mm.stl

.PHONY: all check clean

all: $(STL)

stl/tray.stl: case.scad
	@mkdir -p stl
	$(OPENSCAD) -o $@ -D 'part="tray"' -D shim_t=0 $<

stl/lid.stl: case.scad
	@mkdir -p stl
	$(OPENSCAD) -o $@ -D 'part="lid"' -D shim_t=0 $<

stl/shim-$(SHIM)mm.stl: case.scad
	@mkdir -p stl
	$(OPENSCAD) -o $@ -D 'part="shim"' -D shim_t=$(SHIM) $<

stl/tray-shim-$(SHIM)mm.stl: case.scad
	@mkdir -p stl
	$(OPENSCAD) -o $@ -D 'part="tray"' -D shim_t=$(SHIM) $<

check:
	python3 check.py --out build
	python3 check.py --shim $(SHIM) --out build/shim

clean:
	rm -rf build
