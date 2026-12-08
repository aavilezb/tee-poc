CROSS   = riscv64-unknown-elf-
CC      = $(CROSS)gcc
CFLAGS  = -march=rv32imac_zicsr -mabi=ilp32 -mcmodel=medany -ffreestanding \
          -nostdlib -O2 -Wall
LDFLAGS = -T link.ld
SRCS    = start.S tee.c htif.c aes.c
SPIKE  ?= spike
ISA     = rv32imac

.PHONY: all run run-attack run-jam clean
all: tee.elf tee_attack.elf tee_jam.elf tee_jam-attack.elf

tee.elf: $(SRCS) link.ld pmp_config.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(SRCS)

tee_attack.elf: $(SRCS) link.ld pmp_config.h
	$(CC) $(CFLAGS) -DATTACK_SKIP $(LDFLAGS) -o $@ $(SRCS)

tee_jam.elf: $(SRCS) link.ld jam.ld jam.h pmp_config.h
	$(CC) $(CFLAGS) -DJAM_ENABLE $(LDFLAGS) -T jam.ld -o $@ $(SRCS)

tee_jam-attack.elf: $(SRCS) link.ld jam.ld jam.h pmp_config.h
	$(CC) $(CFLAGS) -DJAM_ENABLE -DATTACK_SKIP $(LDFLAGS) -T jam.ld -o $@ $(SRCS)

run: tee.elf
	$(SPIKE) --isa=$(ISA) tee.elf

run-attack: tee_attack.elf
	$(SPIKE) --isa=$(ISA) tee_attack.elf

run-jam: tee_jam.elf
	$(SPIKE) --isa=$(ISA) tee_jam.elf

run-jam-attack: tee_jam-attack.elf
	$(SPIKE) --isa=$(ISA) tee_jam-attack.elf

clean:
	rm -f tee.elf tee_attack.elf tee_jam.elf tee_jam-attack.elf
