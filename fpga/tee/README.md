# testF_tee: PMP TEE PoC on the X300

Port of the team's Spike PoC ([github.com/aavilezb/tee-poc](https://github.com/aavilezb/tee-poc) @ `a1e5bbf`)
to the X300 on the Arty A7-100T, clocked and reset by the ChipWhisperer Husky.
The original repo is untouched (`~/Desktop/HWSProject/tee-poc`).

## What it does
1. Monitor (M-mode) sets up PMP, launches the **victim** (U-mode): AES-128 with the key in a
   64-byte PMP-protected region, checked against the FIPS-197 answer.
2. Victim returns with `ecall`. Monitor raises **GPIO 8**, runs **`csrc pmpcfg0`** (clears the key
   region's R bit: the paper's switching method, **the glitch target**), lowers GPIO 8.
3. Monitor launches the **attacker** (U-mode), which tries to copy the key.
4. Monitor prints the result and halts. **One run per reset** = one glitch attempt per `reset_x300()`.

## Changes from the Spike version

| File | Change |
|---|---|
| `htif.c` → `board.c` / `board.h` | UART0 console (GPIO 16/17, `div` from `CPU_HZ`), GPIO 8 trigger, `board_exit()` prints `RESULT: PASS/FAIL` and halts |
| `link.ld` | Code in flash at `0x20400000`, RAM = 64 KB DTIM. `.data` and the key (`.secret`) stored in flash, copied to RAM |
| `start.S` | Their gp / trap vector / `launch_user` + interrupts off and the `.data` / `.secret` copy loops |
| `tee.c` | `RAM_SIZE` 64 KB; **PMP entries 2 (flash R+X) and 3 (UART R+W)** so U-mode can run code and print; trigger around the `csrc`; `pmpcfg0` read back and printed. Logic otherwise unchanged (changes marked `X300:`) |
| `Makefile` | `-march=rv32imac` (gcc 10.2 rejects `_zicsr`), `CPU_HZ=`, `make mcs` with the extclk bitstream |
| `aes.c` | Unchanged |

## PMP layout

| Entry | Region | cfg | U-mode access |
|---|---|---|---|
| 0 | key, 64 B NAPOT at `_secret_start` | `0x19` → `0x18` after `csrc` | R, then none |
| 1 | RAM 64 KB at `0x80000000` | `0x1f` | RWX |
| 2 | flash 4 MB at `0x20400000` | `0x1d` | RX |
| 3 | UART0 4 KB at `0x10013000` | `0x1b` | RW |

`pmpcfg0` = `0x1b1d1f19` before the lock, `0x1b1d1f18` after. A skipped `csrc` leaves `...19`.

## Build and flash
```bash
make                    # 10 MHz (default)
make CPU_HZ=65000000    # 65 MHz
make mcs                # tee.mcs (baseline), tee_attack.mcs (csrc left out)
make check              # _start, glitch target, key region
```
Flash `tee.mcs` or `tee_attack.mcs` (Hardware Manager, `s25fl128sxxxxxx0-spi-x1_x2_x4`), PROG.
Husky clock at the same `CPU_HZ`, then `reset_x300()` (`MyCodes/testE_extclk/extclk_tests.ipynb`).

## Expected output
Baseline (`tee.mcs`):
```
pmp tee poc (x300)
monitor: pmpcfg0 = 0x1b1d1f19
monitor: key = 2b7e151628aed2a6abf7158809cf4f3c
monitor: secret readable, launching victim
victim: aes ct = 3925841d02dc09fbdc118597196a0b32
monitor: re-locked the region, launching attacker
monitor: pmpcfg0 = 0x1b1d1f18
monitor: attacker blocked by pmp (load fault) at 0x2040..., mtval 0x80000040
monitor: attacker dump = ffffffffffffffffffffffffffffffff
monitor: done
RESULT: PASS
```
Attack build (`tee_attack.mcs`): `pmpcfg0 = 0x1b1d1f19` after the launch, and
`attacker not blocked, dump = 2b7e151628aed2a6abf7158809cf4f3c`, `RESULT: PASS`.

## Glitch target (`make check`)
```
lui a5,0x10012 ; lw ; ori a4,a4,256 ; sw     <- GPIO 8 high
li   a4,1
csrc pmpcfg0,a4                              <- skip this
lw ; ... ; andi a4,a4,-257 ; sw              <- GPIO 8 low
```
