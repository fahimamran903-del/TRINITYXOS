# =============================================================================
# TRINITY-X KERNEL PROJECT - ROOT WRAPPER MAKEFILE
# /TRINITYX/Makefile
#
# Item #10 audit: build+test harus bisa 'make', 'make test', 'make run' dari
# root PROJ, bukan harus masuk boot/ manual. Makefile asli (boot/Makefile)
# TIDAK dipindah/ditulis ulang -- semua rule sesungguhnya masih di sana
# (relative paths di dalamnya, mis. ROOT_DIR := .., bergantung pada cwd=boot/).
# Wrapper ini cuma mendelegasikan tiap target ke boot/Makefile dengan cwd
# yang benar, supaya perilaku build TIDAK berubah sama sekali.
# =============================================================================

.PHONY: all build test run debug iso clean report check source-check kernel-v3-check help

all: build

build:
	$(MAKE) -C boot all

iso:
	$(MAKE) -C boot iso

run:
	$(MAKE) -C boot run

debug:
	$(MAKE) -C boot debug

check:
	$(MAKE) -C boot check

source-check:
	$(MAKE) -C boot source-check

report:
	$(MAKE) -C boot report

clean:
	$(MAKE) -C boot clean

# -----------------------------------------------------------------------------
# make test: build kernel.elf, lalu boot headless di QEMU (serial->stdout,
# tanpa display) selama TEST_TIMEOUT detik, capture serial log, dan grep
# baris "Stable"/"lolos" dari tiap self-test wajib + deteksi panic/triple
# fault. Regression test murah: kalau kernel gagal compile, gagal link,
# atau salah satu self-test boot-time TIDAK muncul di log, target ini
# exit non-zero dan CI/manual run langsung tahu ada yang rusak.
# -----------------------------------------------------------------------------
TEST_TIMEOUT ?= 20
OVMF_TEST := $(shell find /usr/share -iname "OVMF.fd" 2>/dev/null | head -1)

test: build
	@echo "=== TRINITY-X regression test: boot di QEMU headless (timeout $(TEST_TIMEOUT)s) ==="
	@if [ -z "$(OVMF_TEST)" ]; then echo "ERROR: OVMF.fd tidak ditemukan"; exit 1; fi
	@timeout $(TEST_TIMEOUT) qemu-system-x86_64 \
		-bios $(OVMF_TEST) \
		-cdrom build/trinityx.iso \
		-m 2G -smp 2 -nographic -serial mon:stdio -display none \
		> build/test-serial.log 2>&1 || true
	@echo "--- log tersimpan di build/test-serial.log ---"
	@FAIL=0; \
	for marker in \
		"Memory Manager Stable" \
		"VFS Stable" \
		"RAMFS Stable" \
		"Object Manager Stable" \
		"Service Framework Stable" \
		"IPC Stable" \
		"Power Management Stable" \
		"trinity-init] PID 1 created, pid=1" \
		"Hello from Ring3"; \
	do \
		if grep -qF "$$marker" build/test-serial.log; then \
			echo "  [OK] $$marker"; \
		else \
			echo "  [FAIL] $$marker TIDAK ditemukan di log"; \
			FAIL=1; \
		fi; \
	done; \
	if grep -qiE "panic|triple fault|PAGE FAULT.*unhandled" build/test-serial.log; then \
		echo "  [FAIL] terdeteksi panic/fault fatal di log"; \
		FAIL=1; \
	fi; \
	if [ "$$FAIL" = "1" ]; then \
		echo "=== REGRESSION TEST GAGAL ==="; exit 1; \
	else \
		echo "=== REGRESSION TEST LOLOS ==="; \
	fi

.PHONY: kernel-v3-check
kernel-v3-check:
	$(MAKE) -C boot source-check
	@test -f kernel/arch/cpu.c && test -f kernel/arch/smp.c
	@test -f kernel/memory/buddy.c && test -f kernel/security/capability.c
	@test -f kernel/compat/linux/linux_abi.c && test -f kernel/compat/win32/pe_abi.c
	@test -f kernel/compat/android/android_abi.c && test -f kernel/compat/darwin/darwin_abi.c
	@echo "Kernel-v3 structural checks: OK"

help:
	@echo "TRINITY-X root targets:"
	@echo "  make          - build ISO (delegasi ke boot/Makefile all)"
	@echo "  make test     - build + boot headless QEMU + verifikasi self-test log"
	@echo "  make run      - build + jalankan QEMU interaktif"
	@echo "  make debug    - build + QEMU dengan gdbstub (-s -S)"
	@echo "  make clean    - hapus build/"
