SECTIONS { . = 0x41784040; .cave : { *(.cave) } /DISCARD/ : { *(.text) *(.data) *(.bss) } }
