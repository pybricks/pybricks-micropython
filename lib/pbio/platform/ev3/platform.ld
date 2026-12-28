OUTPUT_FORMAT("elf32-littlearm", "elf32-littlearm", "elf32-littlearm")
OUTPUT_ARCH(arm)

ENTRY(Entry)

MEMORY
{
    SRAM_PRU0  (rw)  : ORIGIN = 0x80000000, LENGTH = 64K
    SRAM_PRU1  (rw)  : ORIGIN = 0x80010000, LENGTH = 64K
    DDR        (rwx) : ORIGIN = 0xC0000000, LENGTH = 64M
    ARM_LRAM   (rwx) : ORIGIN = 0xFFFF0000, LENGTH = (8K - 16)
}

_minimal_stack_size = 4M;
/* AAPCS requires 8-byte stack alignment. All mode stacks in start.S are carved
   from here by subtracting multiples of 8, so this must be 8-byte aligned. */
pbdrv_stack_end = ORIGIN(DDR) + LENGTH(DDR) - 8;
/* Extra heap for large allocations (images, etc). */
pb_umm_heap_size = 2M;
/*
We declare this in this style rather than creating a section.
If we do create a section, the loader (U-boot) will always clear it.
This defeats what we are trying to do to determine reset causes.
*/
ev3_persistent_data = ORIGIN(ARM_LRAM) + LENGTH(ARM_LRAM);

SECTIONS
{
    .text :
    {
        . = ALIGN(4);
        *(.text)
        *(.text.*)
    } > DDR

    .rodata :
    {
        . = ALIGN(4);
        *(.rodata)
        *(.rodata.*)
    } > DDR

    /* External firmware binaries */
    .firmware :
    {
        . = ALIGN(4);
        pbdrv_rproc_ev3_pru0_fw_start = .;
        KEEP(*(.pru0));
        . = ALIGN(4);
        pbdrv_rproc_ev3_pru0_fw_end = .;
        pbdrv_rproc_ev3_pru1_fw_start = .;
        KEEP(*(.pru1));
        . = ALIGN(4);
        pbdrv_rproc_ev3_pru1_fw_end = .;
    } >DDR

    .data :
    {
        . = ALIGN(4);
        *(.data)
        *(.data.*)
    } > DDR

    /* The firmware metadata reports this section's start and size as where
       to patch the hub name, so it must hold the name and nothing else. In
       particular, do not align inside the section: that would pad between
       the section start and the name, and the patched name would land that
       many bytes early. */
    .name :
    {
        *(.name) /* customizable hub name */
    } > DDR

    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        _bss_start = .;
        *(.bss)
        *(.bss.*)
        /* Put DMA RX buffers here so that they never share cache lines with
           unrelated data. This makes sure that they can be invalidated properly. */
        . = ALIGN(32);
        *(.dma)
        . = ALIGN(32);
        _bss_end = .;
    } > DDR

    /* Uninitialized (not zeroed at startup) data section */

    .noinit (NOLOAD) :
    {
        . = ALIGN(4);
        *(.noinit)

        . = ALIGN(4);
        pb_umm_heap_start = .;
        . = . + pb_umm_heap_size;
        pb_umm_heap_end = .;
    } > DDR

    /* Exception vector table */
    .vector :
    {
        . = ALIGN(4);
        KEEP(*(.vector));
    } > ARM_LRAM


    /* u-boot loads the firmware ELF to 0xC1090000 (1 MiB) and copies the
       sections from there, clearing NOBITS sections on the way. Everything
       above must therefore end below that address. */
    ASSERT(ADDR(.noinit) + SIZEOF(.noinit) <= 0xC1090000, "firmware RAM sections overlap the u-boot load area at 0xC1090000")

    /* Large uninitialized buffers (speech engine, speech data) live above the
       u-boot load area. */
    .bigbuf 0xC1200000 (NOLOAD) :
    {
        . = ALIGN(32);
        *(.bigbuf)
        . = ALIGN(32);
    } > DDR

    /* MicroPython uses pbdrv_stack_start as the lowest address the stack
       may grow down to, so large buffers must not lie above it. */
    /* The stack reservation comes after the large buffers: MicroPython uses
       pbdrv_stack_start as the lowest address the stack may grow down to. */
    .stack :
    {
        . = ALIGN(4);
        pbdrv_stack_start = .;
        . = . + _minimal_stack_size; /* will cause linker error if there is not enough space for stack. */
        . = ALIGN(4);
    } > DDR

    ASSERT(pbdrv_stack_start >= ADDR(.bigbuf) + SIZEOF(.bigbuf), "MicroPython stack limit reaches into .bigbuf")

    /* Shared on-chip SRAM */
    .shared0 (NOLOAD) :
    {
        *(.shared0)
    } > SRAM_PRU0
    .shared1 (NOLOAD) :
    {
        *(.shared1)
    } > SRAM_PRU1
}
