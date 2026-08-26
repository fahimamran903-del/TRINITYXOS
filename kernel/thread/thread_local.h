#ifndef TRINITYX_THREAD_LOCAL_H
#define TRINITYX_THREAD_LOCAL_H

/* TLS sederhana: satu slot pointer per thread/proses (pcb_t->tls_data).
 * Cukup buat kebutuhan kernel sekarang (bukan implementasi TLS ABI
 * lengkap gaya __thread compiler, itu butuh FS-base segmen + linker
 * section .tdata/.tbss yang belum ada). */
void  tls_set(void *data);
void *tls_get(void);

#endif
