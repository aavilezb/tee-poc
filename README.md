# pmp tee poc (spike)

Bare-metal RISC-V POC that runs under Spike, following the TEE structure in Nashimoto paper. A monitor 
in M-mode sets up PMP, a victim app does AES-128 with a key kept in an isolated region and an attacker 
app tries to dump that region. It is meant to check the PMP isolation on a clean core before moving to
the FPGA and the glitch.

The paper's version runs on SiFive's Freedom Metal. Spike has no peripherals, so here the console goes
through Spike's HTIF and the PMP is driven with plain CSR writes

## Setup

```
git clone https://github.com/aavilezb/tee-poc.git
cd tee-poc
```

You need `riscv64-unknown-elf-gcc` and Spike. Built and run on Ubuntu 26.04 with
gcc-riscv64-unknown-elf 14.2.0, if something fails on another version check the package names first.

```
sudo apt install gcc-riscv64-unknown-elf device-tree-compiler libboost-regex-dev libboost-system-dev build-essential git

git clone --recursive https://github.com/riscv-software-src/riscv-isa-sim.git
cd riscv-isa-sim && mkdir build && cd build
../configure --prefix=$HOME/spike
make -j$(nproc) && make install
export PATH=$HOME/spike/bin:$PATH
cd ~/tee-poc
```

## Build and run

```
make all
make run # baseline, should pass and exit 0
make run-attack # lock skipped, should also pass
```

If spike isn't on your PATH, pass it with `make run SPIKE=/path/to/spike`

## What it does

The victim runs first with access to the key, encrypts a block, and returns through the monitor. On
that return the monitor locks the region and then runs the attacker. The attack build skips the lock,
standing in for the glitch.

### Jump Address Mask
Jump address mask is a countermeasure to the clock glitch by making the app call dependent to the PMP configuration.
During build, the expected PMP configuration settings are used to mask the app entry point. During execution, masked address
is unmasked with live PMP configuration. This dependency requires the app authorization to match the expected, making skipping
ineffective.  

Baseline:

```
monitor: key = 2b7e151628aed2a6abf7158809cf4f3c
monitor: secret readable, launching victim
victim: aes ct = 3925841d02dc09fbdc118597196a0b32
monitor: re-locked the region, launching attacker
monitor: attacker blocked by pmp (load fault) at 0x800000cc, mtval 0x80000a40
monitor: attacker dump = ffffffffffffffffffffffffffffffff
```

Attack build, the last lines become:

```
monitor: attack mode, re-lock csrc skipped
monitor: attacker not blocked, dump = 2b7e151628aed2a6abf7158809cf4f3c
```

JAM build should have same result with baseline

JAM build with attack last line becomes:
```
JAM rejected app entry: pmpcfg0 mismatch!
```

The run checks itself and exits nonzero on failure. The victim's ciphertext is compared against the
FIPS-197 vector, and the attacker's trap has to be a U-mode load access fault (`mcause` 5) with
`mtval` inside the key region. The 0xff dump is just filler the monitor writes after the fault.

## build and run

You need `riscv64-unknown-elf-gcc` and Spike on your PATH.

```
make all
make run            # baseline, should pass and exit 0
make run-attack     # lock skipped, should also pass
make run-jam        # jam enalbed, should pass
make run-jam-attack # jam enabled, lock skipped, should pass
```

If spike isn't on your PATH, pass it with `make run SPIKE=/path/to/spike`.

## Layout

- `start.S`  boot (gp, stack, trap vector), `launch_user`
- `tee.c`    monitor, PMP, dispatcher, victim and attacker apps, pass/fail checks
- `aes.c`    aes-128 encrypt
- `htif.c`   spike console and exit
- `link.ld`  memory map, key in a 64-byte NAPOT region

## Notes

PMP uses two NAPOT entries. Entry 0 covers the 64-byte key region and entry 1 is a catch-all giving
U-mode RWX over RAM. Entry 0 is lower-numbered so it wins for the key bytes, and M-mode is left
unlocked so the monitor can still read the key.

Locking uses the switching method: entry 0 starts readable and the monitor clears its R bit with
`csrc` on `pmpcfg0` before launching the attacker. That `csrc` is the instruction the glitch targets,
so the attack build just doesn't emit it.

The context switch is a one-shot dispatcher. Each app runs once, so the monitor doesn't keep app IDs
or saved stack pointers, it launches the next stage and reconfigures PMP in between. Apps leave
through `ecall`, and an access fault lands in the same M-mode handler.

## next steps

On the X300 board:

- Swap HTIF for the X300 UART
- Add a GPIO line the monitor raises while the attacker runs, as the trigger for the chip whisperer
- Glitch the csrc with the Husky, in place of the skipped instruction in the attack build
- Read the PMP CSRs back after writing them to confirm the hardware kept the config, and match the
  X300 memory map in link.ld

On the TEE itself:

- Add PMP entries for the monitor's code, stack and data so U-mode can't touch them, which the
  catch-all entry currently allows
- Give each app its own RAM so the victim's working memory (AES round keys) isn't shared
- Clear the general registers when switching between apps

TODO v2: add the countermeasures from the paper or new?
