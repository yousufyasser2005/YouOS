#include <stdint.h>
#include <kernel/pic.h>
#include <kernel/uhci.h>
#include <kernel/arp.h>
#include <kernel/idt.h>
#include <kernel/process.h>

static volatile uint64_t ticks = 0;
static void (*irq_handlers[16])(registers_t*);

extern void irq0(void);  extern void irq1(void);  extern void irq2(void);
extern void irq3(void);  extern void irq4(void);  extern void irq5(void);
extern void irq6(void);  extern void irq7(void);  extern void irq8(void);
extern void irq9(void);  extern void irq10(void); extern void irq11(void);
extern void irq12(void); extern void irq13(void); extern void irq14(void);
extern void irq15(void);

static void (*irq_stubs[])(void) = {
    irq0,  irq1,  irq2,  irq3,
    irq4,  irq5,  irq6,  irq7,
    irq8,  irq9,  irq10, irq11,
    irq12, irq13, irq14, irq15,
};

void irq_common_handler(registers_t* regs)
{
    uint8_t irq = (uint8_t)regs->int_no;

    if (irq == IRQ_TIMER) {
        ticks++;
        pic_eoi(irq);
        extern void ac97_stream_tick(void);
        ac97_stream_tick();                 /* before the scheduler, which may switch away */
        scheduler_tick();
        if(ticks%10==0)uhci_poll();
        if(ticks%20==0)net_poll();
        return;
    }

    if (irq == IRQ_ATA1) {
        /* Disk interrupt: wake whoever sleeps on the transfer, acknowledge the PIC, THEN let the
         * woken process run at once (same order as the timer: EOI before any context switch). */
        extern void ata_irq_handler(void);
        ata_irq_handler();
        pic_eoi(irq);
        sched_resched();
        return;
    }

    if (irq < 16 && irq_handlers[irq])
        irq_handlers[irq](regs);

    pic_eoi(irq);
}

void irq_init(void)
{
    for (int i = 0; i < 16; i++) irq_handlers[i] = 0;

    for (int i = 0; i < 16; i++) {
        uint64_t addr     = (uint64_t)irq_stubs[i];
        idt_entry_t entry;
        entry.offset_low  = addr & 0xFFFF;
        entry.selector    = 0x08;
        entry.ist         = 0;
        entry.type_attr   = 0x8E;
        entry.offset_mid  = (addr >> 16) & 0xFFFF;
        entry.offset_high = (addr >> 32) & 0xFFFFFFFF;
        entry.reserved    = 0;
        extern idt_entry_t idt[];
        idt[32 + i] = entry;
    }

    pic_init();
    pic_mask(IRQ_KEYBOARD);
    pic_mask(IRQ_CASCADE);
    pic_mask(IRQ_COM2);
    pic_mask(IRQ_COM1);
    pic_mask(IRQ_LPT2);
    pic_mask(IRQ_FLOPPY);
    pic_mask(IRQ_LPT1);
    pic_mask(IRQ_RTC);
    pic_mask(9); pic_mask(10); pic_mask(11);
    pic_mask(IRQ_MOUSE);
    pic_mask(IRQ_FPU);
    pic_mask(IRQ_ATA1);
    pic_mask(IRQ_ATA2);
}

void irq_set_handler(uint8_t irq, void (*handler)(registers_t*))
{
    if (irq < 16) irq_handlers[irq] = handler;
}

uint64_t irq_get_ticks(void) { return ticks; }
