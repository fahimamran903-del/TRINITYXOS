/*
 * TRINITY-X KERNEL PROJECT
 * /TRINITYX/boot/bios/boot.S
 *
 * Sektor Boot MBR Mandiri (512 Byte). 
 * Berjalan pada lingkungan 16-bit Real Mode di alamat fisik 0x7C00.
 *
 * VERSI ULTIMATE: Dilengkapi dengan penanganan kliring register EBX (Page 0)
 * untuk menjamin teks peringatan arsitektur pasti muncul di semua variasi BIOS.
 */

    .code16
    .text
    .globl _start

_start:
    /* Sinkronisasi total register segmen (Data, Extra, Stack) ke 0x0000 */
    xorw    %ax, %ax
    movw    %ax, %ds
    movw    %ax, %es
    movw    %ax, %ss
    
    /* Inisialisasi Stack Pointer aman tepat di batas bawah memori boot 0x7C00 */
    movw    $0x7C00, %sp

    /* * PERBAIKAN: Bersihkan register EBX (menyetel %bh = 0 & %bl = 0).
     * Ini memaksa interupsi video mengarah ke Display Page 0 (Halaman Aktif)
     * dan mencegah teks tidak muncul akibat nilai sampah pasca-POST firmware BIOS rewel.
     */
    xorl    %ebx, %ebx 
    
    /* Muat pointer memori string pesan kesalahan.
     * PERBAIKAN: RIP-relative addressing (%rip) TIDAK ADA di 16-bit Real Mode
     * (register RIP hanya eksis di Long Mode 64-bit) — kode asli ini tidak akan
     * pernah dirakit/berjalan dengan benar oleh assembler .code16.
     * Karena bootloader di-link dengan '-Ttext 0x7C00', gunakan alamat absolut
     * biasa yang sudah dihitung oleh linker. */
    movw    $.L_error_msg, %si

.L_print_loop:
    lodsb                   /* Salin byte dari (%si) ke %al, lalu naikkan %si */
    testb   %al, %al        /* Evaluasi karakter sentinel NULL (0) untuk memutus loop */
    jz      .L_halt_system
    
    /* INT 10h, AH=0Eh: Tulis Karakter Teks dalam Mode Teletype */
    movb    $0x0E, %ah
    int     $0x10
    jmp     .L_print_loop

.L_halt_system:
    /* Cetak Carriage Return (\r) untuk mengembalikan kursor ke ujung kiri */
    movb    $0x0E, %ah
    movb    $0x0D, %al
    int     $0x10
    
    /* Cetak Line Feed (\n) untuk menurunkan kursor satu baris baru */
    movb    $0x0A, %al
    int     $0x10

.L_freeze:
    cli                     /* Matikan interupsi perangkat keras secara permanen */
    hlt                     /* Istirahatkan inti prosesor */
    jmp     .L_freeze       /* Trap perulangan jika terjadi interupsi tak terduga (NMI) */

/* Blok Konten String Kesalahan Arsitektur */
.L_error_msg:
    .ascii "[-] TRINITY-X ARCHITECTURE FAULT: Legacy BIOS Booting Detected."
    .ascii "\r\n[-] This hybrid operating system requires a native x86_64 UEFI environment."
    .ascii "\r\n[-] System halted. Please enable UEFI Mode / Secure Boot in your BIOS."
    .byte   0

/* Padding Sektor: Mengisi sisa ruang kosong agar biner berukuran tepat 510 byte */
.org 510
/* Tanda tangan Boot Sektor MBR standar (Magic Boot Signature) */
.word 0xAA55