/*
 * TRINITY-X KERNEL PROJECT
 * kernel/include/boot_params.h
 *
 * Struktur ini adalah KONTRAK BINER bersama antara bootloader UEFI
 * (boot/uefi/main.c) dan kernel (kernel/kernel_main.c). Bootloader menulis
 * struct ini di memori lalu memberikan pointernya ke kernel lewat RDI;
 * kernel membacanya langsung. Karena itu, tata letak (offset tiap anggota)
 * WAJIB identik persis di kedua sisi.
 *
 * SEBELUMNYA: struct ini hanya didefinisikan secara lokal di boot/uefi/main.c
 * dan sama sekali tidak ada di manapun untuk kernel, padahal kernel_main.c
 * memakainya. Akibatnya kernel tidak akan pernah bisa dikompilasi. File ini
 * memperbaikinya dengan menyediakan satu definisi tunggal yang dipakai
 * bersama oleh kedua sisi.
 *
 * Cara pakai:
 *  - Dari bootloader (yang sudah punya <efi.h>/<efilib.h> asli dari gnu-efi):
 *        #define TRINITYX_HAVE_EFI_TYPES
 *        #include "boot_params.h"
 *    Ini membuat header memakai tipe UEFI asli (EFI_MEMORY_DESCRIPTOR, dst.)
 *    alih-alih versi minimal di bawah, tanpa terjadi redefinisi ganda.
 *  - Dari kernel (freestanding, tanpa gnu-efi): cukup include langsung.
 */

#ifndef TRINITYX_BOOT_PARAMS_H
#define TRINITYX_BOOT_PARAMS_H

#include <stdint.h>

#ifndef TRINITYX_HAVE_EFI_TYPES
/* Versi minimal, hanya dipakai oleh kernel (tidak linked dengan gnu-efi). */

typedef uint64_t EFI_PHYSICAL_ADDRESS;

/* Subset EFI_MEMORY_TYPE (UEFI Spec) yang relevan bagi kernel. */
#define EFI_CONVENTIONAL_MEMORY 7

/*
 * PENTING: JANGAN beri __attribute__((packed)) di struct ini.
 * Firmware UEFI (lewat gnu-efi) menuliskan array EFI_MEMORY_DESCRIPTOR asli
 * yang punya 4 byte padding implisit setelah 'Type' akibat alignment alami
 * anggota UINT64 berikutnya (ukuran total 40 byte). Jika di-pack, offset
 * field akan salah dan kernel membaca sampah saat mem-parsing memory map.
 * Kernel juga TIDAK pernah memakai sizeof(EFI_MEMORY_DESCRIPTOR) untuk
 * melangkah di array; selalu memakai BootParams->MMapDescriptorSize yang
 * diberikan firmware — sesuai rekomendasi resmi UEFI spec.
 */
typedef struct {
    uint32_t              Type;
    EFI_PHYSICAL_ADDRESS  PhysicalStart;
    uint64_t              VirtualStart;
    uint64_t              NumberOfPages;
    uint64_t              Attribute;
} EFI_MEMORY_DESCRIPTOR;

#endif /* TRINITYX_HAVE_EFI_TYPES */

#ifndef PAGE_SIZE
#define PAGE_SIZE 4096
#endif

#define TRINITYX_SIGNATURE 0x58544E5249545955ULL /* "UNITYXT" */

typedef struct {
    uint64_t Signature;
    uint64_t KernelVirtualEntry;       /* entry point virtual (bukan fisik) */
    EFI_PHYSICAL_ADDRESS FrameBufferBase;
    uint64_t FrameBufferSize;
    uint32_t HorizontalResolution;
    uint32_t VerticalResolution;
    uint32_t PixelsPerScanLine;
    EFI_MEMORY_DESCRIPTOR *MMap;
    uint64_t MMapSize;
    uint64_t MMapDescriptorSize;
    uint32_t MMapDescriptorVersion;
    uint64_t AcpiRsdp; /* alamat RSDP dari UEFI ConfigurationTable, 0 kalo gak ketemu */
} TRINITYX_BOOT_PARAMETERS;

#endif /* TRINITYX_BOOT_PARAMS_H */
