/* p10_exec.c - decodage et execution des 33 instructions du PIC10F200
 * (DS40001239F table 10-2), comptage des cycles, p10_step et p10_run. */
#include "p10_internal.h"

#define CALIB_RESET_VECTOR 0xFFu

/* ------------------------------------------------------------------ */
/* Indicateurs                                                         */
/* ------------------------------------------------------------------ */
static void set_flag(p10sim_t *s, unsigned mask, int on)
{
    if (on) {
        s->status = (uint8_t)(s->status | mask);
    } else {
        s->status = (uint8_t)(s->status & ~mask);
    }
}

/* ------------------------------------------------------------------ */
/* Pile a 2 niveaux : stack[0] = sommet (STACK1)                       */
/* ------------------------------------------------------------------ */
static void stack_push(p10sim_t *s, uint16_t addr)
{
    if (s->stack_count >= P10_STACK_DEPTH) {
        p10_event(s, P10_EV_E01);                /* la plus ancienne est perdue */
    }
    s->stack[1] = s->stack[0];
    s->stack[0] = addr;
    if (s->stack_count < P10_STACK_DEPTH) {
        s->stack_count++;
    }
}

static uint16_t stack_pop(p10sim_t *s)
{
    uint16_t top = s->stack[0];
    if (s->stack_count == 0u) {
        p10_event(s, P10_EV_E02);                /* pile vide */
    } else {
        s->stack_count--;
    }
    s->stack[0] = s->stack[1];
    return top;
}

/* ------------------------------------------------------------------ */
/* Ecriture du resultat (W ou f)                                       */
/* ------------------------------------------------------------------ */
static void put(p10sim_t *s, unsigned d, uint8_t f, uint8_t v)
{
    if (d) {
        p10_mem_write(s, f, v);
    } else {
        s->w = v;
    }
}

/* Execute exactement une instruction. Met a jour PC, W, f, indicateurs,
 * pile, s->cycles (+ tick des temporisateurs et du WDT, trace). */
void p10_exec_one(p10sim_t *s)
{
    uint16_t word;
    unsigned cyc = 1u;
    unsigned skip = 0u;
    int wdt_overflow;
    uint8_t f, a;
    unsigned d, b;

    if (s->pc > 0xFFu) {                         /* repli au-dela de 256 mots */
        p10_event(s, P10_EV_E04);
        s->pc = (uint16_t)(s->pc & 0xFFu);
    }
    s->cur_pc = s->pc;
    word = (uint16_t)(s->rom[s->pc & 0xFFu] & 0x0FFFu);
    s->pc = (uint16_t)((s->pc + 1u) & 0x1FFu);   /* le PC avance a la lecture */
    s->pc_written = 0;

    f = (uint8_t)(word & 0x1Fu);
    d = (unsigned)((word >> 5) & 1u);
    b = (unsigned)((word >> 5) & 7u);

    if ((word >> 8) >= 4u) {
        switch (word >> 8) {
        case 0x4:                                /* BCF f,b */
            a = p10_mem_read(s, f);
            p10_mem_write(s, f, (uint8_t)(a & ~(1u << b)));
            break;
        case 0x5:                                /* BSF f,b */
            a = p10_mem_read(s, f);
            p10_mem_write(s, f, (uint8_t)(a | (1u << b)));
            break;
        case 0x6:                                /* BTFSC f,b */
            a = p10_mem_read(s, f);
            skip = (((unsigned)a >> b) & 1u) == 0u;
            break;
        case 0x7:                                /* BTFSS f,b */
            a = p10_mem_read(s, f);
            skip = (((unsigned)a >> b) & 1u) != 0u;
            break;
        case 0x8:                                /* RETLW k */
            s->pc = (uint16_t)(stack_pop(s) & 0x1FFu);
            s->w = (uint8_t)(word & 0xFFu);
            cyc = 2u;
            break;
        case 0x9:                                /* CALL k */
            stack_push(s, s->pc);                /* adresse de retour = PC+1 */
            s->pc = (uint16_t)(word & 0xFFu);    /* PC<8> force a 0 */
            cyc = 2u;
            break;
        case 0xA: case 0xB:                      /* GOTO k (9 bits) */
            s->pc = (uint16_t)(word & 0x1FFu);
            cyc = 2u;
            break;
        case 0xC:                                /* MOVLW k */
            s->w = (uint8_t)(word & 0xFFu);
            break;
        case 0xD:                                /* IORLW k */
            s->w = (uint8_t)(s->w | (word & 0xFFu));
            set_flag(s, ST_Z, s->w == 0u);
            break;
        case 0xE:                                /* ANDLW k */
            s->w = (uint8_t)(s->w & (word & 0xFFu));
            set_flag(s, ST_Z, s->w == 0u);
            break;
        default:                                 /* 0xF : XORLW k */
            s->w = (uint8_t)(s->w ^ (word & 0xFFu));
            set_flag(s, ST_Z, s->w == 0u);
            break;
        }
    } else {
        unsigned op6 = (unsigned)(word >> 6);
        unsigned c_old = (s->status & ST_C) ? 1u : 0u;
        uint8_t w_old = s->w;                    /* W avant ecriture du resultat */
        uint8_t res;
        unsigned sum;

        switch (op6) {
        case 0x00:
            if ((word >> 5) == 1u) {             /* MOVWF f */
                p10_mem_write(s, f, s->w);
            } else {
                switch (word) {
                case 0x000: break;               /* NOP */
                case 0x002: s->option = s->w; break;                      /* OPTION */
                case 0x003:                      /* SLEEP */
                    set_flag(s, ST_TO, 1);
                    set_flag(s, ST_PD, 0);
                    s->wdt_count = 0;
                    s->sleeping = 1;
                    s->wake_snapshot = p10_pin_levels(s);
                    break;
                case 0x004:                      /* CLRWDT */
                    s->wdt_count = 0;
                    set_flag(s, ST_TO, 1);
                    set_flag(s, ST_PD, 1);
                    break;
                case 0x006:                      /* TRIS GPIO */
                    s->tris = (uint8_t)((s->w | 0x08u) & 0x0Fu);
                    break;
                default:
                    p10_event(s, P10_EV_E08);    /* mot non defini : NOP */
                    break;
                }
            }
            break;
        case 0x01:
            if ((word >> 5) == 2u && f == 0u) {  /* CLRW */
                s->w = 0;
                set_flag(s, ST_Z, 1);
            } else if ((word >> 5) == 3u) {      /* CLRF f */
                p10_mem_write(s, f, 0);
                set_flag(s, ST_Z, 1);
            } else {
                p10_event(s, P10_EV_E08);
            }
            break;
        case 0x02:                               /* SUBWF f,d : f - W */
            a = p10_mem_read(s, f);
            res = (uint8_t)(a - w_old);
            put(s, d, f, res);
            set_flag(s, ST_C, a >= w_old);       /* C = 1 : pas d'emprunt */
            set_flag(s, ST_DC, (a & 0x0Fu) >= (w_old & 0x0Fu));
            set_flag(s, ST_Z, res == 0u);
            break;
        case 0x03:                               /* DECF f,d */
            res = (uint8_t)(p10_mem_read(s, f) - 1u);
            put(s, d, f, res);
            set_flag(s, ST_Z, res == 0u);
            break;
        case 0x04:                               /* IORWF f,d */
            res = (uint8_t)(p10_mem_read(s, f) | s->w);
            put(s, d, f, res);
            set_flag(s, ST_Z, res == 0u);
            break;
        case 0x05:                               /* ANDWF f,d */
            res = (uint8_t)(p10_mem_read(s, f) & s->w);
            put(s, d, f, res);
            set_flag(s, ST_Z, res == 0u);
            break;
        case 0x06:                               /* XORWF f,d */
            res = (uint8_t)(p10_mem_read(s, f) ^ s->w);
            put(s, d, f, res);
            set_flag(s, ST_Z, res == 0u);
            break;
        case 0x07:                               /* ADDWF f,d */
            a = p10_mem_read(s, f);
            sum = (unsigned)a + w_old;
            res = (uint8_t)sum;
            put(s, d, f, res);
            set_flag(s, ST_C, sum > 0xFFu);
            set_flag(s, ST_DC, ((a & 0x0Fu) + (w_old & 0x0Fu)) > 0x0Fu);
            set_flag(s, ST_Z, res == 0u);
            break;
        case 0x08:                               /* MOVF f,d */
            res = p10_mem_read(s, f);
            put(s, d, f, res);
            set_flag(s, ST_Z, res == 0u);
            break;
        case 0x09:                               /* COMF f,d */
            res = (uint8_t)~p10_mem_read(s, f);
            put(s, d, f, res);
            /* cppcheck-suppress knownConditionTrueFalse ; faux positif (COMF 0xFF donne 0) */
            set_flag(s, ST_Z, res == 0u);
            break;
        case 0x0A:                               /* INCF f,d */
            res = (uint8_t)(p10_mem_read(s, f) + 1u);
            put(s, d, f, res);
            /* cppcheck-suppress knownConditionTrueFalse ; faux positif (INCF 0xFF donne 0) */
            set_flag(s, ST_Z, res == 0u);
            break;
        case 0x0B:                               /* DECFSZ f,d */
            res = (uint8_t)(p10_mem_read(s, f) - 1u);
            put(s, d, f, res);
            skip = (res == 0u);
            break;
        case 0x0C:                               /* RRF f,d */
            a = p10_mem_read(s, f);
            res = (uint8_t)((a >> 1) | (c_old << 7));
            put(s, d, f, res);
            set_flag(s, ST_C, (a & 1u) != 0u);
            break;
        case 0x0D:                               /* RLF f,d */
            a = p10_mem_read(s, f);
            res = (uint8_t)(((unsigned)a << 1) | c_old);
            put(s, d, f, res);
            set_flag(s, ST_C, (a & 0x80u) != 0u);
            break;
        case 0x0E:                               /* SWAPF f,d */
            a = p10_mem_read(s, f);
            res = (uint8_t)((a << 4) | (a >> 4));
            put(s, d, f, res);
            break;
        default:                                 /* 0x0F : INCFSZ f,d */
            res = (uint8_t)(p10_mem_read(s, f) + 1u);
            put(s, d, f, res);
            /* cppcheck-suppress knownConditionTrueFalse ; faux positif (INCFSZ 0xFF donne 0) */
            skip = (res == 0u);
            break;
        }
    }

    if (skip) {                                  /* test vrai : saute l'instruction */
        s->pc = (uint16_t)((s->pc + 1u) & 0x1FFu);
        cyc = 2u;
    }
    if (s->pc_written) {                         /* ecriture de PCL : saut */
        s->pc = (uint16_t)(s->pc_target & 0xFFu);
        s->pc_written = 0;
        cyc = 2u;
    }
    if (s->after_reset) {                        /* fin du vecteur de calibration */
        if (s->cur_pc == CALIB_RESET_VECTOR && s->pc == 0x100u) {
            s->pc = 0;                           /* repli normal, sans evenement */
        }
        s->after_reset = 0;
    }

    s->cycles += cyc;
    if (s->tmr0_written) {                       /* ecriture de TMR0 */
        s->tmr0_written = 0;
        s->tmr0_inhibit = 2;                     /* incrementation inhibee 2 cycles */
    } else {
        p10_tick_tmr0(s, cyc);
    }
    wdt_overflow = s->sleeping ? 0 : p10_tick_wdt(s, cyc);
    (void)p10_log_pins(s, s->cycles);
    if (wdt_overflow) {
        p10_do_reset(s, P10_RESET_WDT);          /* WDT : reset avec TO=0 */
    }
}

/* ------------------------------------------------------------------ */
/* API : execution                                                     */
/* ------------------------------------------------------------------ */
p10_status_t p10_step(p10sim_t *s, uint32_t n_instr, uint64_t *cycles)
{
    uint64_t start;
    uint32_t i;
    if (s == NULL) {
        return P10_ERR_ARG;
    }
    start = s->cycles;
    for (i = 0; i < n_instr; i++) {
        p10_apply_due_stimuli(s);
        if (s->sleeping) {
            (void)p10_sleep_advance(s, 1u);
        } else {
            p10_exec_one(s);
        }
    }
    if (cycles != NULL) {
        *cycles = s->cycles - start;
    }
    return P10_OK;
}

static int at_breakpoint(const p10sim_t *s)
{
    unsigned i;
    for (i = 0; i < s->bp_count; i++) {
        if (s->bp[i] == (s->pc & 0xFFu)) {
            return 1;
        }
    }
    return 0;
}

p10_status_t p10_run(p10sim_t *s, uint64_t max_cycles, int *stop_reason)
{
    uint64_t start;
    int first = 1;
    int reason = P10_STOP_CYCLES;

    if (s == NULL || stop_reason == NULL) {
        return P10_ERR_ARG;
    }
    start = s->cycles;
    for (;;) {
        uint64_t elapsed = s->cycles - start;
        if (elapsed >= max_cycles) {
            reason = P10_STOP_CYCLES;
            break;
        }
        p10_apply_due_stimuli(s);
        if (s->sleeping) {
            if (!s->cfg_wdte && s->stim_count == 0u) {
                reason = P10_STOP_SLEEP;         /* aucune cause de reveil */
                break;
            }
            (void)p10_sleep_advance(s, max_cycles - elapsed);
            first = 0;
            continue;
        }
        if (!first && at_breakpoint(s)) {
            reason = P10_STOP_BREAKPOINT;
            break;
        }
        first = 0;
        p10_exec_one(s);
        if (!s->sleeping && !s->after_reset && s->pc == s->cur_pc) {
            if (!s->loop_reported) {
                p10_event(s, P10_EV_E09);
                s->loop_reported = 1;
            }
            if (!s->cfg_wdte && s->stim_count == 0u) {
                reason = P10_STOP_LOOP;          /* boucle sur soi-meme definitive */
                break;
            }
        }
    }
    *stop_reason = reason;
    return P10_OK;
}
