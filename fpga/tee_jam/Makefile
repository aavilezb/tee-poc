# testH_jam: testF_tee + the JAM countermeasure (tee-poc jam branch @ 6578f55).
#
#   make            build tee_jam.bin + tee_jam_attack.bin (65 MHz, 1 Mbaud by default)
#   make mcs        + combine each with the extclk bitstream -> tee_jam.mcs, tee_jam_attack.mcs
#   make check      disassembly of the glitch target, launch_app and the .jam words
#
# tee_jam.mcs        = JAM build: clean run must be BLOCKED (like testF_tee); the sweep runs on this
# tee_jam_attack.mcs = csrc left out (stands in for a skip): JAM must print OUTCOME: DETECTED

SHELL   := /bin/bash
CROSS   = riscv64-unknown-elf-
CC      = $(CROSS)gcc
CPU_HZ ?= 65000000
BAUD   ?= 1000000
# X300: plain rv32imac (gcc 10.2 rejects "_zicsr"; CSR instructions are in its base ISA)
CFLAGS  = -march=rv32imac -mabi=ilp32 -mcmodel=medany -ffreestanding \
          -nostdlib -nostartfiles -O2 -g -Wall -DCPU_HZ=$(CPU_HZ)u -DBAUD=$(BAUD)u \
          -DJAM_ENABLE
# jam.ld only adds the two masked-address symbols (XOR done by the linker)
LDFLAGS = -T link.ld -T jam.ld
SRCS    = start.S tee.c board.c aes.c
HDRS    = board.h jam.h pmp_config.h link.ld jam.ld

REPO    ?= ../..
BIT     ?= $(REPO)/builds/X300ArtyDevKitFPGAChip.bit
CFGMEM   = $(REPO)/multizone-fpga/tools/write_cfgmem.tcl
VIVADO_SETTINGS ?= /tools/Xilinx/Vivado/2021.1/settings64.sh

all: tee_jam.bin tee_jam_attack.bin

# Rebuild when CPU_HZ or BAUD changes (the stamp only changes if a value does).
cpu_hz.stamp: FORCE
	@echo "$(CPU_HZ) $(BAUD)" | cmp -s - $@ || echo "$(CPU_HZ) $(BAUD)" > $@

tee_jam.elf: $(SRCS) $(HDRS) cpu_hz.stamp
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(SRCS)

tee_jam_attack.elf: $(SRCS) $(HDRS) cpu_hz.stamp
	$(CC) $(CFLAGS) -DATTACK_SKIP $(LDFLAGS) -o $@ $(SRCS)

%.bin: %.elf
	$(CROSS)objcopy -O binary $< $@

# Bitstream @0x0 + firmware @0x400000. Depends on the .bit, so a rebuilt
# bitstream gets re-combined automatically.
mcs: tee_jam.mcs tee_jam_attack.mcs

%.mcs: %.bin $(BIT)
	source $(VIVADO_SETTINGS) && vivado -nojournal -nolog -mode batch \
	  -source $(CFGMEM) -tclargs arty_a7_100 $@ $(BIT) $< | grep -E "completed|ERROR"

check: tee_jam.elf
	@echo "--- glitch target:"
	@$(CROSS)objdump -d tee_jam.elf | grep -B4 -A4 "csrc.*pmpcfg0"
	@echo "--- app entries: real address vs masked word in .jam"
	@$(CROSS)nm tee_jam.elf | grep -E " (victim_main|attacker_main|jam_.*)$$"
	@$(CROSS)objdump -s -j .rodata tee_jam.elf | tail -3

clean:
	rm -f *.elf *.bin *.mcs *.prm cpu_hz.stamp

.PHONY: all mcs check clean FORCE
