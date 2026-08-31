/* ============================================================================
   TRINITY-X KERNEL LINKER SCRIPT
   ============================================================================
   Target: x86_64-elf, UEFI boot, higher-half kernel (0xffffffff80000000)
   Digunakan dengan: ld -T linker.ld -nostdlib -static ...
   ============================================================================ */

OUTPUT_FORMAT(elf64-x86-64)
OUTPUT_ARCH(i386:x86-64)

/* Entry point symbol (harus didefinisikan di assembly atau C startup) */
ENTRY(_start)

/*
 * Base virtual address kernel (higher-half, 2 MB aligned)
 * Kernel dipetakan ke area 0xffffffff80000000 - 0xffffffffa0000000 (512 MB)
 */
KERNEL_VMA = 0xffffffff80000000;

/*
 * CATATAN: nilai AT(...) 0x100000 di bawah ini HANYA menentukan p_paddr di
 * ELF program header dan TIDAK dipakai oleh bootloader UEFI kita
 * (boot/uefi/main.c meng-alokasikan halaman fisik secara dinamis lewat
 * AllocateAnyPages dan memetakan p_vaddr ke alamat fisik hasil alokasi itu,
 * bukan ke p_paddr). Nilai ini murni informatif/kompatibilitas dengan tool
 * ELF lain dan aman diabaikan oleh loader kita.
 */

PHDRS
{
    text   PT_LOAD FLAGS(5);  /* R+X */
    rodata PT_LOAD FLAGS(4);  /* R   */
    data   PT_LOAD FLAGS(6);  /* R+W */
    bss    PT_LOAD FLAGS(6);  /* R+W */
}

SECTIONS
{
    /* ================================================================
       Letakkan kernel di VMA = 0xffffffff80000000
       Physical load address = 0x100000 (1 MB) — bisa diatur dengan AT
       ================================================================ */
    . = KERNEL_VMA;

    /* Batas awal kernel (digunakan bootloader untuk loading) */
    _kernel_start = .;

    /*
     * SECTION .text : kode eksekusi
     * AT(ADDR(.text) - KERNEL_VMA + 0x100000) agar diletakkan secara fisik
     * di alamat 0x100000 (1 MB)
     */
    .text : AT(ADDR(.text) - KERNEL_VMA + 0x100000)
    {
        /* Tempatkan kode entry point paling awal */
        KEEP(*(.text.boot))
        *(.text .text.*)
    } :text
    _text_end = .;

    /*
     * SECTION .rodata : konstanta dan data baca-saja
     */
    . = ALIGN(0x200000);
    .rodata : AT(ADDR(.rodata) - KERNEL_VMA + 0x100000)
    {
        *(.rodata .rodata.*)
    } :rodata
    _rodata_end = .;

    /*
     * SECTION .data : data terinisialisasi
     */
    . = ALIGN(0x200000);
    .data : AT(ADDR(.data) - KERNEL_VMA + 0x100000)
    {
        *(.data .data.*)
        *(.sdata .sdata.*)
    } :data
    _data_end = .;

    /*
     * SECTION .bss : data tak terinisialisasi (nol)
     * Perhatikan bahwa BSS tidak dimuat dari file, jadi tidak perlu AT.
     * Tapi kita tetap berikan alamat fisik agar bootloader tahu.
     */
    . = ALIGN(0x200000);
    .bss (NOLOAD) : AT(ADDR(.bss) - KERNEL_VMA + 0x100000)
    {
        *(COMMON)
        *(.bss .bss.*)
        *(.sbss .sbss.*)
    } :bss
    _bss_end = .;

    /* Batas akhir kernel (digunakan bootloader) */
    _kernel_end = .;

    /*
     * SECTION /DISCARD/ : bagian yang tidak perlu (untuk mengurangi ukuran)
     */
    /DISCARD/ :
    {
        *(.comment)
        *(.eh_frame)
        *(.eh_frame_hdr)
        *(.note.gnu.build-id)
        *(.note.*)
    }
}

/* Simbol-simbol tambahan yang berguna untuk kernel runtime */
_kernel_size = _kernel_end - _kernel_start;
_bss_start = ADDR(.bss);
_bss_end = ADDR(.bss) + SIZEOF(.bss);
_bss_size = SIZEOF(.bss);
