#include <efi.h>
#include <efilib.h>
#include <stdint.h>
#include <stdbool.h>

/*
 * PERBAIKAN: struct parameter boot sekarang diambil dari header bersama
 * kernel/include/boot_params.h, bukan didefinisikan ulang secara lokal.
 * Sebelumnya kernel_main.c memakai TRINITYX_BOOT_PARAMETERS tanpa definisi
 * apapun (tidak pernah bisa dikompilasi) karena struct ini hanya ada di sini.
 * TRINITYX_HAVE_EFI_TYPES memberitahu header agar memakai tipe UEFI asli
 * (EFI_MEMORY_DESCRIPTOR dari efi.h) alih-alih versi minimal untuk kernel.
 */
#define TRINITYX_HAVE_EFI_TYPES
#include "../../kernel/include/boot_params.h"

#define KERNEL_STACK_SIZE  0x400000            // 4MB Kernel Stack
#define IDENTITY_MAP_LIMIT 0x100000000ULL      // 4GB — batas atas area identity-mapped

// PT_LOAD dari ELF
#define PT_LOAD 1

/* Struktur deskriptor GDT x86_64 Ring 0 */
typedef struct {
    UINT16 Limit;
    UINT64 Base;
} __attribute__((packed)) TRINITYX_GDTR;

static EFI_GUID G_EfiLoadedImageProtocolGuid = EFI_LOADED_IMAGE_PROTOCOL_GUID;
static EFI_GUID G_EfiSimpleFileSystemProtocolGuid = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
static EFI_GUID G_EfiGraphicsOutputProtocolGuid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;

static void MemCpy(void *Dest, const void *Src, UINTN Size) {
    UINT8 *d = (UINT8 *)Dest;
    const UINT8 *s = (const UINT8 *)Src;
    for (UINTN i = 0; i < Size; i++) d[i] = s[i];
}

static void MemSet(void *Dest, UINT8 Val, UINTN Size) {
    UINT8 *d = (UINT8 *)Dest;
    for (UINTN i = 0; i < Size; i++) d[i] = Val;
}

/* UEFI-visible fatal diagnostic.  This is used only before ExitBootServices
 * so that a bad boot image never fails silently back to the firmware menu. */
static EFI_STATUS BootFail(EFI_SYSTEM_TABLE *SystemTable, EFI_STATUS Status, const CHAR16 *Where) {
    if (SystemTable && SystemTable->ConOut) {
        uefi_call_wrapper(SystemTable->ConOut->OutputString, 2,
                          SystemTable->ConOut, L"\r\n[TRINITY-X BOOT ERROR] ");
        uefi_call_wrapper(SystemTable->ConOut->OutputString, 2,
                          SystemTable->ConOut, (CHAR16 *)Where);
        uefi_call_wrapper(SystemTable->ConOut->OutputString, 2,
                          SystemTable->ConOut, L"\r\nEFI_STATUS=0x");
        Print(L"%lx\r\n", (UINT64)Status);
        uefi_call_wrapper(SystemTable->ConOut->OutputString, 2,
                          SystemTable->ConOut, L"Press any key to halt...\r\n");
        if (SystemTable->ConIn) {
            EFI_INPUT_KEY Key;
            UINTN Index;
            uefi_call_wrapper(SystemTable->BootServices->WaitForEvent, 3,
                              1, &SystemTable->ConIn->WaitForKey, &Index);
            uefi_call_wrapper(SystemTable->ConIn->ReadKeyStroke, 2,
                              SystemTable->ConIn, &Key);
        }
    }
    return Status;
}

/* ========================================================================
   Fungsi untuk memetakan satu halaman 2MB (huge page) ke PML4
   ======================================================================== */
static EFI_STATUS MapPage(EFI_SYSTEM_TABLE *SystemTable, UINT64 *PML4,
                          UINT64 VirtualAddr, UINT64 PhysicalAddr) {
    // VirtualAddr dan PhysicalAddr harus 2MB-aligned
    UINT64 pml4_index = (VirtualAddr >> 39) & 0x1FF;
    UINT64 pdp_index  = (VirtualAddr >> 30) & 0x1FF;
    UINT64 pd_index   = (VirtualAddr >> 21) & 0x1FF;

    EFI_STATUS Status;

    // Dapatkan atau alokasi PDPT
    UINT64 *PDPT;
    if (!(PML4[pml4_index] & 1)) {
        Status = uefi_call_wrapper(SystemTable->BootServices->AllocatePages,
                                   4, AllocateAnyPages, EfiRuntimeServicesData,
                                   1, (EFI_PHYSICAL_ADDRESS *)&PDPT);
        if (EFI_ERROR(Status)) return Status;
        MemSet(PDPT, 0, PAGE_SIZE);
        PML4[pml4_index] = (UINT64)PDPT | 0x3; // present + rw
    } else {
        PDPT = (UINT64 *)(PML4[pml4_index] & ~0xFFF);
    }

    // Dapatkan atau alokasi PD
    UINT64 *PD;
    if (!(PDPT[pdp_index] & 1)) {
        Status = uefi_call_wrapper(SystemTable->BootServices->AllocatePages,
                                   4, AllocateAnyPages, EfiRuntimeServicesData,
                                   1, (EFI_PHYSICAL_ADDRESS *)&PD);
        if (EFI_ERROR(Status)) return Status;
        MemSet(PD, 0, PAGE_SIZE);
        PDPT[pdp_index] = (UINT64)PD | 0x3;
    } else {
        PD = (UINT64 *)(PDPT[pdp_index] & ~0xFFF);
    }

    // Set entry PD (huge page, 2MB)
    PD[pd_index] = PhysicalAddr | 0x83; // present, rw, huge
    return EFI_SUCCESS;
}

/* ========================================================================
   Inisialisasi Grafis (GOP)
   ======================================================================== */
EFI_STATUS InitializeGraphics(EFI_HANDLE ImageHandle __attribute__((unused)), EFI_SYSTEM_TABLE *SystemTable,
                              TRINITYX_BOOT_PARAMETERS *BootParams) {
    EFI_STATUS Status;
    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop;

    Status = uefi_call_wrapper(SystemTable->BootServices->LocateProtocol, 3,
                               &G_EfiGraphicsOutputProtocolGuid, NULL, (void **)&Gop);
    if (EFI_ERROR(Status)) return Status;
    if (!Gop || !Gop->Mode || !Gop->Mode->Info) return EFI_NOT_FOUND;

    /*
     * BOOT RELIABILITY RULE:
     * Do NOT call GOP->SetMode when the current firmware mode is already a
     * 32-bit RGB/BGR framebuffer.  OVMF and several real firmwares clear or
     * reinitialize the console when SetMode is called.  The old boot path did
     * that immediately after printing diagnostics, which made a later EFI
     * failure look exactly like "DVD -> boot menu again".
     *
     * We therefore keep the firmware's current mode whenever it is usable and
     * only switch modes as a fallback.
     */
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Current = Gop->Mode->Info;
    bool current_supported =
        (Current->PixelFormat == PixelBlueGreenRedReserved8BitPerColor) ||
        (Current->PixelFormat == PixelRedGreenBlueReserved8BitPerColor);

    UINT32 SelectedMode = Gop->Mode->Mode;

    if (!current_supported) {
        UINTN ModeSize = 0;
        EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info = NULL;
        UINT32 BestMode = 0;
        UINT32 MaxResolution = 0;

        for (UINT32 i = 0; i < Gop->Mode->MaxMode; i++) {
            Status = uefi_call_wrapper(Gop->QueryMode, 4, Gop, i, &ModeSize, &Info);
            if (EFI_ERROR(Status)) continue;

            if (Info->PixelFormat == PixelBlueGreenRedReserved8BitPerColor ||
                Info->PixelFormat == PixelRedGreenBlueReserved8BitPerColor) {
                UINT32 resolution = Info->HorizontalResolution * Info->VerticalResolution;
                if (resolution > MaxResolution) {
                    MaxResolution = resolution;
                    BestMode = i;
                }
            }

            if (Info) {
                uefi_call_wrapper(SystemTable->BootServices->FreePool, 1, Info);
                Info = NULL;
            }
        }

        if (MaxResolution == 0) return EFI_UNSUPPORTED;
        SelectedMode = BestMode;

        Status = uefi_call_wrapper(Gop->SetMode, 2, Gop, SelectedMode);
        if (EFI_ERROR(Status)) return Status;
    }

    Current = Gop->Mode->Info;
    if (!Current) return EFI_DEVICE_ERROR;
    if (Current->PixelFormat != PixelBlueGreenRedReserved8BitPerColor &&
        Current->PixelFormat != PixelRedGreenBlueReserved8BitPerColor) {
        return EFI_UNSUPPORTED;
    }

    BootParams->FrameBufferBase       = Gop->Mode->FrameBufferBase;
    BootParams->FrameBufferSize      = Gop->Mode->FrameBufferSize;
    BootParams->HorizontalResolution  = Current->HorizontalResolution;
    BootParams->VerticalResolution    = Current->VerticalResolution;
    BootParams->PixelsPerScanLine     = Current->PixelsPerScanLine;

    Print(L"GOP: %ux%u pitch=%u FB=0x%lx\r\n",
          Current->HorizontalResolution, Current->VerticalResolution,
          Current->PixelsPerScanLine, (UINT64)Gop->Mode->FrameBufferBase);

    return EFI_SUCCESS;
}

/* ========================================================================
   Setup Identity Map (0-4GB) dan higher-half PML4 entry (kosong)
   ======================================================================== */
static UINT64* SetupIdentityAndHigherHalfPaging(EFI_SYSTEM_TABLE *SystemTable) {
    EFI_STATUS Status;
    UINT64 *PML4, *PDPT0;

    // Alokasi PML4
    Status = uefi_call_wrapper(SystemTable->BootServices->AllocatePages,
                               4, AllocateAnyPages, EfiRuntimeServicesData,
                               1, (EFI_PHYSICAL_ADDRESS *)&PML4);
    if (EFI_ERROR(Status)) return NULL;
    MemSet(PML4, 0, PAGE_SIZE);

    // Alokasi PDPT untuk identity (indeks 0)
    Status = uefi_call_wrapper(SystemTable->BootServices->AllocatePages,
                               4, AllocateAnyPages, EfiRuntimeServicesData,
                               1, (EFI_PHYSICAL_ADDRESS *)&PDPT0);
    if (EFI_ERROR(Status)) return NULL;
    MemSet(PDPT0, 0, PAGE_SIZE);
    PML4[0] = (UINT64)PDPT0 | 0x3;

    /*
     * PERBAIKAN KRITIS (ditemukan lewat pengujian nyata di QEMU — kernel
     * mengalami TRIPLE FAULT tepat setelah handoff bootloader):
     *
     * Satu Page Directory (PD) berukuran 4KB HANYA menampung 512 entri
     * (512 * 8 byte = 4096 byte). Dengan huge page 2MB per entri, satu PD
     * hanya bisa memetakan 512 * 2MB = 1GB. Kode sebelumnya mengalokasikan
     * SATU halaman PD (PD0) lalu menulis 2048 ENTRI ke dalamnya
     * ("for (i = 0; i < 2048; i++) PD0[i] = ...") — padahal PD0 cuma cukup
     * untuk 512 entri. Ini adalah BUFFER OVERFLOW 4x lipat: 2048 * 8 byte
     * = 16384 byte ditulis ke buffer yang hanya dialokasikan 4096 byte,
     * menimpa ~12KB memori firmware UEFI/DXE yang kebetulan bersebelahan
     * secara fisik dengan PD0 — persis pola korupsi yang menyebabkan
     * triple fault yang teramati.
     *
     * Untuk meng-identity-map 0-4GB dengan huge page 2MB, dibutuhkan 4
     * buah PD (masing-masing 1GB), dirujuk oleh 4 entri PDPT (indeks 0-3),
     * masing-masing PD diisi penuh 512 entri.
     */
    #define IDENTITY_MAP_GIB 4
    for (UINT64 g = 0; g < IDENTITY_MAP_GIB; g++) {
        UINT64 *PD;
        Status = uefi_call_wrapper(SystemTable->BootServices->AllocatePages,
                                   4, AllocateAnyPages, EfiRuntimeServicesData,
                                   1, (EFI_PHYSICAL_ADDRESS *)&PD);
        if (EFI_ERROR(Status)) return NULL;
        MemSet(PD, 0, PAGE_SIZE);
        PDPT0[g] = (UINT64)PD | 0x3; // present + rw

        for (UINT64 i = 0; i < 512; i++) { // 512 * 2MB = 1GB per PD
            UINT64 phys = (g * 0x40000000ULL) + (i * 0x200000ULL);
            PD[i] = phys | 0x83; // present, rw, huge
        }
    }
    #undef IDENTITY_MAP_GIB

    // Higher-half PML4 entries (indeks 256-511) dibiarkan kosong,
    // nanti diisi oleh LoadKernelFile saat memetakan segmen.

    return PML4;
}

/* ========================================================================
   Memuat kernel ELF, memetakan setiap segmen PT_LOAD ke virtual address
   ======================================================================== */
static EFI_STATUS LoadKernelFile(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable,
                                 UINT64 *PML4,
                                 UINT64 *KernelVirtualEntry,
                                 UINT64 *KernelLowestVAddr,
                                 UINT64 *KernelSizeOut) {
    EFI_STATUS Status;
    EFI_LOADED_IMAGE_PROTOCOL *LoadedImage;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *FileSystem;
    EFI_FILE_HANDLE RootDir, KernelFile;

    // Dapatkan LoadedImage
    Status = uefi_call_wrapper(SystemTable->BootServices->HandleProtocol, 3,
                               ImageHandle, &G_EfiLoadedImageProtocolGuid, (void **)&LoadedImage);
    if (EFI_ERROR(Status)) return Status;

    // Dapatkan SimpleFileSystem
    Status = uefi_call_wrapper(SystemTable->BootServices->HandleProtocol, 3,
                               LoadedImage->DeviceHandle, &G_EfiSimpleFileSystemProtocolGuid,
                               (void **)&FileSystem);
    if (EFI_ERROR(Status)) return Status;

    // Buka volume root
    Status = uefi_call_wrapper(FileSystem->OpenVolume, 2, FileSystem, &RootDir);
    if (EFI_ERROR(Status)) return Status;

    // Buka file kernel
    // PERBAIKAN: path sebelumnya ("\kernel\trinityx.elf") tidak pernah cocok
    // dengan struktur ISO yang sebenarnya dibuat oleh boot/Makefile, yang
    // menyalin kernel.elf ke $(ISO_DIR)/boot/kernel.elf (yaitu "\boot\kernel.elf"
    // di root ISO). Akibatnya bootloader akan selalu gagal EFI_NOT_FOUND
    // saat mencoba memuat kernel. Path di bawah ini disamakan dengan Makefile.
    Status = uefi_call_wrapper(RootDir->Open, 5, RootDir, &KernelFile,
                               L"\\boot\\kernel.elf", EFI_FILE_MODE_READ, 0);
    if (EFI_ERROR(Status)) return Status;

    // Dapatkan ukuran file
    UINTN InfoSize = sizeof(EFI_FILE_INFO) + 1024;
    UINT8 FileInfoBuffer[sizeof(EFI_FILE_INFO) + 1024];
    EFI_FILE_INFO *FileInfo = (EFI_FILE_INFO *)FileInfoBuffer;
    Status = uefi_call_wrapper(KernelFile->GetInfo, 4, KernelFile,
                               &gEfiFileInfoGuid, &InfoSize, FileInfo);
    if (EFI_ERROR(Status)) return Status;
    UINTN KernelFileSize = FileInfo->FileSize;

    // Alokasi buffer untuk membaca seluruh ELF
    EFI_PHYSICAL_ADDRESS KernelBuffer;
    UINTN TotalPages = (KernelFileSize + PAGE_SIZE - 1) / PAGE_SIZE;
    Status = uefi_call_wrapper(SystemTable->BootServices->AllocatePages,
                               4, AllocateAnyPages, EfiLoaderCode,
                               TotalPages, &KernelBuffer);
    if (EFI_ERROR(Status)) return Status;

    // Baca file ke buffer
    Status = uefi_call_wrapper(KernelFile->Read, 3, KernelFile, &KernelFileSize,
                               (void *)KernelBuffer);
    if (EFI_ERROR(Status)) {
        uefi_call_wrapper(SystemTable->BootServices->FreePages, 2, KernelBuffer, TotalPages);
        return Status;
    }
    uefi_call_wrapper(KernelFile->Close, 1, KernelFile);
    uefi_call_wrapper(RootDir->Close, 1, RootDir);

    // Validasi ELF header
    UINT8 *ElfHeader = (UINT8 *)KernelBuffer;
    if (ElfHeader[0] != 0x7F || ElfHeader[1] != 'E' || ElfHeader[2] != 'L' || ElfHeader[3] != 'F') {
        uefi_call_wrapper(SystemTable->BootServices->FreePages, 2, KernelBuffer, TotalPages);
        return EFI_LOAD_ERROR;
    }

    // Ambil entry point (virtual address)
    UINT64 EntryPoint = *(UINT64 *)(ElfHeader + 24); // e_entry

    // Ambil program header offset dan jumlah
    UINT64 PhOff = *(UINT64 *)(ElfHeader + 32);
    UINT16 PhNum = *(UINT16 *)(ElfHeader + 56);
    UINT16 PhSize = *(UINT16 *)(ElfHeader + 54);

    UINT64 LowestVAddr = ~0ULL;
    UINT64 HighestEnd = 0;

    // Iterasi program headers
    for (UINT16 i = 0; i < PhNum; i++) {
        UINT8 *Phdr = ElfHeader + PhOff + (i * PhSize);
        UINT32 Type = *(UINT32 *)Phdr;
        if (Type != PT_LOAD) continue;

        UINT64 Offset   = *(UINT64 *)(Phdr + 8);
        UINT64 VAddr    = *(UINT64 *)(Phdr + 16);
        UINT64 FileSize = *(UINT64 *)(Phdr + 32);
        UINT64 MemSize  = *(UINT64 *)(Phdr + 40);

        /*
         * PERBAIKAN KRITIS: AllocatePages/AllocateAnyPages HANYA menjamin
         * alignment 4KB (satu halaman), TIDAK menjamin 2MB. Kode sebelumnya
         * meng-copy data kernel ke SegmentPhysical (alamat 4KB-aligned apa
         * adanya dari firmware), lalu memetakan huge page 2MB dengan alamat
         * fisik yang DIBULATKAN KE BAWAH ke batas 2MB terdekat
         * ("SegmentPhysical & ~0x1FFFFF") — bukan ke SegmentPhysical itu
         * sendiri. Karena offset pembulatan itu HAMPIR PASTI tidak sama
         * dengan offset VAddr terhadap batas 2MB-nya (VAddr kebetulan sudah
         * 2MB-aligned dari linker.ld, offsetnya 0), huge page yang dipetakan
         * ke alamat virtual kernel akan menunjuk ke wilayah fisik yang SALAH
         * — bukan tempat data kernel benar-benar disalin. Kernel yang
         * "berjalan" sebenarnya menjalankan byte acak di memori, bukan kode
         * kernel kita — konsisten dengan gejala yang diamati di QEMU: tidak
         * ada triple fault, tidak ada output serial, sistem hanya diam.
         *
         * Perbaikan: alokasikan ekstra hingga ~2MB slack, lalu bulatkan
         * alamat fisik ke ATAS ke batas 2MB (dijamin masih di dalam area
         * yang dialokasikan berkat slack tsb), salin & petakan dari alamat
         * yang SUDAH benar-benar 2MB-aligned itu.
         */
        UINTN SegmentPages = ((MemSize + PAGE_SIZE - 1) / PAGE_SIZE) + 1024; // +1024*4KB = 4MB slack (rounding + VAddr offset)
        EFI_PHYSICAL_ADDRESS SegmentPhysical;
        EFI_PHYSICAL_ADDRESS SegmentMax = IDENTITY_MAP_LIMIT - 1;
        Status = uefi_call_wrapper(SystemTable->BootServices->AllocatePages,
                                   4, AllocateMaxAddress, EfiLoaderData,
                                   SegmentPages, &SegmentMax);
        SegmentPhysical = SegmentMax;
        if (EFI_ERROR(Status)) {
            uefi_call_wrapper(SystemTable->BootServices->FreePages, 2, KernelBuffer, TotalPages);
            return Status;
        }

        // Bulatkan KE ATAS ke batas 2MB — dijamin masih berada di dalam
        // alokasi berkat slack 2MB di atas.
        EFI_PHYSICAL_ADDRESS SegmentPhysicalAligned =
            (SegmentPhysical + 0x1FFFFF) & ~0x1FFFFFULL;

        // VAddr dari linker.ld kita saat ini selalu 2MB-aligned (offset 0),
        // tapi dihitung secara umum di sini (VOffset) supaya tetap benar
        // walau linker script berubah di masa depan dan segmen tidak lagi
        // persis 2MB-aligned.
        UINT64 VirtualAligned = VAddr & ~0x1FFFFFULL;
        UINT64 VOffset = VAddr - VirtualAligned;
        EFI_PHYSICAL_ADDRESS DataTarget = SegmentPhysicalAligned + VOffset;

        // Copy data dari ELF ke alamat yang SUDAH 2MB-aligned (+ offset VAddr)
        MemCpy((void *)DataTarget, (void *)(KernelBuffer + Offset), FileSize);
        if (MemSize > FileSize) {
            MemSet((void *)(DataTarget + FileSize), 0, MemSize - FileSize);
        }

        // Petakan segmen ke virtual address (menggunakan huge page 2MB)
        // VAddr dari linker.ld sudah 2MB-aligned (KERNEL_VMA = 0xffffffff80000000),
        // dan sekarang PhysicalAligned juga BENAR-BENAR 2MB-aligned, sehingga
        // keduanya merujuk byte yang sama.
        UINT64 PhysicalAligned = SegmentPhysicalAligned;
        UINT64 Pages = ((MemSize + VOffset) + 0x1FFFFF) >> 21; // jumlah huge page

        for (UINT64 j = 0; j < Pages; j++) {
            Status = MapPage(SystemTable, PML4,
                             VirtualAligned + j * 0x200000,
                             PhysicalAligned + j * 0x200000);
            if (EFI_ERROR(Status)) {
                uefi_call_wrapper(SystemTable->BootServices->FreePages, 2, KernelBuffer, TotalPages);
                return Status;
            }
        }

        // Update range kernel
        if (VAddr < LowestVAddr) LowestVAddr = VAddr;
        UINT64 End = VAddr + MemSize;
        if (End > HighestEnd) HighestEnd = End;
    }

    // Bebaskan buffer ELF
    uefi_call_wrapper(SystemTable->BootServices->FreePages, 2, KernelBuffer, TotalPages);

    *KernelVirtualEntry = EntryPoint;
    *KernelLowestVAddr = LowestVAddr;
    *KernelSizeOut = HighestEnd - LowestVAddr;

    return EFI_SUCCESS;
}

/* ========================================================================
   efi_main - Entry point bootloader UEFI
   ======================================================================== */
EFI_STATUS EFIAPI efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
    EFI_STATUS Status;
    /* First observable marker: proves CRT0 successfully reached efi_main. */
    uefi_call_wrapper(SystemTable->ConOut->OutputString, 2,
                      SystemTable->ConOut, L"TRINITY-X UEFI loader entered.\r\n");
    InitializeLib(ImageHandle, SystemTable);
    Print(L"TRINITY-X UEFI bootloader starting...\r\n");
    Print(L"EFI CRT0: OK  |  locating GOP...\r\n");

    /*
     * Alokasi BootParams di memori runtime (tahan setelah ExitBootServices).
     *
     * PERBAIKAN PENTING: sebelumnya dialokasikan lewat AllocatePool, yang
     * TIDAK memberi kontrol atas alamat fisiknya. Setelah kernel melompat,
     * CR3 diganti ke PML4 kita sendiri yang HANYA meng-identity-map fisik
     * 0-4GB (lihat SetupIdentityAndHigherHalfPaging). Jika firmware
     * kebetulan menaruh alokasi ini di atas 4GB, kernel akan langsung
     * page-fault begitu mem-dereference BootParams. Maka di sini kita pakai
     * AllocatePages dengan AllocateMaxAddress agar dijamin berada di bawah
     * batas 4GB yang sama dengan identity map.
     */
    TRINITYX_BOOT_PARAMETERS *BootParams;
    EFI_PHYSICAL_ADDRESS BootParamsAddr = IDENTITY_MAP_LIMIT - 1;
    UINTN BootParamsPages = (sizeof(TRINITYX_BOOT_PARAMETERS) + PAGE_SIZE - 1) / PAGE_SIZE;
    Status = uefi_call_wrapper(SystemTable->BootServices->AllocatePages,
                               4, AllocateMaxAddress, EfiRuntimeServicesData,
                               BootParamsPages, &BootParamsAddr);
    if (EFI_ERROR(Status)) return BootFail(SystemTable, Status, L"boot parameter allocation");
    BootParams = (TRINITYX_BOOT_PARAMETERS *)(UINTN)BootParamsAddr;
    BootParams->Signature = TRINITYX_SIGNATURE;

    // Cari RSDP (ACPI) di ConfigurationTable, prioritas ACPI 2.0
    {
        EFI_GUID Acpi2Guid = ACPI_20_TABLE_GUID;
        EFI_GUID Acpi1Guid = ACPI_TABLE_GUID;
        BootParams->AcpiRsdp = 0;
        for (UINTN i = 0; i < SystemTable->NumberOfTableEntries; i++) {
            EFI_CONFIGURATION_TABLE *entry = &SystemTable->ConfigurationTable[i];
            if (CompareGuid(&entry->VendorGuid, &Acpi2Guid) == 0) {
                BootParams->AcpiRsdp = (UINT64)(UINTN)entry->VendorTable;
                break;
            }
            if (CompareGuid(&entry->VendorGuid, &Acpi1Guid) == 0) {
                BootParams->AcpiRsdp = (UINT64)(UINTN)entry->VendorTable;
            }
        }
    }

    // Inisialisasi grafis
    Status = InitializeGraphics(ImageHandle, SystemTable, BootParams);
    if (EFI_ERROR(Status)) return BootFail(SystemTable, Status, L"GOP initialization");

    // Setup paging awal (identity + higher-half kosong)
    UINT64 *PML4 = SetupIdentityAndHigherHalfPaging(SystemTable);
    if (!PML4) return BootFail(SystemTable, EFI_OUT_OF_RESOURCES, L"page-table allocation");

    Print(L"Paging prepared. Loading kernel...\r\n");

    // Muat kernel dan petakan segmennya
    UINT64 KernelVirtualEntry = 0;
    UINT64 KernelLowestVAddr = 0;
    UINT64 KernelSize = 0;
    Status = LoadKernelFile(ImageHandle, SystemTable, PML4,
                            &KernelVirtualEntry, &KernelLowestVAddr, &KernelSize);
    if (EFI_ERROR(Status)) return BootFail(SystemTable, Status, L"kernel ELF load");

    Print(L"Kernel ELF loaded. Preparing handoff...\r\n");

    // Alokasi stack kernel (di memori runtime)
    // PERBAIKAN: sama seperti BootParams, harus dijamin < 4GB (AllocateMaxAddress)
    // supaya tetap terpetakan setelah CR3 diganti; AllocateAnyPages sebelumnya
    // bisa menaruh stack di atas 4GB dan menyebabkan crash begitu RSP dipakai.
    EFI_PHYSICAL_ADDRESS KernelStack = IDENTITY_MAP_LIMIT - 1;
    UINTN StackPages = (KERNEL_STACK_SIZE + PAGE_SIZE - 1) / PAGE_SIZE;
    Status = uefi_call_wrapper(SystemTable->BootServices->AllocatePages,
                               4, AllocateMaxAddress, EfiRuntimeServicesData,
                               StackPages, &KernelStack);
    if (EFI_ERROR(Status)) return BootFail(SystemTable, Status, L"kernel stack allocation");
    UINT64 KernelStackTop = (UINT64)KernelStack + KERNEL_STACK_SIZE;

    // Dapatkan memory map
    UINTN MMapSize = 0;
    EFI_MEMORY_DESCRIPTOR *MMap = NULL;
    UINTN MapKey, DescriptorSize;
    UINT32 DescriptorVersion;

    // Loop tangguh untuk ExitBootServices
    while (1) {
        MMapSize = 0;
        Status = uefi_call_wrapper(SystemTable->BootServices->GetMemoryMap,
                                   5, &MMapSize, NULL, &MapKey,
                                   &DescriptorSize, &DescriptorVersion);
        if (Status == EFI_BUFFER_TOO_SMALL) {
            MMapSize += 4 * DescriptorSize;

            // PERBAIKAN: AllocatePool diganti AllocatePages + AllocateMaxAddress
            // agar buffer memory map juga dijamin < 4GB (lihat catatan di atas
            // untuk BootParams/KernelStack — alasannya identik: kernel membaca
            // BootParams->MMap setelah CR3 diganti ke PML4 identity-map kita).
            EFI_PHYSICAL_ADDRESS MMapAddr = IDENTITY_MAP_LIMIT - 1;
            UINTN MMapPages = (MMapSize + PAGE_SIZE - 1) / PAGE_SIZE;
            Status = uefi_call_wrapper(SystemTable->BootServices->AllocatePages,
                                       4, AllocateMaxAddress, EfiRuntimeServicesData,
                                       MMapPages, &MMapAddr);
            if (EFI_ERROR(Status)) return BootFail(SystemTable, Status, L"memory-map allocation");
            MMap = (EFI_MEMORY_DESCRIPTOR *)(UINTN)MMapAddr;

            Status = uefi_call_wrapper(SystemTable->BootServices->GetMemoryMap,
                                       5, &MMapSize, MMap, &MapKey,
                                       &DescriptorSize, &DescriptorVersion);
            if (EFI_ERROR(Status)) {
                uefi_call_wrapper(SystemTable->BootServices->FreePages, 2,
                                   MMapAddr, MMapPages);
                continue;
            }
        }

        Status = uefi_call_wrapper(SystemTable->BootServices->ExitBootServices,
                                   2, ImageHandle, MapKey);
        if (!EFI_ERROR(Status)) break;

        // ExitBootServices bisa gagal jika memory map berubah di antara
        // GetMemoryMap dan pemanggilan ini; buang buffer lama dan coba lagi
        // dari awal loop (MMap dialokasikan lewat AllocatePages, bukan Pool).
        uefi_call_wrapper(SystemTable->BootServices->FreePages, 2,
                          (EFI_PHYSICAL_ADDRESS)(UINTN)MMap,
                          (MMapSize + PAGE_SIZE - 1) / PAGE_SIZE);
    }

    // Isi BootParams
    BootParams->KernelVirtualEntry = KernelVirtualEntry; // perbaikan nama
    BootParams->MMap = MMap;
    BootParams->MMapSize = MMapSize;
    BootParams->MMapDescriptorSize = DescriptorSize;
    BootParams->MMapDescriptorVersion = DescriptorVersion;

    // Siapkan GDT baru (Ring 0)
    static UINT64 StandaloneGDT[3] = {
        0x0000000000000000,          // Null
        0x00AF9A000000FFFF,          // Code 64-bit
        0x00CF92000000FFFF           // Data 64-bit
    };
    TRINITYX_GDTR GDTR;
    GDTR.Limit = sizeof(StandaloneGDT) - 1;
    GDTR.Base = (UINT64)StandaloneGDT;

    // Tentukan entry point
    void (*KernelEntry)(TRINITYX_BOOT_PARAMETERS *) =
        (void (*)(TRINITYX_BOOT_PARAMETERS *))KernelVirtualEntry;

    // Loncatan ke kernel dengan assembly
    __asm__ __volatile__ (
        "cli\n\t"
        "lgdt %0\n\t"
        "mov %1, %%cr3\n\t"
        "mov %2, %%rsp\n\t"
        "mov $0x10, %%ax\n\t"
        "mov %%ax, %%ds\n\t"
        "mov %%ax, %%es\n\t"
        "mov %%ax, %%ss\n\t"
        "mov %%ax, %%fs\n\t"
        "mov %%ax, %%gs\n\t"
        "mov %3, %%rdi\n\t"
        "xor %%rbp, %%rbp\n\t"
        "pushq $0x08\n\t"
        "pushq %4\n\t"
        "lretq"
        :
        : "m"(GDTR), "r"(PML4), "r"(KernelStackTop),
          "r"(BootParams), "r"(KernelEntry)
        : "memory", "rax"
    );

    /* Defensive: kernel handoff must never return to UEFI. */
    for (;;) { __asm__ __volatile__("cli; hlt"); }
}