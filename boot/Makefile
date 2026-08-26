# =============================================================================
# TRINITY-X KERNEL PROJECT - UNIFIED BUILD SYSTEM (FINAL)
# /TRINITYX/boot/Makefile
# =============================================================================

# -----------------------------------------------------------------------------
# 1.  VARIABEL PROYEK & DIREKTORI
# -----------------------------------------------------------------------------
# PERBAIKAN KRUSIAL: sebelumnya komentar '# karena Makefile di boot/, naik
# satu folder' ditulis di baris yang sama SETELAH nilai '..', dipisahkan
# banyak spasi. GNU Make memang membuang teks '#...' sebagai komentar, TAPI
# TIDAK membuang spasi di depannya, sehingga ROOT_DIR sebenarnya bernilai
# "..                      " (titik-dua diikuti banyak spasi tersembunyi!).
# Setiap variabel turunan seperti $(ROOT_DIR)/build lalu menjadi
# "..                      /build" — ketika dipakai sebagai target rule,
# Make membacanya sebagai DUA target terpisah ("..", dan "/build/...")
# yang dipisah oleh whitespace, merusak SELURUH rule di file ini (itulah
# sumber error "missing separator", "overriding recipe for target '..'",
# dan "find: '/kernel': No such file or directory"). Karena Makefile di
# boot/, kita naik satu folder ke root proyek.
ROOT_DIR      := ..
BUILD_DIR     := $(ROOT_DIR)/build
ISO_DIR       := $(BUILD_DIR)/iso
EFI_DIR       := $(ISO_DIR)/EFI/BOOT
BIOS_DIR      := $(ISO_DIR)/boot
KERNEL_BUILD  := $(BUILD_DIR)/kernel
BOOT_BUILD    := $(BUILD_DIR)/boot

# Toolchain
CC            := gcc
# AS dipakai untuk file .S (preprocessed assembler)
AS            := gcc
LD            := ld
OBJCOPY       := objcopy
AR            := ar
NASM          := nasm

# -----------------------------------------------------------------------------
# 2.  CEK KETERSEDIAAN TOOLCHAIN & FILE-FILE PENTING (otomatis)
# -----------------------------------------------------------------------------
.PHONY: check
check:
	@which $(CC)      >/dev/null || (echo "ERROR: gcc tidak ditemukan"; exit 1)
	@which $(LD)      >/dev/null || (echo "ERROR: ld tidak ditemukan"; exit 1)
	@which $(OBJCOPY) >/dev/null || (echo "ERROR: objcopy tidak ditemukan"; exit 1)
	@which $(NASM)    >/dev/null || (echo "ERROR: nasm tidak ditemukan (install nasm)"; exit 1)
	@which xorriso    >/dev/null || (echo "ERROR: xorriso tidak ditemukan (install xorriso)"; exit 1)
	@which mformat    >/dev/null || (echo "ERROR: mtools tidak ditemukan (install mtools)"; exit 1)
	@which mmd        >/dev/null || (echo "ERROR: mtools tidak ditemukan (install mtools)"; exit 1)
	@which mcopy      >/dev/null || (echo "ERROR: mtools tidak ditemukan (install mtools)"; exit 1)
	@echo "Cek toolchain: OK"

# Cari file OVMF secara otomatis
OVMF_PATH := $(shell find /usr/share -name "OVMF_CODE.fd" 2>/dev/null | head -1)
ifeq ($(strip $(OVMF_PATH)),)
OVMF_PATH := /usr/share/OVMF/OVMF_CODE.fd
# default, dipakai jika pencarian otomatis di atas gagal menemukan file
endif

# Cari isohdpfx.bin (untuk BIOS hybrid)
ISOHDPFX := $(shell find /usr/lib /usr/share -name "isohdpfx.bin" 2>/dev/null | head -1)
ifeq ($(strip $(ISOHDPFX)),)
$(warning "isohdpfx.bin tidak ditemukan, BIOS boot mungkin gagal. Install syslinux atau isolinux.")
ISOHDPFX := /usr/lib/ISOLINUX/isohdpfx.bin
# fallback jika tidak ditemukan otomatis
endif

# -----------------------------------------------------------------------------
# 3.  FLAGS KOMPILASI / LINK
# -----------------------------------------------------------------------------
# UEFI bootloader
# B-FIX-MAKEFILE: tambah -Werror supaya warning (mis. implicit pointer-to-int
# cast yang menyembunyikan bug B1) langsung jadi error dan build gagal.
# Tanpa -Werror, bug seperti mmu_map_page(proc, ...) dengan tipe argumen
# salah lolos sebagai warning dan korupsi memori runtime terjadi.
CFLAGS_UEFI   := -Wall -Wextra -Werror -ffreestanding -fno-builtin -fno-stack-protector \
                 -fshort-wchar -mno-red-zone -maccumulate-outgoing-args \
                 -O2 -I/usr/include/efi -I/usr/include/efi/x86_64 -DEFI_FUNCTION_WRAPPER
# ASFLAGS dipakai untuk file .S
ASFLAGS       := -c -x assembler-with-cpp
LDFLAGS_UEFI  := -nostdlib -znocombreloc \
                 -T /usr/lib/elf_x86_64_efi.lds \
                 -shared -Bsymbolic -L/usr/lib
LIBS_UEFI     := -lefi -lgnuefi

# Kernel (dengan dependency generation)
# PERBAIKAN:
#  - "-fno-rtti" dihapus: flag ini hanya berlaku untuk C++, di C cuma
#    menghasilkan warning tiap kali kompilasi (tidak ada efek nyata).
#  - "-fno-pic -fno-pie" ditambahkan: tanpa ini, GCC modern (default toolchain
#    Ubuntu mengaktifkan PIE) akan GAGAL kompilasi setiap file kernel dengan
#    error "code model kernel does not support PIC mode", karena
#    -mcmodel=kernel tidak kompatibel dengan kode posisi-independen.
#  - "-mgeneral-regs-only" ditambahkan: tanpa ini, compiler GAGAL pada semua
#    fungsi __attribute__((interrupt)) di kernel/arch/idt.c dengan error
#    "SSE instructions aren't allowed in an interrupt service routine".
#  - B-FIX-MAKEFILE: tambah -Werror supaya bug seperti B1 (passing pcb_t* ke
#    parameter uint64_t) langsung jadi error build, bukan warning yang
#    diabaikan. Juga supaya penambahan ekstensi ke depan tidak bisa lolos
#    tanpa membersihkan semua warning.
CFLAGS_KERNEL := -Wall -Wextra -Werror -ffreestanding -fno-builtin -fno-stack-protector \
                 -fno-exceptions -mno-red-zone -O2 -g \
                 -mcmodel=kernel -fno-pic -fno-pie -mgeneral-regs-only \
                 -MMD -MP   # untuk generate dependency .d
LDFLAGS_KERNEL:= -nostdlib -static -m elf_x86_64 -T $(ROOT_DIR)/kernel/linker.ld

# NASM flags (ELF64, dengan debug info)
NASMFLAGS     := -f elf64 -g -F dwarf

# -----------------------------------------------------------------------------
# 4.  TARGET UTAMA
# -----------------------------------------------------------------------------
.PHONY: all
all: check prepare build-bootloader build-kernel create-iso
	@echo "================================================="
	@echo "TRINITY-X berhasil dibangun! Jalankan 'make run'."
	@echo "================================================="

# -----------------------------------------------------------------------------
# 5.  PERSIAPAN DIREKTORI
# -----------------------------------------------------------------------------
.PHONY: prepare
prepare:
	@mkdir -p $(BUILD_DIR) $(ISO_DIR) $(EFI_DIR) $(BIOS_DIR) $(KERNEL_BUILD) $(BOOT_BUILD)

# -----------------------------------------------------------------------------
# 6.  MEMBANGUN BOOTLOADER (UEFI + BIOS)
# -----------------------------------------------------------------------------
BOOTLOADER_OBJS := $(BOOT_BUILD)/crt0-efi-x86_64.o $(BOOT_BUILD)/main.o
BOOTLOADER_SO   := $(BOOT_BUILD)/bootloader.so
BOOTLOADER_EFI  := $(EFI_DIR)/BOOTX64.EFI
MBR_BIN         := $(BIOS_DIR)/mbr.bin

# 6a. UEFI bootloader
$(BOOT_BUILD)/crt0-efi-x86_64.o: uefi/crt0-efi-x86_64.S
	$(AS) $(ASFLAGS) $< -o $@

$(BOOT_BUILD)/main.o: uefi/main.c
	$(CC) $(CFLAGS_UEFI) -c $< -o $@

$(BOOTLOADER_SO): $(BOOTLOADER_OBJS)
	$(LD) $(LDFLAGS_UEFI) $^ $(LIBS_UEFI) -o $@

$(BOOTLOADER_EFI): $(BOOTLOADER_SO)
	$(OBJCOPY) -j .text -j .sdata -j .data -j .dynamic -j .dynsym \
                   -j .rel -j .rela -j .reloc --target=efi-app-x86_64 $< $@

# 6b. BIOS MBR
$(BOOT_BUILD)/boot.o: bios/boot.S
	$(AS) -c $< -o $@

$(MBR_BIN): $(BOOT_BUILD)/boot.o
	$(LD) -Ttext 0x7C00 --oformat binary $< -o $@

.PHONY: build-bootloader
build-bootloader: $(BOOTLOADER_EFI) $(MBR_BIN)

# -----------------------------------------------------------------------------
# 7.  MEMBANGUN KERNEL (dengan otomatisasi dan dependency)
# -----------------------------------------------------------------------------
KERNEL_SRC_DIR  := $(ROOT_DIR)/kernel

# Kumpulkan semua source (C, .S, .asm)
KERNEL_C_SRCS   := $(shell find $(KERNEL_SRC_DIR) -type f -name '*.c')
KERNEL_S_SRCS   := $(shell find $(KERNEL_SRC_DIR) -type f -name '*.S')
KERNEL_ASM_SRCS := $(shell find $(KERNEL_SRC_DIR) -type f -name '*.asm')

# Objek yang dihasilkan
KERNEL_C_OBJS   := $(patsubst $(KERNEL_SRC_DIR)/%.c, $(KERNEL_BUILD)/%.o, $(KERNEL_C_SRCS))
KERNEL_S_OBJS   := $(patsubst $(KERNEL_SRC_DIR)/%.S, $(KERNEL_BUILD)/%.o, $(KERNEL_S_SRCS))
KERNEL_ASM_OBJS := $(patsubst $(KERNEL_SRC_DIR)/%.asm, $(KERNEL_BUILD)/%.o, $(KERNEL_ASM_SRCS))

KERNEL_OBJS     := $(KERNEL_C_OBJS) $(KERNEL_S_OBJS) $(KERNEL_ASM_OBJS)
KERNEL_ELF      := $(KERNEL_BUILD)/kernel.elf

# Aturan kompilasi C (dengan dependency otomatis)
$(KERNEL_BUILD)/%.o: $(KERNEL_SRC_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_KERNEL) -c $< -o $@

# Aturan kompilasi assembler (preprocessed, .S)
$(KERNEL_BUILD)/%.o: $(KERNEL_SRC_DIR)/%.S
	@mkdir -p $(dir $@)
	$(AS) -c $< -o $@

# Aturan kompilasi assembly murni (.asm) dengan NASM
$(KERNEL_BUILD)/%.o: $(KERNEL_SRC_DIR)/%.asm
	@mkdir -p $(dir $@)
	$(NASM) $(NASMFLAGS) $< -o $@

# Link kernel
$(KERNEL_ELF): $(KERNEL_OBJS)
	$(LD) $(LDFLAGS_KERNEL) $^ -o $@

# Sertakan file dependency (.d) yang dihasilkan oleh -MMD -MP (hanya untuk C)
-include $(KERNEL_C_OBJS:.o=.d)

.PHONY: build-kernel
build-kernel: $(KERNEL_ELF)

# -----------------------------------------------------------------------------
# 8.  MEMBUAT ISO BOOTABLE (hybrid UEFI+BIOS)
# -----------------------------------------------------------------------------
ISO_FILE := $(BUILD_DIR)/trinityx.iso

# Salin kernel ke dalam ISO
$(ISO_DIR)/boot/kernel.elf: $(KERNEL_ELF)
	@mkdir -p $(dir $@)
	cp $< $@

EFI_BOOT_IMAGE := $(BOOT_BUILD)/efiboot.img
ISO_EFI_IMAGE  := $(BIOS_DIR)/efiboot.img

$(EFI_BOOT_IMAGE): $(BOOTLOADER_EFI) $(KERNEL_ELF)
	rm -f $@
	truncate -s 64M $@
	mformat -i $@ -F -v TRINITYX ::
	mmd -i $@ ::/EFI ::/EFI/BOOT ::/boot
	mcopy -i $@ $(BOOTLOADER_EFI) ::/EFI/BOOT/BOOTX64.EFI
	mcopy -i $@ $(KERNEL_ELF) ::/boot/kernel.elf

$(ISO_EFI_IMAGE): $(EFI_BOOT_IMAGE)
	cp $< $@

# Buat ISO dengan xorriso (menggunakan isohdpfx yang ditemukan)
#
# PERBAIKAN PENTING: sebelumnya perintah ini hanya berisi
# "-eltorito-alt-boot -e EFI/BOOT/BOOTX64.EFI ...", yaitu entri ALTERNATE
# (UEFI) TANPA entri PRIMER (BIOS via -b) sebelumnya. "-eltorito-alt-boot"
# secara semantik mendeklarasikan boot entry TAMBAHAN setelah entri utama;
# tanpa entri utama, boot catalog yang dihasilkan cacat dan firmware (OVMF
# maupun BIOS asli) gagal mem-boot ISO ini sama sekali (diverifikasi: OVMF
# menghasilkan "BdsDxe: failed to load ... Not Found" lalu jatuh ke PXE).
# mbr.bin (boot sektor BIOS) juga sudah disalin ke ISO tapi tidak pernah
# didaftarkan sebagai boot image apapun. Sekarang -b mendaftarkan mbr.bin
# sebagai entri BIOS primer (no-emulation, memuat boot.S di 0x7C00), baru
# kemudian -eltorito-alt-boot mendaftarkan image FAT32 ESP sebagai entri UEFI.
$(ISO_FILE): $(BOOTLOADER_EFI) $(MBR_BIN) $(ISO_DIR)/boot/kernel.elf $(ISO_EFI_IMAGE)
	xorriso -as mkisofs \
                -isohybrid-mbr $(ISOHDPFX) \
                -b boot/mbr.bin -no-emul-boot -boot-load-size 4 -boot-info-table \
                -eltorito-alt-boot -e boot/efiboot.img -no-emul-boot \
                -isohybrid-gpt-basdat \
                -o $@ $(ISO_DIR)

.PHONY: create-iso
create-iso: $(ISO_FILE)

# -----------------------------------------------------------------------------
# 9.  TARGET MENJALANKAN DI QEMU
# -----------------------------------------------------------------------------
.PHONY: run
run: $(ISO_FILE)
	@if [ ! -f "$(OVMF_PATH)" ]; then \
                echo "ERROR: File OVMF tidak ditemukan di $(OVMF_PATH)."; \
                echo "Coba install ovmf atau atur variabel OVMF_PATH."; \
                exit 1; \
        fi
	qemu-system-x86_64 \
                -bios $(OVMF_PATH) \
                -cdrom $(ISO_FILE) \
                -m 2G \
                -smp 2

# -----------------------------------------------------------------------------
# 10. TARGET DEBUG (QEMU + GDB)
# -----------------------------------------------------------------------------
.PHONY: debug
debug: $(ISO_FILE)
	@if [ ! -f "$(OVMF_PATH)" ]; then \
                echo "ERROR: File OVMF tidak ditemukan di $(OVMF_PATH)."; \
                exit 1; \
        fi
	qemu-system-x86_64 \
                -s -S \
                -bios $(OVMF_PATH) \
                -cdrom $(ISO_FILE) \
                -m 2G \
                -smp 2

# -----------------------------------------------------------------------------
# 11. TARGET MEMBUAT ISO SAJA
# -----------------------------------------------------------------------------
.PHONY: iso
iso: $(ISO_FILE)

# -----------------------------------------------------------------------------
# 12. BERSIH-BERSIH
# -----------------------------------------------------------------------------
.PHONY: clean
clean:
	rm -rf $(BUILD_DIR)
	rm -f compile_commands.json

# -----------------------------------------------------------------------------
# 13. LAPORAN (opsional)
# -----------------------------------------------------------------------------
.PHONY: report
report:
	@echo "Kompilasi berhasil. File ISO: $(ISO_FILE)"