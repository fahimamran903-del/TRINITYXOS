global switch_context
switch_context:
    ; rdi = new_stack_ptr
    ; rsi = new_cr3
    
    mov cr3, rsi           ; Ganti Paging
    mov rsp, rdi           ; Pindah ke Stack proses target (yang sudah di-prime)
    
    ; Pulihkan register general purpose (sesuai layout di struct process_stack_frame_t)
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

    ; rsp sekarang menunjuk ke lima field terakhir: [rip][cs][rflags][rsp][ss]
    ;
    ; PERBAIKAN KRITIS: IRETQ hanya mem-pop RSP/SS TAMBAHAN jika RPL dari CS
    ; yang baru saja di-pop BERBEDA dari CPL SAAT INI. switch_context() ini
    ; selalu dieksekusi di ring0 (dipanggil dari schedule(), konteks
    ; kernel/interrupt) — jadi utk target ring0 (proses kernel spt idle
    ; task), IRETQ TIDAK akan mem-pop RSP/SS (RPL sama-sama 0), meninggalkan
    ; RSP nyasar ke tengah frame sendiri. Dikonfirmasi lewat debugging
    ; nyata: idle task jalan sekali lalu korup total begitu IRQ0 kedua kali
    ; menimpa stack yang salah posisi. Ring3 (RPL=3, BEDA dari CPL=0) tidak
    ; kena bug ini — privilege change sungguhan terjadi, IRETQ pop 5 field
    ; dengan benar (dikonfirmasi: proses Ring3 demo berjalan sempurna).
    cmp qword [rsp + 8], 0x08   ; cek field 'cs' (offset 8 byte dari 'rip')
    je .return_to_ring0

    iretq                       ; target ring3: privilege change sungguhan, IRETQ benar

.return_to_ring0:
    ; Ambil rip/rflags/rsp-tujuan MANUAL dari frame (bukan lewat IRETQ),
    ; baru pindah stack & lompat — supaya rsp benar-benar berpindah ke
    ; alamat yang di-prime (frame->rsp), bukan "kebetulan mendarat" di
    ; tengah frame lama.
    mov rax, [rsp]        ; rip
    mov rcx, [rsp + 16]   ; rflags
    mov rdx, [rsp + 24]   ; rsp tujuan (frame->rsp)
    mov rsp, rdx
    push rcx
    popfq                 ; pulihkan RFLAGS di stack yang BARU
    jmp rax

; Menandai stack sebagai non-executable (menghilangkan peringatan linker
; "missing .note.GNU-stack section implies executable stack").
section .note.GNU-stack noalloc noexec nowrite progbits
