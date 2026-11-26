# pmp tee poc (spike)

Bare-metal RISC-V PoC that runs under Spike, following the TEE structure in Nashimoto et al. (eprint
2020/1193). A monitor in M-mode sets up PMP, a victim app does AES-128 with a key kept in an isolated
region, and an attacker app tries to dump that region. The point of this stage is to check the PMP
memory-access enforcement on an untouched core before moving to the FPGA and the glitch.

To be precise about what it proves: it validates that a U-mode read of the protected region is
denied once the permission is cleared, and it models the consequence of skipping that permission
update. It is not yet a full TEE, the monitor's own memory isn't protected from U-mode (see
Limitations).

Their PoC is bare-metal on SiFive's Freedom Metal. Spike has no peripherals, so that layer is gone
here: the console goes through Spike's HTIF and the PMP is driven with plain CSR writes.

## what it shows

The victim runs first with access to the key, encrypts a block, and returns through the monitor. On
that return the monitor re-locks the region, then runs the attacker. The attack build skips the
re-lock, standing in for the glitch.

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

It self-checks and exits nonzero if anything is off: the victim's ciphertext is compared against the
FIPS-197 vector, and the attacker's trap has to be a U-mode load access fault (`mcause` 5) with
`mtval` inside the protected region. The 0xFF dump is filler the monitor writes on a fault, the PMP
doesn't return it, the load just faults.

## build and run

You need `riscv64-unknown-elf-gcc` and Spike on your PATH.

```
make all
make run          # baseline, should pass and exit 0
make run-attack   # skipped re-lock, should also pass
```

If spike isn't on your PATH, pass it with `make run SPIKE=/path/to/spike`.

## layout

- `start.S`  boot (gp, stack, trap vector), `launch_user`
- `tee.c`    monitor, PMP, the dispatcher, victim and attacker apps, the pass/fail checks
- `aes.c`    aes-128 encrypt
- `htif.c`   spike console and exit
- `link.ld`  memory map, key in a 64-byte NAPOT region

## notes

PMP uses two NAPOT entries. Entry 0 covers the 64-byte key region, entry 1 is a catch-all giving
U-mode RWX over RAM. Entry 0 is lower-numbered so it wins for the key bytes, and M-mode is left
unlocked so the monitor can still read the key.

Locking uses the switching method: the monitor clears entry 0's R bit with `csrc` on the switch to
the attacker and sets it again with `csrs` elsewhere. The `csrc` is the instruction the glitch
targets, so the attack build just doesn't emit it.

The context switch is a one-shot dispatcher. Each app runs once, so the monitor doesn't track app
IDs or saved stack pointers, it launches the next stage and reconfigures PMP in between. Apps leave
through `ecall`, and an access fault lands in the same M-mode handler.

## limitations

These are known and left for the next pass, not oversights to hide:

- The catch-all entry gives U-mode RWX over all of RAM, including the monitor's code, stack and the
  `stage` variable. So the monitor's TCB isn't protected from a malicious app, only the key region
  is. A real TEE would reserve PMP entries for the monitor.
- The victim's AES round keys live on its U-mode stack, which is in that same RWX region. It isn't
  observable here because the attacker runs first, but the victim's working memory isn't isolated.
- General registers aren't scrubbed on the privilege switch, so leftover values can cross domains.

## on the real board

A few pieces only make sense on the X300 and aren't in the Spike version:

- Console: swap HTIF for the X300 UART (Freedom Metal).
- Trigger: the monitor raises a GPIO line while the attacker runs, as the reference for the
  ChipWhisperer. Nothing to trigger in simulation.
- The glitch: the Husky feeds the glitched clock and the `csrc` is the skip target. Spike can't
  glitch, so the attack build fakes the skip by not emitting that `csrc`.
- Read the PMP CSRs back after writing them to confirm the hardware accepted the config (WARL), and
  match the X300 memory map in `link.ld`.

## v2

The hardened version is the paper's countermeasure: duplicate the `csrc` so one skipped instruction
doesn't leave the region open, and encrypt the key in memory so a dump yields ciphertext. It goes on
top of the baseline, since the baseline is what gets glitched.
