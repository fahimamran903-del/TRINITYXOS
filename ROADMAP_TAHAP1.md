# TRINITY-X — Tahap 1 Selesai (verified boot, bukan cuma compile)

## Status
- Memory Manager: PMM+VMM+kmalloc/kfree (sudah ada) + Page Fault handler (baru) + Memory Protection CR0.WP/EFER.NXE (baru) + mmu_map_page() user-space (baru, sebelumnya TIDAK ADA cara memetakan apapun ke user address space).
- Scheduler: Priority (4 level) + Round Robin per level + Idle Task + Timer IRQ (sudah ada, sekarang priority-aware + reap zombie).
- Process: PCB/PID/create/exit (baru) + Thread (baru, berbagi CR3 owner).
- Syscall: tabel (SYS_EXIT, SYS_WRITE) + dispatcher int 0x80 + GDT/TSS Ring3/Ring0 (semua baru).

## Bug kritis yang ditemukan & diperbaiki (lewat debugging nyata di QEMU)
1. `mmu_create_address_space()` tidak menyalin identity-map (PML4[0]) → proses manapun langsung crash begitu CR3 diganti (stack/heap kernel tak lagi terpetakan).
2. `iretq` di `switch_context` hanya pop RSP/SS kalau privilege BERUBAH relatif CPL saat itu (selalu ring0) → switch ke proses kernel-mode (idle) korup total pada resume kedua. Diperbaiki dengan jalur return manual utk target ring0.
3. `irq_stubs.asm` menyisipkan 1 word (nomor IRQ) di antara GPR dan frame hardware → menggeser semua offset `process_stack_frame_t` yang disimpan scheduler. Dipindah ke variabel global.
4. `kernel_main()` sendiri bukan proses yang dilacak scheduler → begitu scheduling pertama terjadi, loop reap/tty/heartbeat miliknya hilang selamanya. Dipindah ke `idle_task_entry()`.
5. Tabrakan nama file `user_demo.c`/`user_demo.asm` → objek saling menimpa di Makefile.
6. `thread_create()`/`process_terminate()` awalnya bisa menghancurkan address space milik proses OWNER saat sebuah thread exit.

## Bukti nyata (boot log QEMU)
```
[user] proses Ring3 demo siap, PID=2
Hello from Ring3!
[syscall] SYS_EXIT code=0
[scheduler] reaped PID=2
[heartbeat] tick=500
[heartbeat] tick=1000
```

## Belum ada / catatan jujur
- TSS.RSP0 baru untuk SATU proses ring3 demo; multi-proses ring3 nyata butuh update RSP0 tiap context switch.
- User pages saat ini RW tanpa NX (belum W^X user-space).
- Belum ada fork/exec/wait/signal, belum ada ELF user loader (proses ring3 demo pakai machine-code blob tertanam, bukan file ELF).

## Tambahan: PCI, ATA, FAT32, ELF Loader, Shell (semua teruji nyata)

- PCI: scan bus/slot/func lewat config space 0xCF8/0xCFC. Ketemu 6 device di QEMU (host bridge, ISA, IDE, VGA, NIC).
- ATA PIO: baca/tulis sektor drive primary master, polling (bukan DMA/AHCI).
- FAT32: baca boot sector, BPB, cluster chain lewat FAT table, baca file & direktori. Read-only. 8.3 name saja, tanpa LFN.
- ELF64 loader: parse header + program header, load PT_LOAD ke address space proses baru, siap dijalankan scheduler.
- Shell: help, ls, cat, ps, pci, disk, run <path>, clear. Jalan di idle task, baca dari TTY.

Dites lewat QEMU dengan disk FAT32 asli isi ELF binary nyata:
```
disk               -> [ata] drive terdeteksi ... [fat32] mount ok
ls /disk           -> BIN/  README.TXT
cat /disk/readme.txt -> isi test file readme
run /disk/bin/hello.elf -> [elf] load ok ... Hello from ELF user program! ... SYS_EXIT ... reaped
```

Bug yang ditemukan & dibenerin: vfs_mount() ke path selain "/" sebelumnya cuma dicatat di tabel mount tapi tidak pernah dipakai path resolver (jadi /disk/... selalu ENOENT walau sudah di-mount) — resolve_path sekarang cek prefix mount table. Nama file FAT 8.3 disimpan uppercase, matching awalnya case-sensitive (cat gagal buka file yang ditulis lowercase) — diperbaiki jadi case-insensitive.

Belum sempurna (jujur): FAT32 tetap read-only, AHCI belum ada (baru ATA PIO), dan belum ada write ke FAT32. Entry direktori invalid/reserved sekarang difilter dan node transient hasil `ls` dibebaskan setelah dipakai.
