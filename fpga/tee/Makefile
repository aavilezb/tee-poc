# testF_tee: tee-poc ported to the X300.
#
#   make                      build tee.bin + tee_attack.bin (CPU_HZ default 10 MHz)
#   make CPU_HZ=65000000      same for 65 MHz (rebuilds automatically when CPU_HZ changes)
#   make CPU_HZ=65000000 BAUD=1000000 mcs   fast UART for long sweeps (picocom -b 1000000)
#   make mcs                  + combine each with the extclk bitstream -> tee.mcs, tee_attack.mcs
#   make check                show _start and the glitch target in the disassembly
#
# tee.mcs        = baseline: attacker must be blocked (dump ffff..., RESULT: PASS)
# tee_attack.mcs = csrc left out (stands in for a successful glitch): dump = key

SHELL   := /bin/bash
CROSS   = riscv64-unknown-elf-
CC      = $(CROSS)gcc
CPU_HZ ?= 10000000
BAUD   ?= 115200
# X300: plain rv32imac (gcc 10.2 rejects "_zicsr"; CSR instructions are in its base ISA)
CFLAGS  = -march=rv32imac -mabi=ilp32 -mcmodel=medany -ffreestanding \
          -nostdlib -nostartfiles -O2 -g -Wall -DCPU_HZ=$(CPU_HZ)u -DBAUD=$(BAUD)u
LDFLAGS = -T link.ld
SRCS    = start.S tee.c board.c aes.c

REPO    ?= ../..
BIT     ?= $(REPO)/builds/X300ArtyDevKitFPGAChip.bit
CFGMEM   = $(REPO)/multizone-fpga/tools/write_cfgmem.tcl
VIVADO_SETTINGS ?= /tools/Xilinx/Vivado/2021.1/settings64.sh

all: tee.bin tee_attack.bin

# Rebuild when CPU_HZ or BAUD changes (the stamp only changes if a value does).
cpu_hz.stamp: FORCE
	@echo "$(CPU_HZ) $(BAUD)" | cmp -s - $@ || echo "$(CPU_HZ) $(BAUD)" > $@

tee.elf: $(SRCS) board.h link.ld cpu_hz.stamp
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(SRCS)

tee_attack.elf: $(SRCS) board.h link.ld cpu_hz.stamp
	$(CC) $(CFLAGS) -DATTACK_SKIP $(LDFLAGS) -o $@ $(SRCS)

%.bin: %.elf
	$(CROSS)objcopy -O binary $< $@

# Bitstream @0x0 + firmware @0x400000. Depends on the .bit, so a rebuilt
# bitstream gets re-combined automatically.
mcs: tee.mcs tee_attack.mcs

%.mcs: %.bin $(BIT)
	source $(VIVADO_SETTINGS) && vivado -nojournal -nolog -mode batch \
	  -source $(CFGMEM) -tclargs arty_a7_100 $@ $(BIT) $< | grep -E "completed|ERROR"

check: tee.elf
	@$(CROSS)objdump -d tee.elf | grep -m1 -A1 "<_start>:"
	@echo "--- glitch target:"
	@$(CROSS)objdump -d tee.elf | grep -B4 -A4 "csrc.*pmpcfg0"
	@echo "--- key region (RAM, 64-aligned) and its copy in flash:"
	@$(CROSS)objdump -h tee.elf | grep -A1 " .secret"

clean:
	rm -f *.elf *.bin *.mcs *.prm cpu_hz.stamp

.PHONY: all mcs check clean FORCE
