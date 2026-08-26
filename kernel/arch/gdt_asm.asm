global gdt_flush
gdt_flush:
    lgdt [rdi]
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    pop rax          ; return addr
    push 0x08        ; kernel CS
    push rax
    o64 retf         ; far return -> reload CS
gdt_flush_end:

global tss_flush
tss_flush:
    mov ax, 0x28
    ltr ax
    ret

section .note.GNU-stack noalloc noexec nowrite progbits
