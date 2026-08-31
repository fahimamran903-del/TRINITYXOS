# TRINITY-X ROADMAP

> Current focus: kernel core, SMP, memory management, hardware abstraction, and user/kernel boundary.
> Desktop/GUI code is intentionally excluded from the kernel tree for now.

## Current baseline

- UEFI x86_64 boot path
- Physical memory bitmap allocator and kernel heap
- 4-level paging, user/kernel separation, NX/W^X
- GDT/TSS and exception/IRQ infrastructure
- Process/thread model and preemptive scheduler foundation
- `int 0x80` syscall foundation with user-pointer validation
- VFS, RAMFS, FAT32 support
- IPC: pipe, shared memory, message queue, socket
- ACPI, PCI, ATA, RTL8139, PIC/PIT
- LAPIC/IOAPIC discovery and SMP/AP startup foundation
- CPU feature/topology discovery
- Buddy allocator and capability-security primitives
- Linux/POSIX/Win32/Android/Darwin compatibility *boundaries* (not full runtimes)

## Priority work

### P0 — SMP

1. Per-CPU state and GS-based CPU-local storage
2. Per-CPU GDT/TSS/IDT
3. LAPIC timer on every online CPU
4. Per-CPU scheduler runqueues
5. Scheduler IPI and cross-CPU wakeups
6. Load balancing
7. TLB shootdown
8. Safe AP shutdown/hotplug groundwork
9. x2APIC support where appropriate

### P0 — Memory

1. Make buddy allocator the physical-page backend
2. Slab/SLUB-style kernel object allocation
3. Demand paging
4. Page-fault-driven allocation
5. Reference-counted physical pages
6. Copy-on-write `fork()`
7. `mmap()` and memory-mapped files
8. Guard pages

### P1 — Kernel interfaces

1. Complete syscall ABI: `mmap`, `stat`, `lseek`, `mkdir`, proper `pipe`
2. devfs
3. procfs
4. signal model
5. blocking wait queues
6. robust sleep/wakeup primitives
7. dynamic ELF loading and user-space ABI support

### P1 — Hardware

1. Make IOAPIC/LAPIC the normal interrupt path
2. VirtIO block/net
3. NVMe
4. xHCI/USB
5. Intel/Realtek modern NICs
6. DMA/IOMMU framework
7. GPU/audio later

### P1 — Networking

1. UDP
2. TCP
3. DHCP
4. DNS
5. socket API completion
6. network buffer/queue management

### P1 — Security

1. ASLR
2. stronger stack guards
3. guard pages
4. capability enforcement across syscalls
5. DMA isolation/IOMMU
6. Secure Boot/signature chain

### P2 — Userland

1. Minimal TRINITY libc
2. Dynamic linker
3. ELF utilities
4. `init`/service ecosystem cleanup
5. Standard utilities
6. Native package/runtime model

## Compatibility strategy

Compatibility belongs above the kernel syscall ABI:

```text
Native TRINITY applications
        |
POSIX / Linux / Win32 / Android runtime layers
        |
TRINITY syscall ABI
        |
TRINITY kernel
        |
Hardware
```

The project must not claim Linux, Windows, macOS, or Android application compatibility until an actual loader/runtime/API implementation and regression tests exist.

## Desktop

Desktop/GUI implementation is intentionally removed from the kernel build at this stage. It can return later as a user-space graphics stack after the kernel, driver model, IPC, and userland foundations are stable.

## Build

`build/` is generated output and is intentionally not shipped in source archives. Run:

```sh
make clean
make
make run
```

For source-only validation:

```sh
make source-check
```

## Audit status — 2026-08-31

Verified/fixed in the current source pass:

- Correct x86-64 TSS IST1..IST5 indexing (C array index is IST number minus one).
- GDT/TSS is initialized before loading the IDT gates that depend on IST.
- CPU feature discovery runs before enabling EFER.NXE; boot fails closed if NX is unavailable.
- UEFI kernel image/segment allocations are constrained below 4 GiB because the handoff page tables identity-map only 0..4 GiB.
- User pointer validation now checks the current process page tables and write permission instead of relying only on numeric address ranges.
- `exit()` and blocking `wait()` no longer attempt a ring-3 software `int 0x20` against a DPL0 IRQ gate; they schedule directly from the saved syscall frame.
- IPv4/ICMP checksum handling and basic IPv4 header/destination validation were tightened.
- Desktop/GUI source is intentionally absent; `build/` remains generated output and is not shipped.

Validation performed on this source tree:

- `make source-check` passes with `-Wall -Wextra -Werror -fsyntax-only` for all C sources.
- `make -n all` expands successfully through the complete UEFI/kernel/ISO build graph.
- Full NASM/UEFI/ISO/QEMU runtime execution is environment-dependent; the current audit environment does not provide those binaries, so runtime boot success is not claimed without a real toolchain/QEMU run.
