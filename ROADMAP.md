# TRINITY-X ROADMAP

> **Audit Date**: 2026-08-26
> **Baseline**: TRINITYXG1 (post G.1 TSS.RSP0 fix)
> **Auditor**: TRINITY-X Kernel Engineer

---

## TRINITY-X CURRENT STATE

### P0 STATUS

| Blocker | Status | Description |
|---------|--------|-------------|
| G.1 TSS.RSP0 | **PASS** | `tss_set_rsp0()` called in `schedule()` before every `switch_context()`. Verified: uses `kernel_stack_base + KERNEL_STACK_SIZE` (stack TOP). |
| G.2 User Pointer Validation | **PASS** | Created `kernel/include/user_access.h` with `user_access_ok()`, `copy_from_user()`, `copy_to_user()`, `strncpy_from_user()`. All syscalls that accept user pointers (write, read, open, exec) now validate before dereferencing. |
| G.3 NX / W^X | **PASS** | Added `PAGE_NX_FLAG` (bit 63) to paging.h. ELF loader now uses `p_flags` (PF_R/PF_W/PF_X) to set page permissions. Code=R+X (no RW), Data=R+W+NX, Stack=R+W+NX. User demo updated. |
| G.4 Free User Physical Pages | **PASS** | `free_user_space_tables()` now walks all 4 levels and frees leaf physical pages (not just page table pages). Checks `PAGE_USER_FLAG` before freeing to avoid freeing kernel pages. |
| G.5 Init / Service Manager | **PASS** | Created `kernel/system/trinity_init.c` (PID 1). Production boot path: kernel -> scheduler_init_idle() -> create_trinity_init() -> service_manager_init() -> shell_init(). Shell is no longer de-facto init. |
| CPU Exception Handling | **PASS** | Expanded from 3 handlers to 16: #DE, #DB, #NMI, #BP, #UD, #NM, #DF, #TS, #NP, #SS, #GP, #PF, #MF, #AC, #MC, #XM, #CP. All produce diagnostic output (RIP, CS, RFLAGS, RSP, SS, error code). |
| IRQ-safe Locking | **PASS** | `g_pfa_lock` and `g_heap_lock` changed from plain `spin_lock()` to `spin_lock_irqsave()`/`spin_unlock_irqrestore()`. `g_process_lock` was already irqsave-based (mutex_t). |
| Syscall Foundation | **PARTIAL** | Implemented: exit, write, read, open, close, fork, exec, getpid, brk, wait. Missing: mmap, stat, lseek, mkdir, pipe with proper semantics. |

### COMPLETED

| Subsystem | Status | Notes |
|-----------|--------|-------|
| UEFI Bootloader | COMPLETE | Boots from a FAT32 EFI System Partition image, loads kernel ELF, passes boot parameters |
| Physical Memory (PMM) | COMPLETE | Bitmap-based, 4KB pages, contiguous multi-page alloc, irqsafe locking |
| Kernel Heap | COMPLETE | First-fit allocator with split/coalesce, irqsafe, self-tested |
| Virtual Memory (VMM) | COMPLETE | 4-level paging, per-process address space, W^X, NX, kernel/user isolation |
| GDT + TSS | COMPLETE | Kernel/user segments, TSS with per-process RSP0 |
| IDT + Exceptions | COMPLETE | 16 exception handlers + 16 IRQ gates, PIC remap |
| Process Management | COMPLETE | PCB, kernel+user processes, per-proc fd table, canary, PID tracking |
| Scheduler | COMPLETE | Priority-aware, preemptive (IRQ0), zombie reaping, idle task |
| Context Switch | COMPLETE | Assembly (context.asm), ring0/ring3 return paths, normalized IRQ frames, GPR save/restore |
| Syscall Interface | COMPLETE | int 0x80, DPL3 gate, dispatch table, user pointer validation |
| VFS | COMPLETE | Mount table, path resolution (./..), per-proc fd |
| RAMFS | COMPLETE | In-memory filesystem, self-tested |
| FAT32 | COMPLETE | Read-only FAT32 filesystem driver |
| ELF Loader | COMPLETE | Static ELF64, W^X permissions, segment-based loading |
| User Mode (Ring3) | COMPLETE | User code/data/stack, privilege transition, demo process |
| Shell | COMPLETE | Command parsing, ps/ls/cat/disk/run/pci/net |
| Service Framework | COMPLETE | Registry, lifecycle, dependency resolution, start/stop/update |
| Init System (PID 1) | COMPLETE | trinity-init, service manager integration, zombie reaping |
| IPC: Pipe | COMPLETE | Kernel pipe, self-tested |
| IPC: Shared Memory | COMPLETE | Cross-process shared pages, self-tested |
| IPC: Message Queue | COMPLETE | Async message passing, self-tested |
| IPC: Socket | COMPLETE | Basic socket abstraction, self-tested |
| Console + TTY | COMPLETE | Framebuffer console, keyboard input, line editing |
| Serial | COMPLETE | COM1 output, early boot diagnostics |
| Timer (PIT) | COMPLETE | 100Hz, IRQ0-driven preemption |
| PIC | COMPLETE | Remapped, EOI handling |
| Object Manager | COMPLETE | Reference counting, registry, self-tested |
| Power Management | COMPLETE | ACPI RSDP, shutdown/reboot/sleep/hibernate, battery status |
| PCI | COMPLETE | Device enumeration |
| ACPI | COMPLETE | RSDP parsing |
| Driver Manager | COMPLETE | Register/start drivers |
| ATA | COMPLETE | Basic ATA storage driver |
| Network Stack | PARTIAL | RTL8139 driver, ARP, ICMP ping (basic) |
| APIC/LAPIC/IOAPIC | PARTIAL | Initialized, not yet used for IRQ routing (PIC still primary) |

### IN PROGRESS

| Subsystem | Status | Notes |
|-----------|--------|-------|
| Syscall Completion | IN PROGRESS | mmap, stat, lseek, mkdir, pipe need full implementation |

### BLOCKED

| Subsystem | Blocked By | Notes |
|-----------|-----------|-------|
| Demand Paging | Kernel address space per-proc tracking | Needed for swap, COW, mmap |
| Copy-on-Write (Fork) | Demand paging | Current fork is full-copy |
| Signal Handling | Process model maturity | No sigaction/sigreturn yet |
| Advanced Scheduling | Wait queues | Blocking I/O, sleep/wakeup |

### DEFERRED

| Feature | Notes |
|---------|-------|
| TI / Trinity Intelligence | Requires stable process model, IPC, service system, userland, security model |
| GUI / Desktop | Requires userland ecosystem, windowing, input drivers |
| Audio | Requires driver framework, DMA |
| GPU | Requires complex driver, memory management |
| USB | Requires XHCI/EHCI driver stack |
| Mouse | Requires USB or PS/2 driver |
| Advanced Networking | TCP/IP stack, socket API completion |
| Linux/Windows/Android Compatibility | Not a design goal |
| Package Manager | Requires filesystem, process model maturity |
| Theme Engine | Requires GUI |

### KNOWN ISSUES

| Issue | Severity | Status | Notes |
|-------|----------|--------|-------|
| No wait() syscall | MEDIUM | FIXED | Parent can block for a specific/any child, receive exit status, and reap it |
| No demand paging | MEDIUM | DEFERRED | All user pages pre-allocated at load time |
| Fork is full-copy (no COW) | MEDIUM | DEFERRED | Expensive for large processes |
| No brk() implementation | LOW | FIXED | Per-process program break supports page-backed growth and shrinking |
| Socket 8KB leak | LOW | FIXED | Pair creation rolls back partial allocations; pipes live until both endpoints close |
| Lowercase framebuffer rendering | LOW | FIXED | Framebuffer font now contains distinct lowercase glyphs |
| APIC not primary IRQ | LOW | OPEN | PIC still routes IRQs; APIC initialized but unused |

---

## PHASE STRUCTURE (Revised)

### PHASE 0: Boot & Build Foundation — COMPLETE
- UEFI bootloader
- Unified Makefile
- QEMU UEFI boot verified

### PHASE 1: Bootloader / UEFI — COMPLETE
- FAT32 filesystem access from bootloader
- Kernel ELF loading
- Boot parameter passing
- Higher-half kernel (0xffffffff80000000)

### PHASE 2: Kernel Entry & Early Initialization — COMPLETE
- kernel_main() with proper initialization sequence
- Serial, console, memory bitmap setup
- Self-tests (memory, VFS, RAMFS, object, service, IPC, power)

### PHASE 3: Memory Management — COMPLETE
- Physical Memory Manager (bitmap, 4KB pages)
- Virtual Memory Manager (4-level paging, per-process PML4)
- Kernel Heap (first-fit, split/coalesce, irqsafe)
- Memory protection (CR0.WP, EFER.NXE, W^X)
- User physical page cleanup on exit

### PHASE 4: Interrupt & Exception System — COMPLETE
- GDT (kernel/user segments, TSS)
- IDT (16 exception handlers, 16 IRQ gates)
- PIC (remapped, EOI)
- PIT (100Hz timer, preemption)
- Page fault handler with diagnostics

### PHASE 5: Process / Thread / Scheduler — COMPLETE
- Process creation, termination, exit
- Thread creation (shared address space)
- Priority scheduler (4 levels, round-robin per level)
- Zombie reaping
- Idle task
- Context switch (ring0/ring3)
- Per-process file descriptor table
- Stack canary

### PHASE 6: Syscall & User/Kernel Boundary — COMPLETE (PARTIAL)
- int 0x80 syscall interface
- User pointer validation (access_ok, copy_from_user, copy_to_user)
- Syscalls: exit, write, read, open, close, fork, exec, getpid, brk, wait
- Missing: mmap, stat, lseek, mkdir, pipe (full)

### PHASE 7: Filesystem / VFS / ELF / Userland — COMPLETE
- VFS with mount table, path resolution
- RAMFS
- FAT32 (read-only)
- ELF64 static loader with W^X
- Ring3 user process support

### PHASE 8: Init / Service Manager / IPC — COMPLETE
- trinity-init (PID 1)
- Service framework (registry, lifecycle, dependencies)
- Pipe, shared memory, message queue, socket

### PHASE 9: Drivers & Hardware Abstraction — PARTIAL
- Serial, keyboard, console, TTY
- PCI enumeration
- ATA storage driver
- ACPI (power management)
- Network (RTL8139, ARP, ICMP)
- LAPIC/IOAPIC (initialized, not primary)
- Missing: USB, mouse, GPU, audio

### PHASE 10: Networking — PARTIAL
- RTL8139 driver
- ARP request/response
- ICMP ping
- Missing: TCP/IP, DHCP, DNS

### PHASE 11: Security Hardening — IN PROGRESS
- User pointer validation (DONE)
- W^X memory permissions (DONE)
- NX bit enforcement (DONE)
- Missing: ASLR, stack canary improvement, guard pages

### PHASE 12: Userland Ecosystem — STUB
- Basic shell
- No standard utilities, no libc

### PHASE 13: TRINITY Desktop / GUI — DEFERRED

### PHASE 14: TI / Trinity Intelligence — DEFERRED

### PHASE 15: Advanced TRINITY Ecosystem — DEFERRED

---

## NEXT PHASE

1. Complete remaining syscalls (mmap, stat, lseek, mkdir, pipe)
2. Implement basic demand paging
3. Switch from PIC to APIC for IRQ routing (SMP preparation)
4. Add ASLR for user process loading
5. Implement guard pages for kernel/user stacks
6. Build minimal userland utilities (ls, cat, echo as ELF binaries)
