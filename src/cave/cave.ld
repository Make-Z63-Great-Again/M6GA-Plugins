DESCRIBE_BODY = 0x41057af0;
SECTIONS { . = 0x41783040; .cave : { *(.cave) } /DISCARD/ : { *(.text) *(.data) *(.bss) } }
