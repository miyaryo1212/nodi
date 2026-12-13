# usb-status-lamp firmware (CH552E, SDCC)
#
#   make            build build/usb-status-lamp.{ihx,hex,bin}
#   make test       run the host-side unit tests (needs a C compiler)
#   make flash      write it with wchisp (device must be in the bootloader)
#   make flash-ch55xtool    the same with ch55xtool
#   make clean
#
# SPDX-License-Identifier: MIT

TARGET   := usb-status-lamp
F_CPU    := 16000000

# CH552: 16 KB flash of which the top 2 KB is the bootloader; 1 KB xRAM.
CODE_SIZE := 0x3800
XRAM_SIZE := 0x0400

SDCC     ?= sdcc
PACKIHX  ?= packihx
# sdobjcopy comes with SDCC; plain objcopy from binutils does the same job
OBJCOPY  ?= $(shell command -v sdobjcopy || echo objcopy)
HOSTCC   ?= cc
PYTHON   ?= python3
WCHISP   ?= wchisp
CH55XTOOL ?= ch55xtool

BUILD    := build
SRCS     := src/main.c src/lamp.c src/stack.c src/usb.c src/ws2812.c
RELS     := $(patsubst src/%.c,$(BUILD)/%.rel,$(SRCS))

CFLAGS   := -mmcs51 --model-small --std-c11 --opt-code-size \
            --fverbose-asm -DF_CPU=$(F_CPU) -Isrc
LDFLAGS  := -mmcs51 --model-small --code-size $(CODE_SIZE) \
            --xram-size $(XRAM_SIZE) --iram-size 256

.PHONY: all test timing flash flash-ch55xtool size clean

all: $(BUILD)/$(TARGET).bin size timing

# The LED waveform, worked out from the listing of this very build, against
# the LED's limits (docs/hardware.md has the table this prints).
timing: $(BUILD)/$(TARGET).bin
	@$(PYTHON) tools/ws2812_timing.py $(BUILD)/ws2812.rst

$(BUILD):
	mkdir -p $@

$(BUILD)/%.rel: src/%.c $(wildcard src/*.h) | $(BUILD)
	$(SDCC) $(CFLAGS) -c $< -o $@

# main.rel first: SDCC takes the interrupt vectors from the first module.
$(BUILD)/$(TARGET).ihx: $(RELS)
	$(SDCC) $(LDFLAGS) $(BUILD)/main.rel $(filter-out $(BUILD)/main.rel,$(RELS)) -o $@

$(BUILD)/$(TARGET).hex: $(BUILD)/$(TARGET).ihx
	$(PACKIHX) $< > $@

$(BUILD)/$(TARGET).bin: $(BUILD)/$(TARGET).hex
	$(OBJCOPY) -I ihex -O binary $< $@

# Internal RAM is the scarce thing on this chip: the .mem file shows how
# much is left for the stack.
size: $(BUILD)/$(TARGET).bin
	@echo "code: $$(wc -c < $<) bytes of $$(( $(CODE_SIZE) )) available"
	@grep -E "Stack starts" $(BUILD)/$(TARGET).mem
	@$(PYTHON) tools/stack_depth.py $(BUILD)/*.asm

# ---- host-side tests ------------------------------------------------------
TEST_CFLAGS := -std=c11 -Wall -Wextra -Werror -O1 -g \
               -fsanitize=address,undefined
TEST_INC    := -Isrc

$(BUILD)/test_lamp: tests/test_lamp.c src/lamp.c $(wildcard src/*.h) | $(BUILD)
	$(HOSTCC) $(TEST_CFLAGS) $(TEST_INC) tests/test_lamp.c src/lamp.c -o $@

$(BUILD)/test_desc: tests/test_desc.c $(wildcard src/*.h) | $(BUILD)
	$(HOSTCC) $(TEST_CFLAGS) $(TEST_INC) tests/test_desc.c -o $@

# usb.c against a stand-in for the registers (tests/mock/ch552.h)
$(BUILD)/test_usb: tests/test_usb.c src/usb.c tests/mock/ch552.h $(wildcard src/*.h) | $(BUILD)
	$(HOSTCC) $(TEST_CFLAGS) $(TEST_INC) -Wno-unused-variable tests/test_usb.c -o $@

# stack.c against a stand-in for internal RAM and the stack pointer
$(BUILD)/test_stack: tests/test_stack.c src/stack.c src/stack.h | $(BUILD)
	$(HOSTCC) $(TEST_CFLAGS) $(TEST_INC) tests/test_stack.c src/stack.c -o $@

test: $(BUILD)/test_lamp $(BUILD)/test_desc $(BUILD)/test_usb $(BUILD)/test_stack
	$(BUILD)/test_lamp
	$(BUILD)/test_desc
	$(BUILD)/test_usb
	$(BUILD)/test_stack

# ---- flashing --------------------------------------------------------------
flash: $(BUILD)/$(TARGET).bin
	$(WCHISP) flash $<

flash-ch55xtool: $(BUILD)/$(TARGET).bin
	$(CH55XTOOL) -r -f $<

clean:
	rm -rf $(BUILD)
