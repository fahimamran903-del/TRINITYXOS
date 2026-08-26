#ifndef TRINITY_INIT_H
#define TRINITY_INIT_H

/*
 * G.5: trinity-init — PID 1, entry point untuk init system TRINITY-X.
 * Dipanggil dari kernel_main() setelah scheduler dan idle task siap.
 */
void create_trinity_init(void);

#endif
