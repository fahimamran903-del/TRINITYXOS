#ifndef TRINITYX_RTL8139_H
#define TRINITYX_RTL8139_H
#include <stdint.h>
#include <stdbool.h>

bool rtl8139_init(void);
void rtl8139_get_mac(uint8_t mac[6]);
int  rtl8139_send(const uint8_t *data, uint16_t len);
/* Polling: return panjang paket kalo ada yang diterima (disalin ke buf),
 * 0 kalo gak ada. */
int  rtl8139_poll_recv(uint8_t *buf, uint16_t max_len);
bool rtl8139_present(void);

#endif
