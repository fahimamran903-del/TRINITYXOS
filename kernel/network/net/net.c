/* Ethernet -> ARP -> IPv4 -> ICMP. Sengaja bertahap gini, belum UDP/TCP
 * (itu langkah berikutnya kalo mau lanjut). Semua multi-byte field jaringan
 * itu big-endian (network byte order), jadi ada helper htons/htonl manual
 * (freestanding, gak ada <arpa/inet.h>). */
#include "net.h"
#include "../rtl8139/rtl8139.h"
#include "../../include/serial.h"
#include "../../include/string.h"

static uint8_t g_mac[6];
static uint32_t g_my_ip;
static bool g_ready = false;

static uint32_t g_arp_cache_ip;
static uint8_t g_arp_cache_mac[6];
static bool g_arp_cache_valid = false;

static inline uint16_t htons(uint16_t v) { return (uint16_t)((v << 8) | (v >> 8)); }
static inline uint32_t htonl(uint32_t v) {
    return ((v & 0xFF) << 24) | ((v & 0xFF00) << 8) | ((v >> 8) & 0xFF00) | ((v >> 24) & 0xFF);
}

uint32_t net_ip(const uint8_t a, const uint8_t b, const uint8_t c, const uint8_t d) {
    return ((uint32_t)a << 24) | ((uint32_t)b << 16) | ((uint32_t)c << 8) | d;
}

#pragma pack(push, 1)
typedef struct {
    uint8_t dst[6], src[6];
    uint16_t ethertype;
} eth_header_t;

typedef struct {
    uint16_t htype, ptype;
    uint8_t hlen, plen;
    uint16_t oper;
    uint8_t sha[6]; uint32_t spa;
    uint8_t tha[6]; uint32_t tpa;
} arp_packet_t;

typedef struct {
    uint8_t ver_ihl, tos;
    uint16_t total_len, id, flags_frag;
    uint8_t ttl, protocol;
    uint16_t checksum;
    uint32_t src_ip, dst_ip;
} ip_header_t;

typedef struct {
    uint8_t type, code;
    uint16_t checksum;
    uint16_t id, seq;
} icmp_header_t;
#pragma pack(pop)

static uint16_t net_checksum(const void *data, uint32_t len) {
    const uint8_t *p = (const uint8_t*)data;
    uint32_t sum = 0;
    while (len >= 2) { sum += ((uint16_t)p[0] << 8) | p[1]; p += 2; len -= 2; }
    if (len) sum += (uint16_t)p[0] << 8;
    while (sum >> 16) sum = (sum & 0xFFFFU) + (sum >> 16);
    return (uint16_t)~sum;
}

static void eth_send(const uint8_t dst_mac[6], uint16_t ethertype, const void *payload, uint16_t len) {
    static uint8_t frame[1514];
    eth_header_t *eh = (eth_header_t*)frame;
    memcpy(eh->dst, dst_mac, 6);
    memcpy(eh->src, g_mac, 6);
    eh->ethertype = htons(ethertype);
    memcpy(frame + sizeof(eth_header_t), payload, len);
    rtl8139_send(frame, (uint16_t)(sizeof(eth_header_t) + len));
}

void net_send_arp_request(uint32_t target_ip) {
    static const uint8_t bcast[6] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
    arp_packet_t arp;
    arp.htype = htons(1); arp.ptype = htons(0x0800);
    arp.hlen = 6; arp.plen = 4; arp.oper = htons(1); // request
    memcpy(arp.sha, g_mac, 6);
    arp.spa = htonl(g_my_ip);
    memset(arp.tha, 0, 6);
    arp.tpa = htonl(target_ip);
    eth_send(bcast, 0x0806, &arp, sizeof(arp));
    serial_puts("[net] ARP request terkirim\n");
}

static void handle_arp(const uint8_t *payload, uint16_t len) {
    if (len < sizeof(arp_packet_t)) return;
    const arp_packet_t *arp = (const arp_packet_t*)payload;

    if (htons(arp->oper) == 2) { // reply
        g_arp_cache_ip = htonl(arp->spa);
        memcpy(g_arp_cache_mac, arp->sha, 6);
        g_arp_cache_valid = true;
        serial_puts("[net] ARP reply diterima, MAC dicatat\n");
        return;
    }

    if (htons(arp->oper) == 1 && htonl(arp->tpa) == g_my_ip) { // request buat kita
        arp_packet_t reply;
        reply.htype = htons(1); reply.ptype = htons(0x0800);
        reply.hlen = 6; reply.plen = 4; reply.oper = htons(2);
        memcpy(reply.sha, g_mac, 6);
        reply.spa = htonl(g_my_ip);
        memcpy(reply.tha, arp->sha, 6);
        reply.tpa = arp->spa;
        eth_send(arp->sha, 0x0806, &reply, sizeof(reply));
        serial_puts("[net] ARP request masuk, dibalas\n");
    }
}

static void handle_icmp(const ip_header_t *ip, const uint8_t *payload, uint16_t len, const uint8_t src_mac[6]) {
    if (len < sizeof(icmp_header_t)) return;
    const icmp_header_t *icmp = (const icmp_header_t*)payload;
    if (icmp->type != 8) return; // cuma jawab echo request

    static uint8_t buf[1500];
    memcpy(buf, payload, len);
    icmp_header_t *reply = (icmp_header_t*)buf;
    reply->type = 0; // echo reply
    reply->checksum = 0;
    reply->checksum = htons(net_checksum(buf, len));

    ip_header_t iphdr;
    iphdr.ver_ihl = 0x45; iphdr.tos = 0;
    iphdr.total_len = htons((uint16_t)(sizeof(ip_header_t) + len));
    iphdr.id = 0; iphdr.flags_frag = 0;
    iphdr.ttl = 64; iphdr.protocol = 1; // ICMP
    iphdr.checksum = 0;
    iphdr.src_ip = htonl(g_my_ip);
    iphdr.dst_ip = ip->src_ip;
    iphdr.checksum = htons(net_checksum(&iphdr, sizeof(iphdr)));

    static uint8_t ip_packet[1500];
    memcpy(ip_packet, &iphdr, sizeof(iphdr));
    memcpy(ip_packet + sizeof(iphdr), buf, len);
    eth_send(src_mac, 0x0800, ip_packet, (uint16_t)(sizeof(iphdr) + len));
    serial_puts("[net] ICMP echo request dibales (ping)\n");
}

void net_send_ping(uint32_t dst_ip) {
    icmp_header_t icmp;
    icmp.type = 8; icmp.code = 0; icmp.checksum = 0; icmp.id = htons(1); icmp.seq = htons(1);
    icmp.checksum = htons(net_checksum(&icmp, sizeof(icmp)));

    ip_header_t ip;
    ip.ver_ihl = 0x45; ip.tos = 0;
    ip.total_len = htons((uint16_t)(sizeof(ip) + sizeof(icmp)));
    ip.id = 0; ip.flags_frag = 0; ip.ttl = 64; ip.protocol = 1; ip.checksum = 0;
    ip.src_ip = htonl(g_my_ip); ip.dst_ip = htonl(dst_ip);
    ip.checksum = htons(net_checksum(&ip, sizeof(ip)));

    static uint8_t packet[128];
    memcpy(packet, &ip, sizeof(ip));
    memcpy(packet + sizeof(ip), &icmp, sizeof(icmp));

    static const uint8_t bcast[6] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF}; // gak ada ARP cache -> broadcast (buat testing/verifikasi tetap valid diliat di pcap)
    eth_send(g_arp_cache_valid ? g_arp_cache_mac : bcast, 0x0800, packet, (uint16_t)(sizeof(ip) + sizeof(icmp)));
    serial_puts("[net] ICMP echo request terkirim\n");
}

void net_poll(void) {
    if (!g_ready) return;
    static uint8_t buf[1600];
    int len = rtl8139_poll_recv(buf, sizeof(buf));
    if (len <= 0) return;
    if ((uint32_t)len < sizeof(eth_header_t)) return;

    eth_header_t *eh = (eth_header_t*)buf;
    uint16_t ethertype = htons(eh->ethertype);
    uint8_t *payload = buf + sizeof(eth_header_t);
    uint16_t plen = (uint16_t)(len - sizeof(eth_header_t));

    if (ethertype == 0x0806) {
        handle_arp(payload, plen);
    } else if (ethertype == 0x0800) {
        if (plen < sizeof(ip_header_t)) return;
        ip_header_t *ip = (ip_header_t*)payload;
        uint8_t ihl = (uint8_t)(ip->ver_ihl & 0x0F);
        if ((ip->ver_ihl >> 4) != 4 || ihl < 5) return;
        uint16_t ip_hlen = (uint16_t)ihl * 4U;
        uint16_t total_len = htons(ip->total_len);
        if (total_len < ip_hlen || total_len > plen) return;
        if (net_checksum(ip, ip_hlen) != 0) return;
        if (ip->dst_ip != htonl(g_my_ip)) return;
        if (ip->protocol == 1) { // ICMP
            handle_icmp(ip, payload + ip_hlen, (uint16_t)(total_len - ip_hlen), eh->src);
        }
    }
}

bool net_init(void) {
    if (!rtl8139_init()) return false;
    rtl8139_get_mac(g_mac);
    g_my_ip = net_ip(10, 0, 2, 15); // IP guest default QEMU slirp/user networking
    g_ready = true;
    serial_puts("[net] siap, IP statis 10.0.2.15\n");
    return true;
}

void net_print_status(void) {
    serial_puts("[net] present="); serial_put_uint64(rtl8139_present());
    serial_puts(" mac="); 
    for (int i = 0; i < 6; i++) { serial_put_uint64(g_mac[i]); if (i<5) serial_puts(":"); }
    serial_puts("\n");
}
