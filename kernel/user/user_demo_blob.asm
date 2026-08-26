; Program demo Ring3: panggil SYS_WRITE lalu SYS_EXIT lewat int 0x80.
; Hanya pakai immediate absolut (bukan rip-relative) supaya BYTE-nya tetap
; benar walau di-copy ke alamat manapun saat runtime (lihat kernel_main.c /
; process.c: g_user_demo_start..end di-memcpy ke halaman user yang dipetakan
; persis di alamat yang dipakai instruksi mov rdi,0x401000 di bawah).
global g_user_demo_start
global g_user_demo_end
global g_user_demo_msg
global g_user_demo_msg_len

section .rodata
g_user_demo_start:
    mov rax, 2          ; SYS_WRITE
    mov rdi, 0x8000001000   ; alamat pesan (halaman data user)
    mov rsi, 20         ; panjang pesan
    int 0x80
    mov rax, 1          ; SYS_EXIT
    mov rdi, 0
    int 0x80
.hang:
    jmp .hang
g_user_demo_end:

g_user_demo_msg: db "Hello from Ring3!", 10, 0
g_user_demo_msg_len: dq 19

section .note.GNU-stack noalloc noexec nowrite progbits
