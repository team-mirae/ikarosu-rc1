/*
 * ikarosu-rc1 in the RC1's application region (flash-layout.md): 0x08010000-0x0802FFFF, 128 KB, where Topre's
 * updater jumps. The updater (0x08000000-0x0800FFFF) and the settings area (0x08030000-) are never part of this
 * image. RAM 0x20000000-0x2000FFFF (SRAM1 + SRAM2, contiguous); initial SP at the top (platform.md). No heap.
 *
 * SPDX-License-Identifier: MIT
 */
ENTRY(Reset_Handler)

MEMORY
{
    APP (rx)  : ORIGIN = 0x08010000, LENGTH = 128K
    RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 64K
}

_estack = ORIGIN(RAM) + LENGTH(RAM); /* 0x20010000: vector word 0 */
_msp_reserve = 4096;                 /* main stack: at least this much above .bss */

SECTIONS
{
    .isr_vector ORIGIN(APP) :
    {
        KEEP(*(.isr_vector))
    } > APP

    .text :
    {
        *(.text .text.*)
        *(.glue_7) *(.glue_7t) *(.vfp11_veneer) *(.v4_bx)
    } > APP

    .rodata :
    {
        . = ALIGN(4);
        KEEP(*(.rodata.rc1_identity))
        *(.rodata .rodata.*)
        . = ALIGN(4);
    } > APP

    .ARM.exidx :
    {
        *(.ARM.exidx* .gnu.linkonce.armexidx.*)
    } > APP

    .data : ALIGN(4)
    {
        _sdata = .;
        *(.data .data.*)
        . = ALIGN(4);
        _edata = .;
    } > RAM AT > APP
    _sidata = LOADADDR(.data);

    .bss (NOLOAD) : ALIGN(4)
    {
        _sbss = .;
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > RAM

    _image_end = LOADADDR(.data) + SIZEOF(.data);

    /DISCARD/ :
    {
        *(.init) *(.fini) *(.init_array*) *(.fini_array*) *(.preinit_array*) *(.ctors) *(.dtors)
    }
}

ASSERT(_image_end <= ORIGIN(APP) + LENGTH(APP), "image does not fit the 128 KB application region")
ASSERT(_ebss + _msp_reserve <= _estack, "less than 4096 B of RAM left for the main stack")
ASSERT(vector_table == ORIGIN(APP), "vector table must be at 0x08010000")
