#include <stdint.h>
#include <stddef.h>
#include "include/boot_params.h"
#include "include/memory.h"
#include "include/serial.h"
#include "include/idt.h"
#include "include/timer.h"
#include "include/kprint.h"
#include "include/panic.h"
#include "process/process.h"
#include "filesystem/vfs/vfs.h"
#include "filesystem/ramfs/ramfs.h"
#include "console/console.h"
#include "tty/tty.h"
#include "object/object.h"
#include "system/services/service_framework_test.h"
#include "ipc/pipe.h"
#include "ipc/shared_memory.h"
#include "ipc/message_queue.h"
#include "ipc/socket.h"
#include "include/gdt.h"
#include "include/cpu.h"
#include "include/smp.h"
#include "include/capability.h"
#include "memory/buddy.h"
#include "syscall/syscall.h"
#include "user/user_demo.h"
#include "shell/shell.h"
#include "drivers/pci/pci.h"
#include "acpi/acpi.h"
#include "power/power.h"
#include "drivers/driver_manager.h"
#include "drivers/storage/ata.h"
#include "interrupt/lapic.h"
#include "interrupt/ioapic.h"
#include "network/net/net.h"
#include "system/trinity_init.h"

/*
 * PERBAIKAN: sebelumnya file ini TIDAK meng-include header apapun selain
 * <stdint.h>/<stddef.h>, padahal memakai TRINITYX_BOOT_PARAMETERS,
 * EFI_MEMORY_DESCRIPTOR, EFI_CONVENTIONAL_MEMORY, PAGE_SIZE,
 * TRINITYX_SIGNATURE, g_kernel_pml4_physical, g_total_pages,
 * g_memory_bitmap, g_free_pages, dan get_cr3() tanpa satupun di antaranya
 * dideklarasikan di file ini atau header manapun yang ada saat itu —
 * kernel ini tidak akan pernah bisa dikompilasi. Header-header di atas
 * (beberapa baru dibuat: boot_params.h, memory.h, serial.h, idt.h)
 * menyediakan semua deklarasi yang dibutuhkan.
 */

static int drv_ata_start(void) { return ata_init() ? 0 : -1; }

void __attribute__((sysv_abi)) kernel_main(TRINITYX_BOOT_PARAMETERS *BootParams) {
    if (BootParams->Signature != TRINITYX_SIGNATURE) {
        __asm__ __volatile__("cli; hlt");
    }

    /*
     * TAMBAHAN (Minggu 1, Hari 1): ini adalah baris pertama yang pernah
     * dicetak oleh kernel, sebelum subsistem apapun (memori, IDT, proses)
     * diinisialisasi. Tujuannya murni sebagai bukti empiris paling awal
     * bahwa bootloader benar-benar berhasil melompat ke kernel_main() —
     * target dari Hari 1: "TRINITYX Kernel Started". serial_init() belum
     * dipanggil di titik ini, jadi dipanggil dulu khusus untuk baris ini;
     * inisialisasi lengkap serial (dengan pesan berikutnya) tetap terjadi
     * di urutan normal di bawah.
     */
    serial_init();
    serial_puts("TRINITYX Kernel Started\n");

    g_kernel_pml4_physical = get_cr3();

    console_init(BootParams);
    console_setcolor(0x00FF00, 0x000000);
    console_write("TRINITYX Kernel Started\n");

    /* 1. Kalkulasi Bitmap dengan Page Alignment yang aman */
    uint64_t mmap_entries = BootParams->MMapSize / BootParams->MMapDescriptorSize;
    uint8_t* mmap_ptr = (uint8_t*)BootParams->MMap;
    
    // Hitung total pages terlebih dahulu
    //
    // PERBAIKAN: memakai semua tipe deskriptor tanpa kecuali membuat
    // max_addr ikut mencakup region EfiReservedMemoryType(0) yang dipakai
    // QEMU/OVMF untuk aperture MMIO PCI 64-bit di alamat ~1TB, walau RAM
    // asli VM cuma ratusan MB (terverifikasi: total_pages salah total jadi
    // 268435456 = 1TB tanpa perbaikan ini). Sekarang pakai ALLOWLIST tipe
    // yang benar-benar bagian dari RAM terpasang.
    uint64_t max_addr = 0;
    for (uint64_t i = 0; i < mmap_entries; i++) {
        EFI_MEMORY_DESCRIPTOR* desc = (EFI_MEMORY_DESCRIPTOR*)(mmap_ptr + (i * BootParams->MMapDescriptorSize));
        int is_ram_backed;
        switch (desc->Type) {
            case 1: case 2: case 3: case 4: case 5: case 6:
            case EFI_CONVENTIONAL_MEMORY: /* 7 */
            case 9: case 10:
                is_ram_backed = 1;
                break;
            default:
                is_ram_backed = 0; /* 0=Reserved(MMIO!), 8,11,12,13,dst */
                break;
        }
        if (!is_ram_backed) continue;

        uint64_t end = desc->PhysicalStart + (desc->NumberOfPages * PAGE_SIZE);
        if (end > max_addr) max_addr = end;
    }

    g_total_pages = max_addr / PAGE_SIZE;
    uint64_t bitmap_size = (g_total_pages + 7) / 8; // Bit per page

    /* 2. Cari Memory Descriptor dengan alignment yang ketat */
    for (uint64_t i = 0; i < mmap_entries; i++) {
        EFI_MEMORY_DESCRIPTOR* desc = (EFI_MEMORY_DESCRIPTOR*)(mmap_ptr + (i * BootParams->MMapDescriptorSize));
        
        if (desc->Type == EFI_CONVENTIONAL_MEMORY && (desc->NumberOfPages * PAGE_SIZE) >= (bitmap_size + PAGE_SIZE)) {
            // Pastikan alamat fisik bitmap adalah page-aligned
            uint64_t aligned_start = (desc->PhysicalStart + (PAGE_SIZE - 1)) & ~(PAGE_SIZE - 1);
            g_memory_bitmap = (uint8_t*)aligned_start;
            break;
        }
    }

    if (!g_memory_bitmap) __asm__ __volatile__("cli; hlt");

    // Inisialisasi Bitmap (Set semua 1 = Occupied)
    for (uint64_t i = 0; i < bitmap_size; i++) g_memory_bitmap[i] = 0xFF;
    g_free_pages = 0;

    /* 3. Sinkronisasi & Pemanfaatan Memory Barrier */
    for (uint64_t i = 0; i < mmap_entries; i++) {
        EFI_MEMORY_DESCRIPTOR* desc = (EFI_MEMORY_DESCRIPTOR*)(mmap_ptr + (i * BootParams->MMapDescriptorSize));
        if (desc->Type == EFI_CONVENTIONAL_MEMORY) {
            uint64_t start_p = desc->PhysicalStart / PAGE_SIZE;
            uint64_t bitmap_start_p = (uint64_t)g_memory_bitmap / PAGE_SIZE;
            uint64_t bitmap_pages = (bitmap_size + PAGE_SIZE - 1) / PAGE_SIZE;

            for (uint64_t j = 0; j < desc->NumberOfPages; j++) {
                uint64_t p = start_p + j;
                // Barrier: Mencegah instruksi tulis bitmap keluar dari urutan yang benar
                __sync_synchronize(); 
                if (!(p >= bitmap_start_p && p < (bitmap_start_p + bitmap_pages))) {
                    g_memory_bitmap[p / 8] &= ~(1 << (p % 8));
                    g_free_pages++;
                }
            }
        }
    }

    /*
     * PERBAIKAN / TAMBAHAN: sebelumnya kernel langsung halt di sini tanpa
     * pernah menginisialisasi driver serial, IDT, maupun subsistem proses —
     * padahal ketiganya sudah diimplementasikan di kernel/drivers/serial.c,
     * kernel/arch/idt.c, dan kernel/process/process.c, hanya tidak pernah
     * dipanggil dari manapun. Kernel akan boot lalu langsung diam selamanya
     * tanpa output apapun. Sekarang subsistem-subsistem itu diaktifkan
     * secara berurutan sebelum masuk ke idle loop.
     */
    serial_puts("TrinityX kernel: memori fisik (PFA) siap. Menjalankan self-test Memory Manager...\n");

    /*
     * TAMBAHAN (Minggu 1, Hari 2): sebelum melangkah ke subsistem lain,
     * verifikasi heap allocator (kmalloc/kfree) benar-benar berfungsi
     * dengan cara mengujinya secara aktif (bukan cuma "sudah dipasang").
     * Jika self-test gagal, itu artinya ada bug fatal di heap allocator
     * (overlap, leak, atau proteksi double-free rusak) — kernel di-panic
     * di sini alih-alih melanjutkan boot dengan heap yang tidak bisa
     * dipercaya, karena semua subsistem berikutnya (proses, scheduler)
     * bergantung penuh pada kmalloc()/kfree().
     */
    if (!memory_manager_self_test()) {
        panic("Memory Manager self-test GAGAL — heap allocator tidak stabil.");
    }

    serial_puts("TrinityX kernel: Memory Manager siap, menginisialisasi CPU/GDT/IDT...\n");

    /* Discover CPU capabilities before touching EFER.NXE.  This also gives
     * the SMP layer the BSP APIC ID before any secondary CPU is started. */
    cpu_init();
    cpu_print_features();

    /* GDT/TSS must be loaded BEFORE the IDT gates that use IST.  Otherwise a
     * fault in this small early window could select an uninitialized TSS. */
    gdt_init();
    if (!mmu_enable_protection()) {
        panic("CPU tidak mendukung NX; W^X wajib untuk kernel ini.");
    }
    idt_init();

    if (!buddy_self_test()) panic("Buddy allocator self-test GAGAL.");
    serial_puts("Buddy Allocator Stable\n");

    if (!cap_self_test()) panic("Capability self-test GAGAL.");
    serial_puts("Capability Security Stable\n");

    syscall_init();

    process_init();
    serial_puts("TrinityX kernel: subsistem proses siap, menginisialisasi VFS + RAMFS...\n");

    /*
     * TAMBAHAN (Hari 3): sama seperti memory_manager_self_test() di atas,
     * VFS dan RAMFS diverifikasi secara aktif saat boot (mount, mkdir,
     * touch, tulis, baca ulang lewat path, ls, cat) alih-alih hanya
     * "terpasang". Kegagalan di sini berarti ada bug fatal di lapisan
     * filesystem sebelum subsistem apapun sempat bergantung padanya.
     */
    if (!vfs_self_test()) {
        panic("VFS self-test GAGAL — mount/open/read/write tidak berfungsi end-to-end.");
    }
    if (!ramfs_self_test()) {
        panic("RAMFS self-test GAGAL — mkdir/touch/ls/cat tidak berfungsi.");
    }

    if (!object_self_test()) {
        panic("Object Manager self-test GAGAL — refcount/destroy/registry tidak berfungsi dengan benar.");
    }

    if (!service_framework_self_test()) {
        panic("Service Framework self-test GAGAL.");
    }

    if (!pipe_self_test())          panic("Pipe self-test GAGAL.");
    if (!shared_memory_self_test()) panic("Shared Memory self-test GAGAL.");
    if (!message_queue_self_test()) panic("Message Queue self-test GAGAL.");
    if (!socket_self_test())        panic("Socket self-test GAGAL.");
    serial_puts("IPC Stable\n");

    if (!power_self_test()) panic("Power Management self-test GAGAL.");
    serial_puts("Power Management Stable\n");

    serial_puts("TrinityX kernel: inisialisasi selesai. Mengaktifkan timer...\n");

    /*
     * TAMBAHAN: PIT dikonfigurasi 100Hz dan interrupt CPU diaktifkan (sti)
     * di sini, sebagai langkah TERAKHIR — setelah IDT, PIC/IRQ, dan
     * subsistem proses semuanya siap menerima interrupt. Sebelum perbaikan
     * ini, tidak ada satupun timer yang aktif, sehingga schedule() di
     * kernel/scheduler/scheduler.c tidak akan pernah terpanggil secara
     * otomatis (preemptive multitasking mustahil terjadi).
     */
    pit_init(100); // 100 tick per detik
    tty_init(); // aktifkan IRQ1 (keyboard) — TTY: Keyboard -> TTY -> Console

    /* TAMBAHAN (Tahap 1): idle task (prioritas terendah, selalu ada supaya
     * scheduler tak pernah "kosong") + satu proses demo Ring3 nyata yang
     * memanggil syscall SYS_WRITE lalu SYS_EXIT lewat int 0x80. */
    pci_scan();
    power_init(BootParams->AcpiRsdp);
    lapic_init();
    ioapic_init();

    /* SMP bring-up: ACPI MADT supplies the authoritative APIC topology.
     * APs are started only after permanent GDT/IDT, paging and LAPIC are
     * ready. Each AP currently enters a safe interrupt-disabled idle loop;
     * scheduler migration/TLB shootdown is a separate phase. */
    smp_init(BootParams);
    smp_print_info();
    if (smp_info()->multiprocessor_capable) {
        (void)smp_boot_aps();
        smp_print_info();
    }

    driver_ops_t ata_ops = {0};
    ata_ops.start = drv_ata_start;
    driver_register("ata0", ata_ops);
    driver_manager_start_all();
    net_init();

    scheduler_init_idle();

    /* Reset penomoran PID ke 1 di sini: idle (di atas) sudah dapat PID-nya
     * sendiri (boleh berapapun), tapi self-test IPC sebelumnya (shm_test_a/b
     * di shared_memory_self_test()) sempat memakai lalu melepas PID 2 & 3
     * -- tanpa reset ini, trinity-init akan jadi PID 4, bukan PID 1 secara
     * harfiah seperti yang disyaratkan roadmap. Lihat komentar lengkap di
     * process_reserve_pid1_for_init() (kernel/process/process.c). */
    process_reserve_pid1_for_init();

    /* G.5: PID 1 (trinity-init) menggantikan shell sebagai init.
     * trinity-init akan menjalankan service_manager_init(), shell_init(),
     * dan main loop (zombie reap, service update, tty, net polling).
     * Shell bukan lagi de-facto init — shell berjalan DI BAWAH PID 1. */
    create_trinity_init();

    /* Ring3 demo: tetap dibuat sebagai proses terpisah.
     * Nanti bisa dimuat dari filesystem melalui shell command 'run'. */
    create_ring3_demo();

    __asm__ __volatile__("sti");
    serial_puts("TrinityX kernel: init system aktif. Scheduler mengambil alih.\n");

    /*
     * PERBAIKAN (Tahap 1): konteks kernel_main() ini SENDIRI bukan pcb_t
     * yang dilacak scheduler. Begitu IRQ0 pertama kali menembak schedule()
     * (di titik manapun setelah sti di atas), eksekusi akan LOMPAT ke
     * proses lain (ring3 demo lalu idle task) dan TIDAK PERNAH kembali ke
     * loop di bawah ini — dikonfirmasi lewat debugging nyata: tanpa
     * memindahkan reap/tty/heartbeat ke idle_task_entry() (scheduler.c),
     * semua itu berhenti total begitu scheduling pertama terjadi. Loop di
     * bawah ini dipertahankan HANYA sebagai fallback kalau karena suatu
     * sebab tidak ada proses (termasuk idle) yang pernah dibuat.
     */
    while (1) { __asm__ __volatile__ ("hlt"); }
}
