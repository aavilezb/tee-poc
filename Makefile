CROSS   = riscv64-unknown-elf-
CC      = $(CROSS)gcc
CFLAGS  = -march=rv32imac_zicsr -mabi=ilp32 -mcmodel=medany -ffreestanding \
          -nostdlib -O2 -Wall
LDFLAGS = -T link.ld
SRCS    = start.S tee.c htif.c aes.c
SPIKE  ?= spike
ISA     = rv32imac

all: tee.elf tee_attack.elf

tee.elf: $(SRCS) link.ld
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(SRCS)

tee_attack.elf: $(SRCS) link.ld
	$(CC) $(CFLAGS) -DATTACK_SKIP $(LDFLAGS) -o $@ $(SRCS)

run: tee.elf
	$(SPIKE) --isa=$(ISA) tee.elf

run-attack: tee_attack.elf
	$(SPIKE) --isa=$(ISA) tee_attack.elf

clean:
	rm -f tee.elf tee_attack.elf
