; FILE: /TRINITYX/kernel/arch/idt_asm.asm
global load_idt

load_idt:
    lidt [rdi] ; Load IDT pointer dari argumen pertama (rdi - SysV ABI)
    ret
; Menandai stack sebagai non-executable (menghilangkan peringatan linker
; "missing .note.GNU-stack section implies executable stack").
section .note.GNU-stack noalloc noexec nowrite progbits
