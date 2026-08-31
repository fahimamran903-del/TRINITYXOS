; TRINITY-X AP bootstrap trampoline. Built as a flat binary and copied below 1 MiB.
BITS 16
org 0x8000

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax

    lgdt [gdt_ptr]
    mov eax, [cr3_phys]
    mov cr3, eax

    mov eax, cr4
    or eax, (1 << 5)          ; CR4.PAE
    mov cr4, eax

    mov ecx, 0xC0000080       ; IA32_EFER
    rdmsr
    or eax, (1 << 8)          ; EFER.LME
    wrmsr

    mov eax, cr0
    or eax, 0x80000001        ; CR0.PG | CR0.PE
    mov cr0, eax

    jmp 0x08:pm_entry

BITS 32
pm_entry:
    mov ax, 0x18
    mov ds, ax
    mov es, ax
    mov ss, ax
    jmp 0x10:lm_entry

BITS 64
lm_entry:
    mov rsp, [stack_top]
    xor rbp, rbp
    mov edi, [ap_apic_id]
    call [entry64]
.hang:
    cli
    hlt
    jmp .hang

ALIGN 8
; Unique markers are patched by the BSP. They avoid fragile hard-coded offsets.
cr3_phys:   dd 0x33524354
ap_apic_id: dd 0x44495041
stack_top:  dq 0x4B43415453525854
entry64:    dq 0x5952544E45545254

gdt_base_marker: dd 0x47544442
gdt:
    dq 0
    ; 0x08: 32-bit protected-mode code
    dw 0xFFFF, 0, 0x9A00, 0x00CF
    ; 0x10: 64-bit code (L=1, D=0)
    dw 0xFFFF, 0, 0x9A00, 0x00A0
    ; 0x18: flat data
    dw 0xFFFF, 0, 0x9200, 0x00CF

gdt_ptr:
    dw gdt_end - gdt - 1
    dd 0x47545042
gdt_end:
