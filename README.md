# Glitching Past RISC-V PMP

ECE 695 final project: Maasil Wani, Mir Yim, Arya Reddyvari, Alexander Avilez.

This project replicates *Bypassing Isolated Execution on RISC-V with Fault Injection*
(Nashimoto et al.). A clock glitch on the instruction that updates PMP (`csrc pmpcfg0`)
lets an untrusted U-mode application read a victim's protected AES key. The target is a
Hex Five X300 on an Arty A7-100T, clocked and reset by a ChipWhisperer Husky. We also
evaluate a defense, Jump Address Masking (JAM).

Branch `main` holds the Spike proof of concept (TEE + JAM). This branch (`fpga-glitch`)
adds the FPGA port, the builds, our multizone-fpga changes and the ChipWhisperer scripts.
For the results, see `docs/`.

## Layout

| Folder | Contents |
|---|---|
| `spike/` | TEE in the Spike simulator: M-mode monitor, AES victim, memory-dump attacker, JAM (see `spike/README.md`) |
| `fpga/tee/` | TEE ported to the X300, **without JAM** (see `fpga/tee/README.md` for the changes from Spike) |
| `fpga/tee_jam/` | The same TEE **with JAM** (`-DJAM_ENABLE`, `jam.h`, `jam.ld`, `pmp_config.h`) |
| `builds/` | Ready-to-flash `.mcs` files (bitstream + firmware) and the bitstream `.bit` |
| `multizone-fpga/` | Our changes to [hex-five/multizone-fpga](https://github.com/hex-five/multizone-fpga): Husky clock and reset inputs |
| `chipwhisperer/` | Husky notebooks and the two overnight sweep scripts |
| `docs/` | Presentation (`presentation.pdf`) and report (`report.tex`, USENIX template) |

## Builds (`builds/`)

Each firmware `.mcs` holds the bitstream at `0x0` and the firmware at `0x400000`. Flash it
to the Arty's SPI flash with the Vivado Hardware Manager (part `s25fl128sxxxxxx0-spi-x1_x2_x4`).

| File | What it is | Expected run with no glitch |
|---|---|---|
| `tee_65M_1Mbaud.mcs` | Non-JAM TEE, 65 MHz, UART 1 Mbaud. **Used for the overnight non-JAM sweep** | `BLOCKED` |
| `tee_attack.mcs` | Non-JAM TEE with the PMP update left out (models a perfect skip; detector test) | `LEAKED` |
| `tee_jam.mcs` | JAM TEE, 65 MHz, 1 Mbaud. **Used for the overnight JAM sweep** | `BLOCKED` |
| `tee_jam_attack.mcs` | JAM TEE with the PMP update left out | `DETECTED` |
| `X300ArtyDevKitFPGAChip.bit` | X300 bitstream with the Husky clock/reset inputs, used by `make mcs` | — |

**Without the Husky clock the core does not run.**

## Wiring

| Signal | Husky | Arty | Notes |
|---|---|---|---|
| Clock + glitches | HS2 | JB pin 3 (D15) | 100 Ω series resistor, 10 kΩ to GND at the Arty |
| Reset (active low) | nRST | JB pin 1 (E15) | pull-up in the FPGA |
| Trigger | TIO4 (20-pin pin 16) | JA pin 1 (GPIO 8) | high around the PMP update |
| Ground | GND | GND | |

The host is connected to both boards over USB. The Arty's UART shows up as `/dev/ttyUSB1`.

## Building the firmware

You need `riscv64-unknown-elf-gcc` (tested with 10.2) and, for `make mcs`, Vivado 2021.1
(override with `VIVADO_SETTINGS=...`).

```bash
cd fpga/tee
make CPU_HZ=65000000 BAUD=1000000        # tee.bin, tee_attack.bin
make CPU_HZ=65000000 BAUD=1000000 mcs    # + combine with builds/X300ArtyDevKitFPGAChip.bit
make check                               # show the glitch target (csrc pmpcfg0) in the disassembly

cd ../tee_jam
make && make mcs                         # 65 MHz / 1 Mbaud by default -> tee_jam.mcs, tee_jam_attack.mcs
```

The firmware built from this source is byte-identical to the firmware in the `.mcs` files above.

## Rebuilding the bitstream

The full multizone-fpga tree is several GB, so only our changes are included:

```bash
git clone --recursive https://github.com/hex-five/multizone-fpga
cd multizone-fpga
git checkout e2048252c6ceafd1c650e390858118dca755e972   # the commit we used
git apply /path/to/this/repo/multizone-fpga/extclk.patch
source /tools/Xilinx/Vivado/2021.1/settings64.sh
export RISCV=/usr
J8=/usr/lib/jvm/java-8-openjdk-amd64/bin/java          # the build needs Java 8
mkdir -p .pyshim && ln -sf /usr/bin/python2 .pyshim/python   # the bootrom build needs `python` = Python 2
PATH=$PWD/.pyshim:$PATH make -f Makefile.x300arty100devkit mcs \
  SBT="$J8 -Dsbt.override.build.repos=true -jar $PWD/rocket-chip/sbt-launch.jar ++2.12.4" \
  FIRRTL="$J8 -Xmx4G -Xss16M -cp $PWD/rocket-chip/firrtl/utils/bin/firrtl.jar firrtl.Driver"
```

The result is `builds/x300arty100devkit/obj/X300ArtyDevKitFPGAChip.bit` (about 15 min in
Vivado). Make only watches `src/main/scala`, so after changing only `fpga-shells` or the XDC,
delete `builds/` to force a rebuild.

| File (`multizone-fpga/files/`) | Change |
|---|---|
| `FPGAChip.scala` | New `husky_clk` input through an IBUFG; it is the clock of the whole core instead of the MMCM's 65 MHz |
| `ArtyShell.scala` | New `husky_rst_n` input, ANDed into the reset |
| `arty-master.xdc` | `husky_clk` on D15 (pull-down, 15.385 ns clock constraint), `husky_rst_n` on E15 (pull-up) |

`tools/write_cfgmem.tcl` comes from fpga-shells and is used by `make mcs`.

## ChipWhisperer (`chipwhisperer/`)

You need the ChipWhisperer Python package (5.x) and pyserial. Close every notebook that uses
the Husky before starting a script.

| File | Purpose |
|---|---|
| `glitchloop.ipynb` | Glitch-shape characterization on a loop counter (finds the width/offset regions) |
| `tee_glitch.ipynb` | Non-JAM TEE: Husky setup, detector checks, first `ext_offset` sweep, 50/50 success test |
| `tee_sweep_full.py` | **Overnight non-JAM sweep**: 60 shapes × every cycle of the trigger window (536,520 tries). Flash `tee_65M_1Mbaud.mcs` |
| `tee_sweep_jam.py` | **Overnight JAM sweep**: the same grid on the JAM build (261,600 tries). Flash `tee_jam.mcs` |

```bash
cd chipwhisperer
python tee_sweep_full.py --check                 # ~10 s of basic tests, writes nothing
nohup python tee_sweep_full.py > sweep.log 2>&1 &
```

Results are appended to a CSV after every try. If a run is stopped, restarting it skips the
tries already done.

## Results (summary; details in `docs/`)

| | Tries | Key leaked | Faulted update caught |
|---|---|---|---|
| No defense | 536,520 | **70** (best setting: 50/50) | — |
| JAM | 261,600 | **0** | 99 / 99 |
