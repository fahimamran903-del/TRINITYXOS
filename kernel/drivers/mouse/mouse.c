#include "mouse.h"
#include "../../include/irq.h"
#include "../../include/pic.h"
#include <stdint.h>

#define PS2_STATUS 0x64
#define PS2_DATA   0x60
static mouse_event_handler_t g_handler = 0;
static uint8_t g_packet[3];
static uint8_t g_index = 0;
static uint8_t g_buttons = 0;

static inline uint8_t inb(uint16_t p){uint8_t v; __asm__ __volatile__("inb %1,%0":"=a"(v):"Nd"(p)); return v;}
static inline void outb(uint16_t p,uint8_t v){__asm__ __volatile__("outb %0,%1"::"a"(v),"Nd"(p));}
static int wait_ibf_clear(void){for(volatile uint32_t i=0;i<100000;i++) if(!(inb(PS2_STATUS)&2)) return 1; return 0;}
static int wait_obf_set(void){for(volatile uint32_t i=0;i<100000;i++) if(inb(PS2_STATUS)&1) return 1; return 0;}
static void cmd(uint8_t c){ if(wait_ibf_clear()) outb(PS2_STATUS,c); }
static void send_mouse(uint8_t c){ if(wait_ibf_clear()){outb(PS2_STATUS,0xD4); if(wait_ibf_clear()) outb(PS2_DATA,c);} }

static void mouse_irq_handler(void){
    uint8_t b=inb(PS2_DATA);
    if(g_index==0 && !(b&0x08)) return;
    g_packet[g_index++]=b;
    if(g_index<3) return;
    g_index=0;
    if(g_packet[0]&0xC0) return;
    int dx=(int8_t)g_packet[1];
    int dy=-(int8_t)g_packet[2];
    g_buttons=(uint8_t)(g_packet[0]&7);
    if(g_handler) g_handler(dx,dy,g_buttons);
}

void mouse_set_event_handler(mouse_event_handler_t handler){g_handler=handler;}
void mouse_init(void){
    g_index=0; g_buttons=0;
    /* Drain stale controller output. */
    while(inb(PS2_STATUS)&1) (void)inb(PS2_DATA);
    cmd(0xA8); /* enable auxiliary device */
    cmd(0x20); uint8_t cfg=0; if(wait_obf_set()) cfg=inb(PS2_DATA);
    cfg=(uint8_t)(cfg|0x02); /* IRQ12 */
    cfg=(uint8_t)(cfg&~0x20); /* enable mouse clock */
    cmd(0x60); if(wait_ibf_clear()) outb(PS2_DATA,cfg);
    send_mouse(0xF6); if(wait_obf_set()) (void)inb(PS2_DATA);
    send_mouse(0xF4); if(wait_obf_set()) (void)inb(PS2_DATA);
    irq_register_handler(12,mouse_irq_handler);
    /* IRQ12 lives on the slave PIC; IRQ2 is the master cascade and must
     * also be unmasked or the slave interrupt can never reach the CPU. */
    pic_unmask_irq(2);
    pic_unmask_irq(12);
}
