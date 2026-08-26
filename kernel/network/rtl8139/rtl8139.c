/* Driver RTL8139, mode PIO/polling (bukan interrupt-driven, biar simpel).
 * NIC ini dipilih karena register-nya paling gampang & QEMU dukung native. */
#include "rtl8139.h"
#include "../../drivers/pci/pci.h"
#include "../../include/memory.h"
#include "../../include/serial.h"
#include "../../include/string.h"

#define RTL_VENDOR 0x10EC
#define RTL_DEVICE 0x8139

#define REG_MAC0     0x00
#define REG_TSD0     0x10
#define REG_TSAD0    0x20
#define REG_RBSTART  0x30
#define REG_CMD      0x37
#define REG_CAPR     0x38
#define REG_IMR      0x3C
#define REG_ISR      0x3E
#define REG_RCR      0x44
#define REG_CONFIG1  0x52

#define RX_BUF_SIZE (8192 + 16 + 1500)

static uint16_t g_io_base = 0;
static uint8_t *g_rx_buf = NULL;
static uint16_t g_rx_offset = 0;
static uint8_t g_tx_slot = 0;
static uint8_t g_mac[6];
static bool g_present = false;
static uint8_t *g_tx_buf[4];

static inline void outb(uint16_t p, uint8_t v) { __asm__ __volatile__("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline void outw(uint16_t p, uint16_t v) { __asm__ __volatile__("outw %0,%1"::"a"(v),"Nd"(p)); }
static inline void outl(uint16_t p, uint32_t v) { __asm__ __volatile__("outl %0,%1"::"a"(v),"Nd"(p)); }
static inline uint8_t inb(uint16_t p) { uint8_t r; __asm__ __volatile__("inb %1,%0":"=a"(r):"Nd"(p)); return r; }
static inline uint32_t inl(uint16_t p) { uint32_t r; __asm__ __volatile__("inl %1,%0":"=a"(r):"Nd"(p)); return r; }

bool rtl8139_present(void) { return g_present; }

bool rtl8139_init(void) {
    pci_device_t *dev = NULL;
    for (int i = 0; i < pci_device_count(); i++) {
        pci_device_t *d = pci_get_device(i);
        if (d->vendor_id == RTL_VENDOR && d->device_id == RTL_DEVICE) { dev = d; break; }
    }
    if (!dev) { serial_puts("[rtl8139] kartu jaringan gak ketemu di PCI\n"); return false; }

    g_io_base = (uint16_t)(dev->bar[0] & ~0x3); // BAR0 bit0=1 nandain I/O space
    serial_puts("[rtl8139] ketemu, io_base="); serial_put_uint64(g_io_base); serial_puts("\n");

    outb((uint16_t)(g_io_base + REG_CONFIG1), 0x00); // power on

    outb((uint16_t)(g_io_base + REG_CMD), 0x10); // reset
    int timeout = 1000000;
    while ((inb((uint16_t)(g_io_base + REG_CMD)) & 0x10) && timeout--) { }

    g_rx_buf = (uint8_t*)pfa_alloc_pages((RX_BUF_SIZE + PAGE_SIZE - 1) / PAGE_SIZE);
    if (!g_rx_buf) { serial_puts("[rtl8139] gagal alokasi rx buffer\n"); return false; }
    memset(g_rx_buf, 0, RX_BUF_SIZE);

    outl((uint16_t)(g_io_base + REG_RBSTART), (uint32_t)(uint64_t)g_rx_buf);

    outb((uint16_t)(g_io_base + REG_IMR), 0x05); // ROK|TOK

    outl((uint16_t)(g_io_base + REG_RCR), 0x0F | (1 << 7)); // accept semua + WRAP

    outb((uint16_t)(g_io_base + REG_CMD), 0x0C); // RE|TE nyala

    for (int i = 0; i < 6; i++) g_mac[i] = inb((uint16_t)(g_io_base + REG_MAC0 + i));

    serial_puts("[rtl8139] MAC=");
    for (int i = 0; i < 6; i++) { serial_put_uint64(g_mac[i]); if (i < 5) serial_puts(":"); }
    serial_puts("\n");

    g_rx_offset = 0;
    g_tx_slot = 0;
    for (int i = 0; i < 4; i++) {
        g_tx_buf[i] = (uint8_t*)pfa_alloc_page();
        if (!g_tx_buf[i]) {
            serial_puts("[rtl8139] gagal alokasi tx buffer\n");
            /* B9 FIX: sebelumnya hanya return false tanpa membebaskan
             * buffer RX dan TX yang sudah berhasil dialokasikan. Kalau
             * init dipanggil ulang (mis. setelah PCI rescan), atau
             * kalau init gagal di tengah, setiap kegagalan bocor ~4KB+
             * halaman RX. Sekarang rollback semua alokasi yang sudah
             * berhasil sebelum return false. */
            for (int j = 0; j < i; j++) {
                if (g_tx_buf[j]) {
                    pfa_free_page(g_tx_buf[j]);
                    g_tx_buf[j] = NULL;
                }
            }
            if (g_rx_buf) {
                pfa_free_pages(g_rx_buf,
                               (RX_BUF_SIZE + PAGE_SIZE - 1) / PAGE_SIZE);
                g_rx_buf = NULL;
            }
            return false;
        }
    }
    g_present = true;
    return true;
}

void rtl8139_get_mac(uint8_t mac[6]) { memcpy(mac, g_mac, 6); }

int rtl8139_send(const uint8_t *data, uint16_t len) {
    if (!g_present) return -1;
    if (len < 60) len = 60; // ethernet minimum frame

    memcpy(g_tx_buf[g_tx_slot], data, len);

    uint16_t tsad = (uint16_t)(g_io_base + REG_TSAD0 + g_tx_slot * 4);
    uint16_t tsd  = (uint16_t)(g_io_base + REG_TSD0  + g_tx_slot * 4);

    outl(tsad, (uint32_t)(uint64_t)g_tx_buf[g_tx_slot]);
    outl(tsd, len); // nulis panjang men-trigger transmisi

    int timeout = 1000000;
    while (!(inl(tsd) & 0x8000) && timeout--) { } // tunggu TOK

    g_tx_slot = (uint8_t)((g_tx_slot + 1) % 4);
    return len;
}

int rtl8139_poll_recv(uint8_t *buf, uint16_t max_len) {
    if (!g_present) return 0;

    uint8_t cmd = inb((uint16_t)(g_io_base + REG_CMD));
    if (cmd & 0x01) return 0; // BUFE = rx buffer empty

    /* B9 FIX: g_rx_buf + g_rx_offset bisa wrap-around RX_BUF_SIZE karena
     * RTL8139 memakai RX buffer melingkar (wrap dijelaskan oleh bit RCR.WRAP).
     * Sebelumnya, kode membaca `header = (uint16_t*)(g_rx_buf + g_rx_offset)`
     * yang TIDAK mempertimbangkan kalau g_rx_offset berada di dekat akhir
     * buffer sehingga header 4-byte terbagi antara akhir dan awal buffer.
     *
     * Sekarang: baca header 4-byte dengan byte-by-byte wrapping, lalu
     * baca data juga dengan wrapping yang benar. */
    uint16_t hdr_off = g_rx_offset;
    uint8_t hdr_bytes[4];
    for (int i = 0; i < 4; i++) {
        hdr_bytes[i] = g_rx_buf[(hdr_off + i) % RX_BUF_SIZE];
    }
    uint16_t status = (uint16_t)((hdr_bytes[1] << 8) | hdr_bytes[0]);
    uint16_t plen   = (uint16_t)((hdr_bytes[3] << 8) | hdr_bytes[2]); // termasuk 4 byte CRC

    if (!(status & 0x01)) return 0; // ROK gak nyala, paket rusak/gak valid

    /* B9 FIX: jaga terhadap plen < 4 (korupsi/CRC corrupted) — sebelumnya
     * `plen - 4` lewat ke uint16_t yang underflow ke ~65531 kalau plen=0,
     * lalu data_len dipotong ke max_len tapi loop baca akan menulis ke buf
     * sepanjang max_len dari posisi RX yang mungkin invalid. */
    if (plen < 4) {
        /* Paket rusak — tolak dan advance offset minimum agar lanjut */
        g_rx_offset = (uint16_t)(((g_rx_offset + 4) + 3) & ~3u);
        if (g_rx_offset >= RX_BUF_SIZE) g_rx_offset -= RX_BUF_SIZE;
        return 0;
    }

    uint16_t data_len = (uint16_t)(plen - 4); // buang CRC
    if (data_len > max_len) data_len = max_len;

    /* B9 FIX: baca data dengan wrapping yang benar. Sebelumnya pakai
     * (data_off + i) % RX_BUF_SIZE — yang BENAR, tapi data_off sendiri
     * belum di-wrap, sehingga g_rx_buf[data_off + i] untuk i besar bisa
     * overflow di luar buffer. Sekarang hitung modulo konsisten. */
    uint16_t data_off = (uint16_t)((hdr_off + 4) % RX_BUF_SIZE);
    for (uint16_t i = 0; i < data_len; i++) {
        buf[i] = g_rx_buf[(data_off + i) % RX_BUF_SIZE];
    }

    /* Advance g_rx_offset ke paket berikutnya (4-byte aligned). */
    uint32_t new_offset = (uint32_t)g_rx_offset + (uint32_t)plen + 4u;
    new_offset = (new_offset + 3u) & ~3u; // align 4
    /* B9 FIX: handling wrap yang benar. Sebelumnya `g_rx_offset -= RX_BUF_SIZE`
     * menggunakan uint16_t yang akan underflow jika new_offset antara
     * RX_BUF_SIZE dan 2*RX_BUF_SIZE. Sekarang pakai uint32_t untuk modulo. */
    new_offset %= RX_BUF_SIZE;
    g_rx_offset = (uint16_t)new_offset;

    /* B9 FIX: CAPR register di RTL8139 pakai offset NEGATIF (buffer offset
     * di-shift ke belakang sebesar 16). Rumus dari datasheet:
     *   CAPR = (g_rx_offset - 16) mod RX_BUF_SIZE
     * Sebelumnya hanya `(uint16_t)(g_rx_offset - 16)` tanpa modulo, yang
     * UNDERFLOW jadi 0xFFF0.. saat g_rx_offset < 16 (mis. awal paket
     * pertama), mengakibatkan hardware membaca dari alamat yang salah. */
    uint32_t capr = ((uint32_t)g_rx_offset + RX_BUF_SIZE - 16u) % RX_BUF_SIZE;
    outw((uint16_t)(g_io_base + REG_CAPR), (uint16_t)capr);

    return data_len;
}
