/*
 * TRINITY-X UEFI CRT0 x86_64.
 *
 * Keep this deliberately identical in calling convention to GNU-EFI's
 * proven crt0: firmware enters _start with the Microsoft x64 ABI, GNU-EFI
 * _relocate() is called with the SysV ABI, and efi_main() is then called
 * with the original firmware arguments in the SysV registers expected by
 * GNU-EFI applications.
 */
    .text
    .align 4
    .globl _start
    .type _start, @function
_start:
    subq $8, %rsp
    pushq %rcx
    pushq %rdx

    lea ImageBase(%rip), %rdi
    lea _DYNAMIC(%rip), %rsi

    /* Preserve the firmware arguments while relocation runs. */
    popq %rcx
    popq %rdx
    pushq %rcx
    pushq %rdx
    call _relocate

    /* Restore ImageHandle/SystemTable for the GNU-EFI C entry point. */
    popq %rdi
    popq %rsi
    call efi_main
    addq $8, %rsp

.exit:
    ret
.size _start, .-_start

    /* Dummy PE/COFF relocation block required by UEFI. */
    .data
.dummy0:
.dummy1:
    .long 0

#define IMAGE_REL_ABSOLUTE 0
    .section .reloc, "a"
    .long .dummy1-.dummy0
    .long 10
    .word (IMAGE_REL_ABSOLUTE << 12) + 0

    .section .note.GNU-stack,"",@progbits
