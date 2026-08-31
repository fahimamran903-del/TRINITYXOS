#ifndef TRINITYX_MOUSE_H
#define TRINITYX_MOUSE_H
#include <stdint.h>
#include <stdbool.h>

typedef void (*mouse_event_handler_t)(int dx, int dy, uint8_t buttons);
void mouse_init(void);
void mouse_set_event_handler(mouse_event_handler_t handler);
#endif
