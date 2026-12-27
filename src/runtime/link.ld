PHDRS
{
	headers PT_PHDR PHDRS FLAGS(4);
	interp PT_INTERP FLAGS(4);
	text PT_LOAD FILEHDR PHDRS FLAGS(5);
	data PT_LOAD FLAGS(6);
	dynamic PT_DYNAMIC FLAGS(6);
}

SECTIONS
{
	. = 0x100000 + SIZEOF_HEADERS;

	.interp : { *(.interp) } :text :interp
	.hash : { *(.hash) } :text
	.dynsym : { *(.dynsym) } :text
	.dynstr : { *(.dynstr) } :text
	.rel.dyn : { *(.rel.dyn) } :text
	.rel.plt : { *(.rel.plt) } :text
	.plt : { *(.plt) } :text
	.text : { *(.text .text.*) } :text
	.rodata : { *(.rodata .rodata.*) } :text

	. = ALIGN(0x1000);
	.init_array : { *(.init_array) } :data
	.fini_array : { *(.fini_array) } :data
	.dynamic : { *(.dynamic) } :data :dynamic
	.got : { *(.got .got.plt) } :data
	.data : { *(.data .data.*) } :data
	.bss : { *(.bss .bss.*) *(COMMON) } :data

	/DISCARD/ :
	{
		*(.comment)
		*(.ARM.attributes)
		*(.ARM.exidx)
		*(.ARM.extab)
		*(.eh_frame)
	}
}
