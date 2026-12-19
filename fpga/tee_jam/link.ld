/* Linker script: tee-poc on the X300 (Arty A7-100T).
 *
 * tee-poc (Spike) put everything in 256 MB of RAM at 0x80000000. The X300:
 *   - bootrom jumps to 0x20400000 = SPI flash offset 4 MB, code runs from flash (XIP)
 *   - RAM is the 64 KB DTIM at 0x80000000
 * So: code + constants in flash; .data and the key are stored in flash and
 * copied to RAM by start.S; .bss, shared memory and stacks only take RAM.
 */

OUTPUT_ARCH("riscv")
ENTRY(_start)

MEMORY
{
  flash (rx)  : ORIGIN = 0x20400000, LENGTH = 12M
  ram   (rwx) : ORIGIN = 0x80000000, LENGTH = 64K
}

SECTIONS
{
  /* _start must sit exactly at 0x20400000. */
  .text : {
    KEEP(*(.text.init))
    *(.text .text.*)
  } > flash

  .rodata : {
    *(.rodata .rodata.*)
    *(.srodata .srodata.*)
    /* JAM: the masked app entry addresses (constants, so flash; on Spike
     * tee-poc put .jam in RAM because everything was in RAM). */
    . = ALIGN(4);
    KEEP(*(.jam))
  } > flash

  /* Initialised variables: in RAM, initial values in flash (copied by start.S). */
  .data : ALIGN(8) {
    _data_start = .;
    PROVIDE(__global_pointer$ = . + 0x800);
    *(.data .data.*)
    *(.sdata .sdata.*)
    . = ALIGN(4);
    _data_end = .;
  } > ram AT > flash
  _data_load = LOADADDR(.data);

  .bss (NOLOAD) : ALIGN(4) {
    _bss_start = .;
    *(.sbss .sbss.*)
    *(.bss .bss.*)
    *(COMMON)
    . = ALIGN(4);
    _bss_end = .;
  } > ram

  /* The key: its own 64-byte, 64-aligned region (one NAPOT PMP entry).
   * Lives in RAM like app 2's key in the paper; initial value in flash,
   * copied by start.S. */
  .secret : ALIGN(64) {
    _secret_start = .;
    KEEP(*(.secret))
    . = _secret_start + 64;
    _secret_end = .;
  } > ram AT > flash
  _secret_load = LOADADDR(.secret);

  .shared (NOLOAD) : ALIGN(16) {
    _shared_start = .;
    . = . + 128;
    _shared_end = .;
  } > ram

  .stacks (NOLOAD) : ALIGN(16) {
    . = . + 4096;
    _u_stack_top = .;
    . = . + 4096;
    _m_stack_top = .;
  } > ram
}
