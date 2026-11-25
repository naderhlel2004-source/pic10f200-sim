#include "p10_internal.h"

uint8_t p10_mem_read(const p10sim_t *s, uint8_t addr)
{
    addr &= 0x1F;                           /* adresse sur 5 bits */

    if (addr == 0x00) {                     /* INDF : on suit FSR */
        uint8_t target = s->fsr & 0x1F;
        if (target == 0x00) {
            return 0x00;                    /* FSR = 0 : INDF lit 0 */
        }
        return p10_mem_read(s, target);
    }
    switch (addr) {
    case 0x01: return s->tmr0;
    case 0x02: return (uint8_t)(s->pc & 0xFF);      /* PCL = octet bas du PC */
    case 0x03: return s->status;
    case 0x04: return (uint8_t)(s->fsr | 0xE0);     /* bits 7:5 lus a 1 */
    case 0x05: return s->osccal;
    case 0x06: {                                    /* GPIO */
        uint8_t in  = (uint8_t)(s->gpio_pins & s->tris);
        uint8_t out = (uint8_t)(s->gpio_latch & (uint8_t)~s->tris);
        return (uint8_t)((in | out) & 0x0F);        /* bits 7:4 lus a 0 */
    }
    default:
        if (addr >= 0x10) {
            return s->ram[addr - 0x10];
        }
        return 0x00;                                /* 07h a 0Fh : non implementes */
    }
}

p10_status_t p10_mem_write(p10sim_t *s, uint8_t addr, uint8_t value)
{
    addr &= 0x1F;

    if (addr == 0x00) {                     /* INDF : on suit FSR */
        uint8_t target = s->fsr & 0x1F;
        if (target == 0x00) {
            return P10_OK;                  /* FSR = 0 : ecriture sans effet */
        }
        return p10_mem_write(s, target, value);
    }
    switch (addr) {
    case 0x01: s->tmr0 = value; break;
    case 0x02: return P10_ERR_STATE;        /* ecrire PCL = saut : pas encore gere */
    case 0x03: s->status = (uint8_t)((s->status & 0x78) | (value & 0x87)); break;
    case 0x04: s->fsr = (uint8_t)(0xE0 | (value & 0x1F)); break;
    case 0x05: s->osccal = (uint8_t)(value & 0xFE); break;
    case 0x06: s->gpio_latch = (uint8_t)(value & 0x07); break;
    default:
        if (addr >= 0x10) {
            s->ram[addr - 0x10] = value;
        }                                   /* 07h a 0Fh : sans effet */
        break;
    }
    return P10_OK;
}