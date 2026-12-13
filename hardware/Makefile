# usb-status-lamp hardware (KiCad 10)
#
#   make            regenerate nothing; run ERC and DRC on the files as they are
#   make fab        gerbers, drill, BOM and placement for JLCPCB -> fab/
#   make docs       schematic PDF and board pictures -> ../docs/img/
#   make regen      rebuild library, schematic and board from gen/*.py
#                   (overwrites edits made in KiCad)
#
# Everything runs through ./kicad.sh (official KiCad docker image), or
# directly with KICAD_NATIVE=1.
#
# SPDX-License-Identifier: CERN-OHL-P-2.0

NAME  := usb-status-lamp
K     := ./kicad.sh
BUILD := build

.PHONY: all check erc drc fab docs regen clean

all: check

check: erc drc

$(BUILD):
	mkdir -p $@

erc: | $(BUILD)
	$(K) kicad-cli sch erc --severity-all --exit-code-violations \
	    --format report -o $(BUILD)/erc.rpt $(NAME).kicad_sch

drc: | $(BUILD)
	$(K) kicad-cli pcb drc --severity-all --schematic-parity \
	    --exit-code-violations --format report -o $(BUILD)/drc.rpt \
	    $(NAME).kicad_pcb

regen:
	python3 gen/gen_symbols.py
	$(K) kicad-cli sym upgrade --force lib/$(NAME).kicad_sym
	python3 gen/gen_sch.py
	$(K) kicad-cli sch upgrade --force $(NAME).kicad_sch
	mkdir -p $(BUILD)
	$(K) kicad-cli sch export netlist --format kicadsexpr \
	    -o $(BUILD)/netlist.net $(NAME).kicad_sch
	$(K) python3 gen/gen_pcb.py $(BUILD)/netlist.net $(NAME).kicad_pcb

fab: | $(BUILD)
	$(K) sh gen/fab.sh

docs: | $(BUILD)
	$(K) sh gen/docs.sh

clean:
	rm -rf $(BUILD)
