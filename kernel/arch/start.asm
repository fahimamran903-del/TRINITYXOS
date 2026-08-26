; ============================================================================
; TRINITY-X KERNEL - 64-bit Entry Point (start.asm)
; ============================================================================
; Arsitektur  : x86_64
; Toolchain   : NASM (nasm -f elf64 -g -F dwarf)
; Linker      : ld dengan linker.ld (VMA = 0xffffffff80000000)
; Load Address: Fisik SEMBARANG, dipilih dinamis oleh bootloader UEFI
;               (lihat boot/uefi/main.c -> LoadKernelFile / AllocateAnyPages)
; ============================================================================
; Alur eksekusi:
;   1. Bootloader UEFI (boot/uefi/main.c) me-load ELF kernel ini ke alamat
;      fisik SEMBARANG (AllocatePages/AllocateAnyPages), lalu MEMBANGUN
;      dan MENGAKTIFKAN SENDIRI page table (identity map 0-4GB + pemetaan
;      higher-half tiap segmen PT_LOAD ke lokasi fisik dinamis tsb), lalu
;      melompat langsung ke _start ini dengan CR3 sudah valid, RSP sudah
;      menunjuk kernel stack yang valid, dan RDI = pointer ke
;      TRINITYX_BOOT_PARAMETERS.
;   2. Bersihkan BSS (jaga-jaga, walau loader UEFI sudah menol-kannya).
;   3. Pindah ke stack internal kernel (BSS, sudah otomatis ikut terpetakan).
;   4. Teruskan BootParams (RDI) apa adanya ke kernel_main().
;   5. Halt jika kernel_main() kembali (tidak seharusnya terjadi).
;
; PERBAIKAN PENTING: versi sebelumnya dari file ini MEMBANGUN ULANG page
; table dari nol di alamat fisik hardcoded (0x200000+) dengan asumsi kernel
; dimuat oleh loader sederhana secara fisik tepat di 0x100000 — asumsi ini
; SALAH untuk alur boot UEFI di atas, karena ELF loader di main.c memakai
; AllocateAnyPages (alamat fisik sembarang, bukan 0x100000). Menimpa CR3
; dengan page table itu akan menghapus pemetaan kode yang SEDANG dieksekusi
; sehingga instruksi berikutnya nyaris pasti page fault/triple fault. Kode
; itu juga menge-nol-kan RDI/RSI sebelum memanggil kernel_main(), padahal
; kernel_main() butuh pointer TRINITYX_BOOT_PARAMETERS di RDI. Kedua bug ini
; membuat kernel tidak mungkin boot sama sekali lewat jalur UEFI — sudah
; dihapus/diperbaiki di bawah.
; ============================================================================

[BITS 64]

; ----------------------------------------------------------------------------
; SECTION .text.boot - Ditempatkan paling awal oleh linker script
; ----------------------------------------------------------------------------
SECTION .text.boot

; Ekspor simbol entry point
GLOBAL _start

; Impor simbol dari C/linker
EXTERN kernel_main
EXTERN _bss_start
EXTERN _bss_end

; ----------------------------------------------------------------------------
; _start : Entry point kernel. CR3/paging SUDAH aktif dan valid ketika kita
;          tiba di sini (disiapkan oleh bootloader UEFI). RDI berisi pointer
;          TRINITYX_BOOT_PARAMETERS* yang WAJIB diteruskan ke kernel_main().
; ----------------------------------------------------------------------------
_start:
    ; 1. Matikan interupsi sampai IDT kernel sendiri siap (idt_init)
    cli

    ; 2. Simpan pointer BootParams (RDI) dulu — sebentar lagi RSP dipindah
    ;    ke stack internal kernel, tapi RDI (register, bukan stack) tidak
    ;    ikut berubah oleh operasi itu sehingga sebenarnya aman; disimpan
    ;    eksplisit ke R12 (callee-saved) agar niatnya jelas dan tahan
    ;    terhadap perubahan kode di masa depan.
    mov r12, rdi

    ; 3. Bersihkan BSS (.bss) agar semua data global bernilai nol.
    ;    _bss_start dan _bss_end diekspor oleh linker.ld. Bootloader UEFI
    ;    sebenarnya sudah menol-kan area ini saat memuat segmen PT_LOAD
    ;    (memsz > filesz -> sisa di-zero), jadi loop ini murni jaring
    ;    pengaman tambahan dan aman untuk dijalankan ulang (idempotent).
    mov rdi, _bss_start
    mov rcx, _bss_end
    sub rcx, rdi                ; hitung ukuran BSS dalam byte
    shr rcx, 3                  ; ubah ke qword (bagi 8)
    xor rax, rax
    rep stosq                   ; isi dengan 0

    ; 4. Pindah ke stack internal kernel sendiri (di .bss, sudah otomatis
    ;    ikut terpetakan oleh bootloader karena satu segmen PT_LOAD dengan
    ;    sisa kernel). Ini membebaskan kernel dari ketergantungan pada
    ;    umur/lokasi stack sementara 4MB yang dialokasikan bootloader.
    lea rsp, [rel _stack_top]

    ; 5. Siapkan parameter untuk kernel_main (ABI System V: argumen ke-1 = RDI)
    mov rdi, r12                 ; TRINITYX_BOOT_PARAMETERS* dari bootloader

    ; 6. Panggil fungsi utama kernel (dalam C). Kernel tidak boleh kembali,
    ;    tapi jika kembali, kita halt.
    call kernel_main

    ; 7. Halt (tidak akan sampai sini dalam kondisi normal)
.hang:
    cli
    hlt
    jmp .hang

; ============================================================================
; SECTION .bss - Data tidak terinisialisasi (stack kernel)
; ============================================================================
SECTION .bss

; Ekspor simbol stack agar bisa diakses oleh startup
GLOBAL _stack_top

ALIGN 16                       ; Stack harus 16-byte aligned untuk ABI
_stack_bottom:
    resb 16384                 ; 16 KB stack (cukup untuk early boot)
_stack_top:                    ; Top of stack (tumbuh ke bawah)

; ============================================================================
; END OF FILE
; ============================================================================
; Menandai stack sebagai non-executable (menghilangkan peringatan linker
; "missing .note.GNU-stack section implies executable stack").
section .note.GNU-stack noalloc noexec nowrite progbits
