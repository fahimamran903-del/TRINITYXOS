# TRINITY-X Bug Fixes Changelog

**Versi Fixed**: Build 1 — supersedes original upload.

Dokumen ini merangkum SEMUA perbaikan bug yang diterapkan ke basis kode
TRINITY-X. Setiap entri menyertakan: ID bug, lokasi file:baris, ringkasan
gejala, dan ringkasan perbaikan. Komentar inline di kode juga menandai
setiap perbaikan dengan tag `B<n> FIX` agar mudah dicari lewat `grep`.

## Ringkasan Statistik

| Bug | Severity | File Utama | Status |
|-----|----------|------------|--------|
| B1  | P0 Critical | kernel/syscall/syscall.c:174 | FIXED |
| B2  | P0 Critical | kernel/include/user_access.h:40 | FIXED |
| B3  | P0 Critical | kernel/include/user_access.h:59-79 | FIXED |
| B4  | P1 High     | kernel/ipc/socket.c:30-44,56-59 | FIXED |
| B5  | P0 Critical | kernel/syscall/syscall.c:161-170 | FIXED |
| B6  | P2 Medium   | kernel/process/process.c:57-60,107 | FIXED |
| B7  | P1 High     | kernel/arch/idt.c:174-197 | FIXED |
| B8  | P2 Medium   | kernel/user/user_demo.c:25-31 | FIXED |
| B9  | P1 High     | kernel/network/rtl8139/rtl8139.c:79-81,113,129 | FIXED |
| B11 | P2 Medium   | kernel/interrupt/irq_stubs.asm:18,27,70 | FIXED |
| B12 | P2 Medium   | kernel/filesystem/fat32/fat32.c:69-84 | FIXED |
| Makefile | P0 Build | boot/Makefile | FIXED (-Werror added) |

---

## Detail Perbaikan

### B1 — `mmu_map_page` menerima `pcb_t*` bukan `uint64_t pml4_phys`

**Lokasi**: `kernel/syscall/syscall.c:174` (sebelum fix)

**Gejala**:
Pada `sys_exec()`, pemanggilan:
```c
mmu_map_page(proc, user_stack_vaddr, (uint64_t)stack_phys, stack_flags);
```
mengirimkan `proc` (pointer ke `pcb_t`) sebagai argumen pertama, padahal
signature fungsi adalah:
```c
int mmu_map_page(uint64_t pml4_phys, uint64_t vaddr, uint64_t paddr, uint64_t flags);
```

GCC hanya mengeluarkan warning (implicit pointer-to-int conversion) tanpa
`-Werror`, sehingga bug lolos ke build. Saat runtime, alamat PCB
diinterpretasikan sebagai alamat fisik PML4 — `paging_map()` menulis ke
lokasi RAM sembarangan setiap kali `sys_exec` dipanggil. Korupsi memori
diam-diam yang sulit ditelusuri.

**Fix**:
```c
mmu_map_page(proc->page_table_physical, user_stack_vaddr,
             (uint64_t)stack_phys, stack_flags);
```

**Pencegahan**: tambah `-Werror` di `CFLAGS_KERNEL` (lihat entri Makefile).

---

### B2 — `USER_ADDR_MAX` terlalu besar (~2^51, harusnya ~2^47)

**Lokasi**: `kernel/include/user_access.h:40`

**Gejala**:
```c
#define USER_ADDR_MAX  0x7FFFFFFFFFFF000ULL
```
Nilai ini sekitar 2^51, jauh di atas batas canonical user space x86_64
yang seharusnya 2^47 - 1 = `0x00007FFFFFFFFFFF`. Pointer non-canonical
seperti `0x8000000000000000` lolos validasi `user_access_ok()`, lalu saat
diakses → #GP di kernel mode (atau behavior undefined).

**Fix**:
```c
#define USER_ADDR_MAX  0x00007FFFFFFFFFFFULL  /* 2^47 - 1, batas canonical user */
```

Ditambahkan juga cek defense-in-depth untuk alamat canonical:
```c
if (addr & 0xFFFF800000000000ULL) return false;
```

---

### B3 — `USER_ADDR_MIN` didefinisikan tapi tidak pernah dipakai

**Lokasi**: `kernel/include/user_access.h:41, 59-79`

**Gejala**:
`USER_ADDR_MIN = 0x8000000000ULL` didefinisikan, tapi `user_access_ok()`
tidak pernah mengecek apakah pointer user berada di atas batas ini.
Akibatnya, pointer ke alamat rendah (NULL page, identity-map bootloader
0-4GB yang berisi struktur kernel seperti kernel stack/heap/allocator)
lolos validasi. Ring3 bisa membaca/menulis memori kernel.

**Fix**:
```c
if (addr < USER_ADDR_MIN) return false;
```
ditambahkan ke `user_access_ok()` sebelum cek upper bound.

---

### B4 — `socket_close()` tidak memanggil `pipe_destroy()`

**Lokasi**: `kernel/ipc/socket.c:56-59`

**Gejala**:
`socket_close()` hanya mengeset `in_use = false` tanpa membebaskan pipe
yang dipakai pasangan socket. Setiap `pipe_create()` meng-allokasi
`PIPE_BUFFER_SIZE` (4KB) di kernel heap — jadi setiap
`socket_pair_create()` + `socket_close()` bocor 8KB. Dalam loop
server yang sering buka/tutup socket, kebocoran ini akan menguras
heap dalam hitungan menit.

**Fix**:
```c
void socket_close(socket_id_t id) {
    if (id < 0 || id >= SOCKET_MAX_COUNT || !g_sockets[id].in_use) return;
    pipe_id_t recv = g_sockets[id].recv_pipe;
    pipe_id_t send = g_sockets[id].send_pipe;
    g_sockets[id].in_use = false;
    g_sockets[id].recv_pipe = PIPE_ID_INVALID;
    g_sockets[id].send_pipe = PIPE_ID_INVALID;
    if (recv != PIPE_ID_INVALID) pipe_destroy(recv);
    if (send != PIPE_ID_INVALID) pipe_destroy(send);
}
```

`pipe_destroy()` aman dipanggil berulang karena mengecek `in_use` di
internal.

---

### B5 — `sys_exec` failure path setelah `mmu_clear_user_space()`

**Lokasi**: `kernel/syscall/syscall.c:161-170`

**Gejala**:
Pada `sys_exec()`, `mmu_clear_user_space()` dipanggil SEBELUM `elf_load()`.
Jika `elf_load()` gagal setelahnya (file ELF korup, OOM, dst), seluruh
address space user sudah kosong (page table user dibebaskan) tapi syscall
balik `-1` ke userland. Begitu `iretq`, prosesor lompat ke program LAMA
yang RIP-nya sekarang menunjuk ke halaman yang TIDAK lagi di-map → instant
page fault → crash atau korupsi jika halaman kebetulan sudah dipakai ulang.

**Fix**:
1. Tambah `elf_validate()` di `kernel/loader/elf.c` — validasi ELF header
   (magic, ELFCLASS64, ET_EXEC, EM_X86_64, ukuran buffer) tanpa memuat
   segmen. Dipanggil SEBELUM `mmu_clear_user_space()`.
2. Jika `elf_load()` atau `pfa_alloc_page()` gagal SETELAH clear, panggil
   `process_exit()` (bukan `return -1`) karena address space sudah
   kosong dan tidak aman untuk balik ke userland.

```c
if (!elf_validate(elf_buf, (uint64_t)total)) {
    return -1;  /* address space lama masih utuh, aman balik */
}
mmu_clear_user_space(proc->page_table_physical);
if (!elf_load(proc, elf_buf, (uint64_t)total, &entry)) {
    process_exit(0xDEAD);  /* JANGAN balik ke userland */
    __builtin_unreachable();
}
```

---

### B6 — `stack_ok()` didefinisikan tapi tidak pernah dipanggil

**Lokasi**: `kernel/process/process.c:57-60, 107`

**Gejala**:
`stack_ok()` dan canary `0xDEADBEEFCAFEBABE` diimplementasikan:
```c
bool stack_ok(pcb_t* p) {
    if (!p || !p->kernel_stack_base) return false;
    return *((uint64_t*)p->kernel_stack_base) == STACK_CANARY;
}
```
Tapi tidak pernah dipanggil manapun. Stack overflow kernel perlahan-lahan
menimpa canary tanpa dideteksi sampai korupsi data memori terjadi dan
sistem crash dengan gejala yang membingungkan.

**Fix**:
Tambah panggilan `stack_ok()` di awal `schedule()` (saat preempt):
```c
if (g_current_running_process) {
    if (!stack_ok(g_current_running_process)) {
        serial_puts("[PANIC] kernel stack overflow di PID=...");
        mutex_unlock(&g_process_lock);
        panic("kernel stack overflow (canary corrupted)");
    }
    ...
}
```

---

### B7 — Semua IDT gate memakai `ist = 0` termasuk #DF/#MC/#SS

**Lokasi**: `kernel/arch/idt.c:174-197`

**Gejala**:
Saat exception fatal seperti #DF (Double Fault) terjadi akibat korupsi
kernel stack, CPU otomatis push frame ke RSP saat ini — yaitu RSP yang
SUDAH RUSAK — menyebabkan exception kedua → triple fault → CPU reset.
Tanpa IST, tidak ada recovery / diagnostic dump yang mungkin.

**Fix**:
1. Tambah `idt_set_gate_ist(vector, handler, type_attr, ist)` di `idt.c`
   yang menerima parameter IST slot.
2. Alokasi 5 IST stack (16KB masing-masing, aligned 16-byte) di
   `kernel/arch/gdt.c`:
   - `g_ist_stack_df` → IST1 → #DF
   - `g_ist_stack_nmi` → IST2 → NMI
   - `g_ist_stack_mc` → IST3 → #MC
   - `g_ist_stack_ss` → IST4 → #SS
   - `g_ist_stack_np` → IST5 → #NP
3. Pasang `g_tss.ist[0..4]` ke top masing-masing stack.
4. Pasang gate dengan IST slot:
   - Vector 2 (NMI) → IST2
   - Vector 8 (#DF) → IST1
   - Vector 11 (#NP) → IST5
   - Vector 12 (#SS) → IST4
   - Vector 18 (#MC) → IST3

---

### B8 — `user_demo.c` kebocoran `code_phys` + `data_phys` saat alokasi gagal

**Lokasi**: `kernel/user/user_demo.c:25-31`

**Gejala**:
```c
void *code_phys = pfa_alloc_page();
void *data_phys = pfa_alloc_page();
void *stack_phys = pfa_alloc_page();
if (!code_phys || !data_phys || !stack_phys) {
    serial_puts("...");
    return;  /* BUG: code_phys/data_phys mungkin sudah dialokasi */
}
```
Jika `code_phys` + `data_phys` berhasil tapi `stack_phys` gagal, 2
halaman fisik bocor selamanya.

**Fix**:
```c
if (!code_phys || !data_phys || !stack_phys) {
    if (code_phys)   pfa_free_page(code_phys);
    if (data_phys)  pfa_free_page(data_phys);
    if (stack_phys) pfa_free_page(stack_phys);
    return;
}
```

Juga ditambahkan defense-in-depth di `pfa_free_page()`:
```c
if (!physical_addr) return;  /* jangan free NULL (=page 0 fisik) */
```

---

### B9 — RTL8139 kebocoran halaman + RX wrap-around bug + uint16_t underflow

**Lokasi**: `kernel/network/rtl8139/rtl8139.c:79-81, 113, 129`

**Gejala**:
1. **Page leak**: saat `pfa_alloc_page()` gagal untuk `g_tx_buf[i]` di
   loop init, kode hanya `return false` tanpa membebaskan `g_rx_buf`
   (yang sudah dialokasi via `pfa_alloc_pages` ~3 halaman) dan
   `g_tx_buf[0..i-1]` yang sudah berhasil.
2. **RX wrap-around**: `(uint16_t*)header = g_rx_buf + g_rx_offset`
   mengasumsikan header 4-byte tidak terbelah antara akhir dan awal
   buffer. Tapi RTL8139 memakai RX buffer melingkar — saat `g_rx_offset`
   dekat akhir buffer, header split → status/plen terbaca sebagai sampah.
3. **uint16_t underflow**: `g_rx_offset -= RX_BUF_SIZE` meng-underflow
   jadi 0xFFF0.. saat `g_rx_offset < RX_BUF_SIZE` setelah wrap. Juga
   `(uint16_t)(g_rx_offset - 16)` underflow saat `g_rx_offset < 16`.

**Fix**:
1. Rollback semua alokasi (`g_rx_buf`, `g_tx_buf[0..i-1]`) saat init gagal.
2. Baca header 4-byte dengan byte-by-byte wrapping:
   ```c
   for (int i = 0; i < 4; i++)
       hdr_bytes[i] = g_rx_buf[(hdr_off + i) % RX_BUF_SIZE];
   ```
3. Validasi `plen < 4` (paket korupsi) sebelum komputasi `plen - 4`.
4. Hitung `g_rx_offset` baru pakai `uint32_t` lalu `% RX_BUF_SIZE`.
5. Hitung CAPR dengan `((uint32_t)g_rx_offset + RX_BUF_SIZE - 16u) % RX_BUF_SIZE`.

---

### B11 — `g_current_irq` global tunggal, fragile untuk SMP/NMI

**Lokasi**: `kernel/interrupt/irq_stubs.asm:18, 27, 70`

**Gejala**:
Setiap IRQ stub menulis nomor IRQ ke global `g_current_irq`, lalu
`irq_common_stub` membaca dari global tersebut. Race condition:
- Saat SMP, dua CPU boleh menyela dengan IRQ berbeda secara serentak —
  keduanya menulis ke global yang sama, hanya satu yang menang.
- Saat NMI menyela di antara `mov rax, %1` dan `mov [rel g_current_irq], rax`,
  NMI handler juga menulis ke global yang sama. Setelah NMI return,
  IRQ stub melanjutkan dengan global yang sudah ditimpa oleh NMI.

**Fix**:
Hapus global `g_current_irq`. Setiap stub meletakkan nomor IRQ di
STACK pada posisi di luar `process_stack_frame_t` (antara GPR block
dan hardware frame):

```nasm
%macro IRQ_STUB 1
irq_stub_%1:
    sub  rsp, 8              ; cadangkan slot untuk IRQ_NUM
    push rax                  ; simpan user rax
    mov  rax, %1
    mov  [rsp + 8], rax        ; tulis IRQ_NUM ke slot cadangan
    pop  rax                  ; restore user rax
    jmp  irq_common_stub
%endmacro

irq_common_stub:
    push rax..r15             ; 15 GPR pushes
    mov  rdi, [rsp + 15*8]    ; arg1 = IRQ_NUM dari slot cadangan
    mov  rsi, rsp             ; arg2 = process_stack_frame_t*
    call irq_dispatch
    pop  r15..rax
    add  rsp, 8               ; buang slot IRQ_NUM
    iretq
```

Layout stack setelah fix:
```
[rsp + 0]    = r15  (process_stack_frame_t.r15, lowest)
...
[rsp + 14*8] = rax  (process_stack_frame_t.rax, highest of GPR block)
[rsp + 15*8] = IRQ_NUM  (di luar struct, tidak menggeser layout)
[rsp + 16*8] = RIP     (hardware frame start)
...
```

Karena IRQ_NUM berada di LUAR `process_stack_frame_t`, layout struct
PERSIS sama dengan yang diharapkan scheduler.

---

### B12 — `fat32_make_node` tanpa counterpart `fat32_free_node`

**Lokasi**: `kernel/filesystem/fat32/fat32.c:69-84`

**Gejala**:
`make_node()` meng-allokasi dua struct (`fat32_node_t` untuk `fs_data`,
`vfs_node_t` untuk node generic), tapi tidak ada fungsi free-nya. Node
transient (mis. hasil `readdir()` yang langsung dipakai untuk `stat()`
lalu dibuang) tidak bisa dibebaskan. Kebocoran ratusan byte per file
saat listing direktori besar.

**Fix**:
Tambah `fat32_free_node()` di `fat32.c` + deklarasi di `fat32.h`:
```c
void fat32_free_node(vfs_node_t *node) {
    if (!node) return;
    if (node->fs_data) {
        kfree(node->fs_data);
        node->fs_data = NULL;
    }
    kfree(node);
}
```

Catatan: TIDAK dipanggil otomatis oleh `vfs_close()` karena VFS meng-cache
node untuk path resolution. Hanya panggil untuk node transient yang
diketahui tidak lagi dipegang VFS.

---

### Makefile — Tambah `-Werror` ke `CFLAGS_KERNEL` dan `CFLAGS_UEFI`

**Lokasi**: `boot/Makefile` (section 3)

**Gejala**:
Bug B1 (passing `pcb_t*` ke parameter `uint64_t`) seharusnya tertangkap
oleh compiler sebagai error. Tapi karena tidak ada `-Werror`, GCC hanya
mengeluarkan warning yang lolos ke build. Ini root cause mengapa bug
seperti B1 bisa shipped ke production.

**Fix**:
```make
CFLAGS_UEFI   := -Wall -Wextra -Werror -ffreestanding ...
CFLAGS_KERNEL := -Wall -Wextra -Werror -ffreestanding ...
```

Sekarang setiap warning (unused variable, implicit cast, signedness
mismatch, dst.) langsung jadi error dan build gagal. Memaksa developer
membersihkan semua warning sebelum kode bisa di-build.

---

## Verifikasi

Untuk memverifikasi semua perbaikan sudah diterapkan, jalankan:

```bash
grep -rn "B[0-9]\+ FIX" kernel/ boot/
```

Seharusnya menampilkan tag `B1 FIX` ... `B12 FIX` di lokasi yang
diharapkan (lihat tabel di atas).

---

## Yang TIDAK Diubah

- Semua file yang TIDAK tercantum di atas dipertahankan apa adanya dari
  upload asli. Tidak ada refactor besar-besaran — hanya bug spesifik
  yang ditambal.
- Struktur direktori, nama file, dan tata letak proyek dipertahankan.
- Komentar yang ada dipertahankan; komentar baru hanya ditambahkan untuk
  menjelaskan perbaikan (tag `B<n> FIX`).

---

## Latent Fixes (Bonus)

Bug-bug berikut TIDAK termasuk dalam daftar B1-B12 awal, tapi ditemukan
saat verifikasi bahwa dengan `-Werror` ditambahkan, build gagal. Karena
tujuan akhir adalah "fix semua bug dan bisa di-build", bug-bug berikut
juga ditambal.

### L1 — `memory.h` tidak meng-include `paging.h`

**Lokasi**: `kernel/include/memory.h`

`PAGE_USER_FLAG` / `PAGE_RW_FLAG` / `PAGE_NX_FLAG` didefinisikan di
`kernel/memory/paging.h` tapi dipakai di `syscall.c`, `user/user_demo.c`,
dan `loader/elf.c`. Tidak ada di antara file-file tersebut yang
meng-include `paging.h` langsung. Sebelumnya mungkin "bekerja" secara
tidak sengaja via include transitive yang inkonsisten. Sekarang
`memory.h` secara eksplisit include `paging.h` (lihat komentar
`B-LATENT-FIX` di `memory.h`).

### L2 — `elf.c` typo `eh->p_phoff` (harus `e_phoff`)

**Lokasi**: `kernel/loader/elf.c:72`

```c
const elf64_phdr_t *ph = (const elf64_phdr_t*)(data + eh->p_phoff);
```

Field `p_phoff` tidak ada di struct `elf64_ehdr_t`; yang benar `e_phoff`.
Build gagal dengan `'elf64_ehdr_t' has no member named 'p_phoff'`.
Diperbaiki ke `eh->e_phoff`.

### L3 — `sys_brk` unused parameter

**Lokasi**: `kernel/syscall/syscall.c:243`

```c
static int64_t sys_brk(uint64_t new_brk, uint64_t a2, uint64_t a3) {
    (void)a2; (void)a3;
    /* 'new_brk' tidak dipakai — sampai tracking heap per-proses ada */
    return 0;
}
```

Dengan `-Werror`, warning "unused parameter" langsung jadi error. Fix:
tambah `(void)new_brk;`.

### L4 — `shell.c` unused variable `line` di `cmd_ps`

**Lokasi**: `kernel/shell/shell.c:58`

`char line[128];` dideklarasikan tapi tidak pernah dipakai di dalam loop
`for`. Dihapus.
