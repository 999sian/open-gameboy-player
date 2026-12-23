/* SameBoy GC: GBA controller program, linked to run from EWRAM (multiboot). */

OUTPUT_ARCH(arm)
ENTRY(_start)

MEMORY {
	ewram : ORIGIN = 0x02000000, LENGTH = 256K
}

SECTIONS {
	.text : {
		KEEP(*(.header))
		*(.text .text.*)
		*(.rodata .rodata.*)
		*(.data .data.*)
		/* The multiboot transfer works in 8-byte units. */
		. = ALIGN(8);
	} > ewram

	.bss (NOLOAD) : {
		__bss_start = .;
		*(.bss .bss.* COMMON)
		. = ALIGN(4);
		__bss_end = .;
	} > ewram

	/DISCARD/ : {
		*(.ARM.exidx* .ARM.extab* .comment .note*)
	}
}
