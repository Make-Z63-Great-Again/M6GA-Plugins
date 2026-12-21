DESCRIBE = 0x41057aec;
SECTIONS { . = 0x41782040; .cave : { *(.cave) } /DISCARD/ : { *(.text) *(.data) *(.bss) } }
