; TRINITY-X KERNEL PROJECT
; kernel/interrupt/irq_stubs.asm
;
; PERBAIKAN KRITIS (versi awal): push nomor IRQ ke STACK sebelum 15 GPR
; -> menyisipkan SATU qword ekstra antara blok GPR dan frame hardware
; (RIP/CS/RFLAGS/...), menggeser SEMUA offset process_stack_frame_t yang
; disimpan scheduler. Sekarang nomor IRQ disimpan di variabel global.
;
; B11 FIX (versi ini): pakai global g_current_irq tidak aman untuk SMP
; atau NMI yang menyela di antara `mov rax, %1` dan `mov [rel g_current_irq], rax`
; — race condition antar CPU atau IRQ berlapis mengakibatkan irq_dispatch
; membaca nomor IRQ yang salah.
;
; Solusi: setiap stub menaruh nomor IRQ sementara di stack. Common stub
; kemudian menggeser blok GPR satu qword ke atas sehingga slot IRQ tertimpa
; dan frame yang disimpan scheduler kembali persis process_stack_frame_t:
; [r15..rax][RIP][CS][RFLAGS][RSP][SS].
;
; Catatan: TRINITY belum mendukung SMP, tapi perbaikan ini membuat
; arsitektur siap untuk SMP tanpa perlu refactor IRQ stubs lagi.

extern irq_dispatch

section .text

; Macro: stub IRQ nomor %1
;
%macro IRQ_STUB 1
global irq_stub_%1
irq_stub_%1:
    push qword %1
    jmp  irq_common_stub
%endmacro

IRQ_STUB 0
IRQ_STUB 1
IRQ_STUB 2
IRQ_STUB 3
IRQ_STUB 4
IRQ_STUB 5
IRQ_STUB 6
IRQ_STUB 7
IRQ_STUB 8
IRQ_STUB 9
IRQ_STUB 10
IRQ_STUB 11
IRQ_STUB 12
IRQ_STUB 13
IRQ_STUB 14
IRQ_STUB 15

irq_common_stub:
    ; Stack sekarang: [hw_frame, IRQ_NUM] (sebelum push).
    ; Push 15 GPR sesuai urutan process_stack_frame_t (rax paling dulu
    ; di-push -> berada di alamat tertinggi blok GPR; r15 paling akhir
    ; di-push -> berada di alamat terendah / puncak stack).
    push rax
    push rbx
    push rcx
    push rdx
    push rsi
    push rdi
    push rbp
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15

    ; Sekarang layout stack (dari rsp ke atas):
    ;   [rsp + 0]   = r15  (process_stack_frame_t.r15, lowest)
    ;   ...
    ;   [rsp + 14*8] = rax  (process_stack_frame_t.rax, highest of GPR block)
    ;   [rsp + 15*8] = IRQ_NUM
    ;   [rsp + 16*8] = RIP (hardware frame start)

    mov rdx, [rsp + 15*8]      ; simpan IRQ_NUM sebelum slot ditimpa

    ; Hapus SATU slot IRQ tanpa menggeser blok GPR.
    ; Layout awal: [r15..rax][IRQ][RIP][CS][RFLAGS][RSP][SS]
    ; Layout yang dibutuhkan scheduler: [r15..rax][RIP][CS][RFLAGS][RSP][SS]
    ; Cukup pindahkan RIP ke slot IRQ, lalu buang slot paling bawah.
    ; Jangan menggeser blok GPR: jika digeser, r15 akan hilang dari frame.
    mov rax, [rsp + 16*8]      ; hardware RIP
    mov [rsp + 15*8], rax      ; timpa slot IRQ dengan RIP
    add rsp, 8                 ; sekarang rsp menunjuk process_stack_frame_t

    mov rdi, rdx               ; argumen 1 = IRQ_NUM
    mov rsi, rsp               ; argumen 2 = process_stack_frame_t*

    call irq_dispatch

    ; Catatan: jika irq_dispatch() memanggil schedule() -> switch_context()
    ; untuk proses LAIN, eksekusi TIDAK PERNAH sampai baris-baris di bawah
    ; ini pada context sekarang. Baris di bawah hanya dieksekusi jika tidak
    ; terjadi context switch (mis. IRQ selain timer, atau tidak ada proses
    ; lain untuk dijalankan) — dalam hal itu kita RESUME context yang sama
    ; yang diinterupsi.
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rbp
    pop rdi
    pop rsi
    pop rdx
    pop rcx
    pop rbx
    pop rax

    iretq

; Menandai stack sebagai non-executable (menghilangkan peringatan linker
; "missing .note.GNU-stack section implies executable stack").
section .note.GNU-stack noalloc noexec nowrite progbits
