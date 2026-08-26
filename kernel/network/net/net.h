#ifndef TRINITYX_NET_H
#define TRINITYX_NET_H
#include <stdint.h>
#include <stdbool.h>

bool net_init(void); // deteksi NIC (rtl8139) + set IP statis
void net_poll(void);  // panggil tiap idle loop, cek paket masuk & bales ARP/ICMP

void net_send_arp_request(uint32_t target_ip);
void net_send_ping(uint32_t dst_ip);

uint32_t net_ip(const uint8_t a, const uint8_t b, const uint8_t c, const uint8_t d);
void net_print_status(void);

#endif
