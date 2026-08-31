# =============================================================================
# TRINITY-X KERNEL PROJECT - UNIFIED BUILD SYSTEM (FINAL FIXED + OVMF)
# /TRINITYX/boot/Makefile
# =============================================================================

ROOT_DIR      := ..
BUILD_DIR     := $(ROOT_DIR)/build
ISO_DIR       := $(BUILD_DIR)/iso
EFI_DIR       := $(ISO_DIR)/EFI/BOOT
BIOS_DIR      := $(ISO_DIR)/boot
KERNEL_BUILD  := $(BUILD_DIR)/kernel
BOOT_BUILD    := $(BUILD_DIR)/boot

CC            := gcc
AS            := gcc
LD            := ld
OBJCOPY       := objcopy
AR            := ar
NASM          := nasm

.PHONY: check source-check
source-check:
	@echo "Memeriksa seluruh source C dengan -Wall -Wextra -Werror..."
	@set -e; for f in $$(find $(KERNEL_SRC_DIR) -type f -name '*.c' 2>/dev/null); do \
		$(CC) $(CFLAGS_KERNEL) -I$(ROOT_DIR)/kernel/include -I$(ROOT_DIR)/kernel -fsyntax-only $$f; \
	done
	@echo "Source-check: OK"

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

OVMF_PATH := $(shell find /usr/share -name "OVMF_CODE*.fd" 2>/dev/null | head -1)
ifeq ($(strip $(OVMF_PATH)),)
OVMF_PATH := /usr/share/edk2/x64/OVMF_CODE.4m.fd
endif

ISOHDPFX := $(shell find /usr/lib /usr/share -name "isohdpfx.bin" 2>/dev/null | head -1)
ifeq ($(strip $(ISOHDPFX)),)
ISOHDPFX := /usr/lib/ISOLINUX/isohdpfx.bin
endif

CFLAGS_UEFI   := -Wall -Wextra -Werror -ffreestanding -fno-builtin -fno-stack-protector \
                 -fshort-wchar -fpic -mno-red-zone -mno-mmx -mno-sse -mno-sse2 \
                 -maccumulate-outgoing-args -fno-stack-check \
                 -O2 -I/usr/include/efi -I/usr/include/efi/x86_64 -DEFI_FUNCTION_WRAPPER
ASFLAGS       := -c -x assembler-with-cpp
LDFLAGS_UEFI  := -nostdlib -znocombreloc \
                 -T /usr/lib/elf_x86_64_efi.lds \
                 -shared -Bsymbolic -L/usr/lib
LIBS_UEFI     := -lefi -lgnuefi

CFLAGS_KERNEL := -Wall -Wextra -Werror -ffreestanding -fno-builtin -fno-stack-protector \
                 -fno-exceptions -mno-red-zone -O2 -g \
                 -mcmodel=kernel -fno-pic -fno-pie -mgeneral-regs-only \
                 -MMD -MP
LDFLAGS_KERNEL:= -nostdlib -static -m elf_x86_64 -T $(ROOT_DIR)/kernel/linker.ld

NASMFLAGS     := -f elf64 -g -F dwarf

# Aturan untuk membuat direktori secara otomatis
$(BOOT_BUILD):
	@mkdir -p $@

$(KERNEL_BUILD):
	@mkdir -p $@

$(ISO_DIR):
	@mkdir -p $@

$(EFI_DIR):
	@mkdir -p $@

$(BIOS_DIR):
	@mkdir -p $@

.PHONY: all
all: check build-bootloader build-kernel create-iso
	@echo "================================================="
	@echo "TRINITY-X berhasil dibangun! Jalankan 'make run'."
	@echo "================================================="

.PHONY: prepare
prepare: $(BOOT_BUILD) $(KERNEL_BUILD) $(ISO_DIR) $(EFI_DIR) $(BIOS_DIR)

# Prefer the distro GNU-EFI CRT0.  This is important: the firmware-facing
# startup object is ABI-sensitive and the copy shipped by GNU-EFI is the
# reference implementation used by the installed libgnuefi.a.  We keep the
# project copy only as a fallback for machines without the distro object.
CRT0_EFI_OBJ := $(shell find /usr/lib /usr/lib64 /usr/lib/x86_64-linux-gnu -name 'crt0-efi-x86_64.o' 2>/dev/null | head -1)
ifeq ($(strip $(CRT0_EFI_OBJ)),)
CRT0_EFI_OBJ := $(BOOT_BUILD)/crt0-efi-x86_64.o
endif

BOOTLOADER_OBJS := $(BOOT_BUILD)/main.o
BOOTLOADER_SO   := $(BOOT_BUILD)/bootloader.so
BOOTLOADER_EFI  := $(EFI_DIR)/BOOTX64.EFI
MBR_BIN         := $(BIOS_DIR)/mbr.bin

$(BOOT_BUILD)/crt0-efi-x86_64.o: uefi/crt0-efi-x86_64.S | $(BOOT_BUILD)
	$(AS) $(ASFLAGS) $< -o $@

$(BOOT_BUILD)/main.o: uefi/main.c | $(BOOT_BUILD)
	$(CC) $(CFLAGS_UEFI) -c $< -o $@

$(BOOTLOADER_SO): $(BOOTLOADER_OBJS) $(CRT0_EFI_OBJ)
	$(LD) $(LDFLAGS_UEFI) $(CRT0_EFI_OBJ) $(BOOTLOADER_OBJS) $(LIBS_UEFI) -o $@

$(BOOTLOADER_EFI): $(BOOTLOADER_SO) | $(EFI_DIR)
	$(OBJCOPY) -j .text -j .sdata -j .data -j .rodata -j .dynamic -j .dynsym \
                   -j .rel -j .rela -j .rel.* -j .rela.* -j .reloc \
                   --output-target=efi-app-x86_64 --subsystem=10 $< $@
	@file $@ | grep -Eiq 'PE32\+.*x86-64|PE32\+ executable' || { echo "ERROR: BOOTX64.EFI bukan PE32+ x86-64 yang valid"; file $@; exit 1; }
	@objdump -p $@ 2>/dev/null | grep -Eq 'Subsystem[[:space:]]+0000000a|Subsystem[[:space:]]+10' || { echo "ERROR: BOOTX64.EFI bukan UEFI application subsystem"; objdump -p $@ | head -40; exit 1; }

$(BOOT_BUILD)/boot.o: bios/boot.S | $(BOOT_BUILD)
	$(AS) -c $< -o $@

$(MBR_BIN): $(BOOT_BUILD)/boot.o | $(BIOS_DIR)
	$(LD) -Ttext 0x7C00 --oformat binary $< -o $@

.PHONY: build-bootloader
build-bootloader: $(BOOTLOADER_EFI) $(MBR_BIN)

KERNEL_SRC_DIR  := $(ROOT_DIR)/kernel
KERNEL_C_SRCS   := $(shell find $(KERNEL_SRC_DIR) -type f -name '*.c')
KERNEL_S_SRCS   := $(shell find $(KERNEL_SRC_DIR) -type f -name '*.S')
KERNEL_ASM_SRCS := $(filter-out $(KERNEL_SRC_DIR)/arch/ap_trampoline.asm,$(shell find $(KERNEL_SRC_DIR) -type f -name '*.asm'))
KERNEL_C_OBJS   := $(patsubst $(KERNEL_SRC_DIR)/%.c, $(KERNEL_BUILD)/%.o, $(KERNEL_C_SRCS))
KERNEL_S_OBJS   := $(patsubst $(KERNEL_SRC_DIR)/%.S, $(KERNEL_BUILD)/%.o, $(KERNEL_S_SRCS))
KERNEL_ASM_OBJS := $(patsubst $(KERNEL_SRC_DIR)/%.asm, $(KERNEL_BUILD)/%.o, $(KERNEL_ASM_SRCS))
SMP_TRAMP_BIN := $(KERNEL_BUILD)/ap_trampoline.bin
SMP_TRAMP_OBJ := $(KERNEL_BUILD)/ap_trampoline_blob.o
KERNEL_OBJS     := $(KERNEL_C_OBJS) $(KERNEL_S_OBJS) $(KERNEL_ASM_OBJS) $(SMP_TRAMP_OBJ)
KERNEL_ELF      := $(KERNEL_BUILD)/kernel.elf

$(KERNEL_BUILD)/%.o: $(KERNEL_SRC_DIR)/%.c | $(KERNEL_BUILD)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_KERNEL) -c $< -o $@

$(KERNEL_BUILD)/%.o: $(KERNEL_SRC_DIR)/%.S | $(KERNEL_BUILD)
	@mkdir -p $(dir $@)
	$(AS) -c $< -o $@

$(KERNEL_BUILD)/%.o: $(KERNEL_SRC_DIR)/%.asm | $(KERNEL_BUILD)
	@mkdir -p $(dir $@)
	$(NASM) $(NASMFLAGS) $< -o $@

$(SMP_TRAMP_BIN): $(KERNEL_SRC_DIR)/arch/ap_trampoline.asm | $(KERNEL_BUILD)
	$(NASM) -f bin $< -o $@

$(SMP_TRAMP_OBJ): $(SMP_TRAMP_BIN) | $(KERNEL_BUILD)
	$(OBJCOPY) -I binary -O elf64-x86-64 -B i386 \
		--rename-section .data=.rodata,alloc,load,readonly,data,contents \
		--redefine-sym _binary____build_kernel_ap_trampoline_bin_start=_binary_kernel_arch_ap_trampoline_bin_start \
		--redefine-sym _binary____build_kernel_ap_trampoline_bin_end=_binary_kernel_arch_ap_trampoline_bin_end \
		--redefine-sym _binary____build_kernel_ap_trampoline_bin_size=_binary_kernel_arch_ap_trampoline_bin_size \
		$< $@

$(KERNEL_ELF): $(KERNEL_OBJS)
	$(LD) $(LDFLAGS_KERNEL) $^ -o $@

-include $(KERNEL_C_OBJS:.o=.d)

.PHONY: build-kernel
build-kernel: $(KERNEL_ELF)

ISO_FILE := $(BUILD_DIR)/trinityx.iso

$(ISO_DIR)/boot/kernel.elf: $(KERNEL_ELF) | $(ISO_DIR)
	@mkdir -p $(dir $@)
	cp $< $@

EFI_BOOT_IMAGE := $(BOOT_BUILD)/efiboot.img
ISO_EFI_IMAGE  := $(BIOS_DIR)/efiboot.img

$(EFI_BOOT_IMAGE): $(BOOTLOADER_EFI) $(KERNEL_ELF) | $(BOOT_BUILD)
	rm -f $@
	truncate -s 64M $@
	mformat -i $@ -F -v TRINITYX ::
	mmd -i $@ ::/EFI ::/EFI/BOOT ::/boot
	mcopy -i $@ $(BOOTLOADER_EFI) ::/EFI/BOOT/BOOTX64.EFI
	mcopy -i $@ $(KERNEL_ELF) ::/boot/kernel.elf

$(ISO_EFI_IMAGE): $(EFI_BOOT_IMAGE) | $(BIOS_DIR)
	cp $< $@

$(ISO_FILE): $(BOOTLOADER_EFI) $(MBR_BIN) $(ISO_DIR)/boot/kernel.elf $(ISO_EFI_IMAGE) | $(ISO_DIR)
	xorriso -as mkisofs \
                -isohybrid-mbr $(ISOHDPFX) \
                -b boot/mbr.bin -no-emul-boot -boot-load-size 4 -boot-info-table \
                -eltorito-alt-boot -e boot/efiboot.img -no-emul-boot \
                -isohybrid-gpt-basdat \
                -o $@ $(ISO_DIR)

.PHONY: create-iso
create-iso: $(ISO_FILE)

.PHONY: run
run: prepare $(ISO_FILE)
	@if [ ! -f "$(OVMF_PATH)" ]; then \
                echo "ERROR: File OVMF tidak ditemukan di $(OVMF_PATH)."; \
                echo "Coba install edk2-ovmf: sudo pacman -S edk2-ovmf"; \
                exit 1; \
        fi
	@if [ ! -f /tmp/OVMF_VARS.4m.fd ]; then \
                cp /usr/share/edk2/x64/OVMF_VARS.4m.fd /tmp/OVMF_VARS.4m.fd; \
        fi
	qemu-system-x86_64 \
                -drive if=pflash,format=raw,readonly=on,file=$(OVMF_PATH) \
                -drive if=pflash,format=raw,file=/tmp/OVMF_VARS.4m.fd \
                -cdrom $(ISO_FILE) \
                -m 2G \
                -smp 2

.PHONY: debug
debug: prepare $(ISO_FILE)
	@if [ ! -f "$(OVMF_PATH)" ]; then \
                echo "ERROR: File OVMF tidak ditemukan di $(OVMF_PATH)."; \
                exit 1; \
        fi
	@if [ ! -f /tmp/OVMF_VARS.4m.fd ]; then \
                cp /usr/share/edk2/x64/OVMF_VARS.4m.fd /tmp/OVMF_VARS.4m.fd; \
        fi
	qemu-system-x86_64 \
                -s -S \
                -drive if=pflash,format=raw,readonly=on,file=$(OVMF_PATH) \
                -drive if=pflash,format=raw,file=/tmp/OVMF_VARS.4m.fd \
                -cdrom $(ISO_FILE) \
                -m 2G \
                -smp 2

.PHONY: iso
iso: $(ISO_FILE)

.PHONY: clean
clean:
	rm -rf $(BUILD_DIR)
	rm -f compile_commands.json

.PHONY: report
report:
	@echo "Kompilasi berhasil. File ISO: $(ISO_FILE)"
