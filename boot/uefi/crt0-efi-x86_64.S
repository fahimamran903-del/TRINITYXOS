/*
 * TRINITY-X KERNEL PROJECT
 * /TRINITYX/boot/uefi/crt0-efi-x86_64.S
 *
 * VERSi ULTIMATE: Kebal ASLR, konversi ABI lintas platform, penandaan ukuran 
 * simbol pelacakan GDB, dan pengisolasian seksi data relokasi PE/COFF.
 */

    .text
    .align 16
    .globl _start
    .type _start, @function

_start:
    /* * 1. Amankan Argumen UEFI (Microsoft x64 Calling Convention)
     * %rcx = ImageHandle, %rdx = SystemTable
     */
    pushq   %rcx
    pushq   %rdx

    /* * 2. Ambil alamat dasar saat dimuat (ImageBase) menggunakan RIP-relative 
     */
    leaq    _start(%rip), %rcx
    
    /* * 3. Panggil fungsi relokasi internal sebelum masuk ke kode C
     */
    call    _relocate_efi

    /* * 4. Kembalikan argumen asli UEFI untuk efi_main
     */
    popq    %rsi                /* Argumen 2: SystemTable (System V ABI menggunakan %rsi) */
    popq    %rdi                /* Argumen 1: ImageHandle (System V ABI menggunakan %rdi) */

    /* * 5. Selaraskan Stack ke 16-byte & Berikan Shadow Space (32 bytes)
     */
    subq    $40, %rsp
    call    efi_main
    addq    $40, %rsp
    ret

/* Penambahan Informasi Ukuran Simbol untuk Penanganan GDB Debugger Trace */
.size _start, .-_start

/*
 * Fungsi Relokasi Dinamis Manual untuk x86_64 EFI
 */
    .align 16
    .type _relocate_efi, @function
_relocate_efi:
    leaq    _DYNAMIC(%rip), %rax
    testq   %rax, %rax
    jz      .L_relocate_done

    movq    $0, %r8             /* %r8  = Alamat Tabel Rela */
    movq    $0, %r9             /* %r9  = Ukuran Tabel Rela */
    movq    $0, %r10            /* %r10 = Ukuran satu Entri Rela */

.L_find_rela_loop:
    movq    (%rax), %r11        /* d_tag */
    testq   %r11, %r11          /* DT_NULL? */
    jz      .L_process_rela

    cmpq    $7, %r11            /* DT_RELA = 7 */
    jne     .L_check_relasz
    movq    8(%rax), %r8        /* d_ptr (Alamat Rela) */
    addq    %rcx, %r8           /* Sesuaikan dengan ImageBase */
    jmp     .L_next_dyn

.L_check_relasz:
    cmpq    $8, %r11            /* DT_RELASZ = 8 */
    jne     .L_check_relaent
    movq    8(%rax), %r9        /* d_val (Total Ukuran Rela) */
    jmp     .L_next_dyn

.L_check_relaent:
    cmpq    $9, %r11            /* DT_RELAENT = 9 */
    jne     .L_next_dyn
    movq    8(%rax), %r10       /* d_val (Ukuran per Entri) */

.L_next_dyn:
    addq    $16, %rax           /* Pindah ke entri dinamis berikutnya */
    jmp     .L_find_rela_loop

.L_process_rela:
    testq   %r8, %r8
    jz      .L_relocate_done
    testq   %r9, %r9
    jz      .L_relocate_done

.L_rela_loop:
    cmpq    $0, %r9
    jle     .L_relocate_done

    /* Baca struktur Elf64_Rela */
    movq    (%r8), %rdx         /* r_offset */
    movq    8(%r8), %r11        /* r_info */
    movq    16(%r8), %r12       /* r_addend */

    /* Ekstraksi tipe relokasi (32-bit terbawah dari r_info) */
    movl    %r11d, %r11d
    cmpq    $8, %r11            /* R_X86_64_RELATIVE = 8 */
    jne     .L_skip_reloc

    /* Hitung alamat target absolut: *(ImageBase + r_offset) = ImageBase + r_addend */
    addq    %rcx, %rdx          /* Target Address */
    movq    %rcx, %r13
    addq    %r12, %r13          /* Relocated Value */
    movq    %r13, (%rdx)        /* Tulis kembali ke memori */

.L_skip_reloc:
    addq    %r10, %r8           /* Pindah ke entri berikutnya sesuai DT_RELAENT */
    subq    %r10, %r9           /* Kurangi sisa ukuran tabel */
    jmp     .L_rela_loop

.L_relocate_done:
    ret

/* Penambahan Informasi Ukuran Simbol untuk Fungsi Relokasi */
.size _relocate_efi, .-_relocate_efi

/* * Penataan Visibilitas Relokasi:
 * Memastikan seksi .reloc diisolasi dengan penanda hak alokasi memori "a" 
 * agar dikenali dengan tepat sebagai basis data relokasi oleh subsystem EFI.
 */
.section .reloc, "a"
.long 0
.long 10
.word 0

/* Mencegah executable stack secara implisit untuk standar proteksi modern */
.section .note.GNU-stack,"",@progbits