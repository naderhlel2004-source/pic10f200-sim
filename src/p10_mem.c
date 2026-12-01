/* p10_mem.c - memoire de donnees : adressage direct et indirect (F07),
 * registres speciaux INDF, TMR0, PCL, STATUS, FSR, OSCCAL, GPIO. */
#include "p10_internal.h"

uint8_t p10_mem_read(p10sim_t *s, uint8_t addr)
{
    addr &= 0x1Fu;

    if (addr == 0x00u) {                         /* INDF : on suit FSR */
        uint8_t target = (uint8_t)(s->fsr & 0x1Fu);
        if (target == 0x00u) {
            return 0x00u;                        /* FSR = 0 : INDF lit 00h */
        }
        addr = target;
    }
    switch (addr) {
    case 0x01: return s->tmr0;
    case 0x02: return (uint8_t)(s->pc & 0xFFu);  /* PCL (PC deja incremente) */
    case 0x03: return s->status;
    case 0x04: return (uint8_t)(s->fsr | 0xE0u); /* bits 7:5 lus a 1 */
    case 0x05: return s->osccal;
    case 0x06: return (uint8_t)(p10_pin_levels(s) & 0x0Fu); /* bits 7:4 a 0 */
    default:
        if (addr >= 0x10u) {
            return s->ram[addr - 0x10u];
        }
        p10_event(s, P10_EV_E03);                /* 07h-0Fh : non implemente */
        return 0x00u;
    }
}

void p10_mem_write(p10sim_t *s, uint8_t addr, uint8_t value)
{
    addr &= 0x1Fu;

    if (addr == 0x00u) {                         /* INDF : on suit FSR */
        uint8_t target = (uint8_t)(s->fsr & 0x1Fu);
        if (target == 0x00u) {
            p10_event(s, P10_EV_E05);            /* ecriture sans effet */
            return;
        }
        addr = target;
    }
    switch (addr) {
    case 0x01:
        s->tmr0 = value;
        s->tmr0_written = 1;                     /* inhibition 2 cycles */
        if (!(s->option & OPT_PSA)) {
            s->presc = 0;                        /* RAZ du prediviseur */
        }
        break;
    case 0x02:                                   /* ecriture de PCL = saut */
        s->pc_written = 1;
        s->pc_target = value;                    /* PC<8> force a 0 */
        break;
    case 0x03: {
        uint8_t ro = (uint8_t)(ST_TO | ST_PD);
        if (((value ^ s->status) & 0x18u) != 0u) {
            p10_event(s, P10_EV_E07);            /* TO, PD non modifiables */
        }
        s->status = (uint8_t)((s->status & 0x78u) | (value & 0x87u));
        (void)ro;
        break;
    }
    case 0x04:
        s->fsr = (uint8_t)(0xE0u | (value & 0x1Fu));
        break;
    case 0x05:
        s->osccal = (uint8_t)(value & 0xFEu);
        break;
    case 0x06: {
        unsigned gp3_now = (unsigned)((p10_pin_levels(s) >> 3) & 1u);
        if ((unsigned)((value >> 3) & 1u) != gp3_now) {
            p10_event(s, P10_EV_E06);            /* GP3 = entree seule */
        }
        s->gpio_latch = (uint8_t)(value & 0x07u);
        break;
    }
    default:
        if (addr >= 0x10u) {
            s->ram[addr - 0x10u] = value;
        } else {
            p10_event(s, P10_EV_E03);            /* ecriture sans effet */
        }
        break;
    }
}
