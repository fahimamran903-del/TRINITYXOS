/*
 * GDT permanen milik kernel sendiri (bootloader hanya kasih GDT sementara).
 * Berisi: null, kernel code/data, user code/data (ring3), TSS.
 * TSS.RSP0 dipakai CPU otomatis saat interrupt/syscall menyela ring3 ->
 * pindah ke stack kernel yang aman (Ring3 wajib punya ini).
 *
 * B7 FIX: TSS sekarang juga punya IST (Interrupt Stack Table) entry
 * untuk exception fatal. Lihat kernel/arch/idt.c catatan B7.
 */
#include "../include/gdt.h"
#include <stddef.h>

typedef struct { uint16_t limit_lo, base_lo; uint8_t base_mid, access, gran, base_hi; } __attribute__((packed)) gdt_entry_t;
typedef struct { uint32_t reserved0; uint64_t rsp0, rsp1, rsp2; uint64_t reserved1;
    uint64_t ist[7]; uint64_t reserved2; uint16_t reserved3; uint16_t iomap_base; } __attribute__((packed)) tss_t;
typedef struct { uint16_t limit; uint64_t base; } __attribute__((packed)) gdtr_t;

static gdt_entry_t g_gdt[7]; /* null,kcode,kdata,ucode,udata,tss_lo,tss_hi */
static gdtr_t g_gdtr;
static tss_t g_tss;

/* B7: IST stack arrays. Masing-masing 16KB, aligned 16-byte.
 *
 * Index TSS.ist[] (IDT gate IST field adalah 1-based — gate IST=n
 * memakai TSS.ist[n]):
 *   ist[0] -> IST1 -> #DF (Double Fault)
 *   ist[1] -> IST2 -> NMI
 *   ist[2] -> IST3 -> #MC (Machine Check)
 *   ist[3] -> IST4 -> #SS (Stack-Segment Fault)
 *   ist[4] -> IST5 -> #NP (Segment Not Present)
 *
 * IST stacks TIDAK perlu diinisialisasi (kernel mode tidak pernah baca dari
 * stack kecuali saat push). Yang penting alamatnya valid di memori fisik
 * dan tidak dipakai halaman lain.
 */
#define IST_STACK_SIZE 16384  /* 16KB per IST slot */
static uint8_t g_ist_stack_df [IST_STACK_SIZE] __attribute__((aligned(16)));
static uint8_t g_ist_stack_nmi[IST_STACK_SIZE] __attribute__((aligned(16)));
static uint8_t g_ist_stack_mc [IST_STACK_SIZE] __attribute__((aligned(16)));
static uint8_t g_ist_stack_ss [IST_STACK_SIZE] __attribute__((aligned(16)));
static uint8_t g_ist_stack_np [IST_STACK_SIZE] __attribute__((aligned(16)));

extern void gdt_flush(uint64_t gdtr_addr);
extern void tss_flush(void);

static void set_entry(int i, uint32_t base, uint32_t limit, uint8_t access, uint8_t gran) {
    g_gdt[i].limit_lo = limit & 0xFFFF;
    g_gdt[i].base_lo = base & 0xFFFF;
    g_gdt[i].base_mid = (base >> 16) & 0xFF;
    g_gdt[i].access = access;
    g_gdt[i].gran = ((limit >> 16) & 0x0F) | (gran & 0xF0);
    g_gdt[i].base_hi = (base >> 24) & 0xFF;
}

void gdt_init(void) {
    set_entry(0, 0, 0, 0, 0);
    set_entry(1, 0, 0xFFFFF, 0x9A, 0xA0); /* kernel code, 64-bit */
    set_entry(2, 0, 0xFFFFF, 0x92, 0xA0); /* kernel data */
    set_entry(3, 0, 0xFFFFF, 0xFA, 0xA0); /* user code, DPL=3 */
    set_entry(4, 0, 0xFFFFF, 0xF2, 0xA0); /* user data, DPL=3 */

    for (size_t i = 0; i < sizeof(g_tss); i++) ((uint8_t*)&g_tss)[i] = 0;
    g_tss.iomap_base = sizeof(g_tss);

    /* B7 FIX: pasang IST stack tops ke TSS.ist[1..5] (TIDAK ist[0..4]).
     *
     * Field IST pada gate IDT adalah 1-based: IDT gate dengan IST=n akan
     * memakai TSS.ist[n]. Jadi:
     *   gate #DF(IST1) -> TSS.ist[1]  gate NMI(IST2) -> TSS.ist[2]
     *   gate #MC(IST3) -> TSS.ist[3]  gate #SS(IST4) -> TSS.ist[4]
     *   gate #NP(IST5) -> TSS.ist[5]
     *
     * Sebelumnya stack disimpan di ist[0..4] — ist[0] TIDAK PERNAH dipakai
     * CPU (IST=0 artinya "pakai RSP saat ini"), sementara #NP (IST5)
     * membaca ist[5] yang bernilai 0 -> RSP=0 -> #NP menjadi triple fault
     * alih-alih diagnostic dump. Ini persis kasus yang IST dibuat untuk
     * menanganinya, jadi salah-mapping ini adalah bug P0.
     *
     * Pakai TOP stack (bukan base) karena stack x86_64 grow downward:
     * RSP awal = alamat tertinggi dari buffer. */
    g_tss.ist[0] = (uint64_t)g_ist_stack_df  + IST_STACK_SIZE;
    g_tss.ist[1] = (uint64_t)g_ist_stack_nmi + IST_STACK_SIZE;
    g_tss.ist[2] = (uint64_t)g_ist_stack_mc  + IST_STACK_SIZE;
    g_tss.ist[3] = (uint64_t)g_ist_stack_ss  + IST_STACK_SIZE;
    g_tss.ist[4] = (uint64_t)g_ist_stack_np  + IST_STACK_SIZE;
    /* ist[5] dan ist[6] tidak dipakai. IST=0 berarti pakai RSP saat ini. */

    uint64_t tss_base = (uint64_t)&g_tss;
    uint32_t tss_limit = sizeof(g_tss) - 1;
    /* TSS descriptor 16 byte: entry 5 (lo) + entry 6 dipakai sbg base_hi 32-bit atas */
    set_entry(5, (uint32_t)tss_base, tss_limit, 0x89, 0x00);
    uint32_t *tss_hi = (uint32_t*)&g_gdt[6];
    tss_hi[0] = (uint32_t)(tss_base >> 32);
    tss_hi[1] = 0;

    g_gdtr.limit = sizeof(g_gdt) - 1;
    g_gdtr.base = (uint64_t)&g_gdt;
    gdt_flush((uint64_t)&g_gdtr);
    tss_flush();
}

void tss_set_rsp0(uint64_t rsp0) { g_tss.rsp0 = rsp0; }
