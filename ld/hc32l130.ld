/* HC32L130F8UA: 64 KB flash @0x00000000, 8 KB SRAM @0x20000000 */
MEMORY
{
  FLASH (rx)  : ORIGIN = 0x00001000, LENGTH = 28K   /* app slot; bootloader below, staging + settings above */
  RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 8K
}
_estack = ORIGIN(RAM) + LENGTH(RAM);
ENTRY(reset_handler)
SECTIONS
{
  .text : {
    KEEP(*(.vectors))
    *(.text*) *(.rodata*)
    . = ALIGN(4);
    _etext = .;
  } > FLASH
  .data : AT(_etext) {
    _sdata = .; *(.data*); . = ALIGN(4); _edata = .;
  } > RAM
  .noinit (NOLOAD) : { *(.noinit*) } > RAM
  .bss (NOLOAD) : {
    _sbss = .; *(.bss*) *(COMMON); . = ALIGN(4); _ebss = .;
  } > RAM
}
