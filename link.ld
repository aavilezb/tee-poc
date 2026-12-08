OUTPUT_ARCH("riscv")
ENTRY(_start)

MEMORY {
  RAM (rwxa) : ORIGIN = 0x80000000, LENGTH = 256M
}

SECTIONS {
  . = 0x80000000;

  .text : {
    KEEP(*(.text.init))
    *(.text .text.*)
  } > RAM

  .rodata : {
    *(.rodata .rodata.*)
    *(.srodata .srodata.*)
  } > RAM

  .jam : {
    KEEP(*(.jam))
  } > RAM

  .data : {
    . = ALIGN(8);
    PROVIDE(__global_pointer$ = . + 0x800);
    *(.data .data.*)
    *(.sdata .sdata.*)
  } > RAM

  .htif : { *(.htif) } > RAM

  .bss : {
    __bss_start = .;
    *(.sbss .sbss.*)
    *(.bss .bss.* COMMON)
    __bss_end = .;
  } > RAM

  . = ALIGN(64);
  .secret : {
    _secret_start = .;
    KEEP(*(.secret))
    . = _secret_start + 64;
    _secret_end = .;
  } > RAM

  . = ALIGN(16);
  .shared (NOLOAD) : {
    _shared_start = .;
    . = . + 128;
    _shared_end = .;
  } > RAM

  . = ALIGN(16);
  .stacks (NOLOAD) : {
    . = . + 4096;
    _u_stack_top = .;
    . = . + 4096;
    _m_stack_top = .;
  } > RAM
}
