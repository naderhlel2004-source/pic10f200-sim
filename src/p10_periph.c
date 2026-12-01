/* p10_periph.c - GPIO, trace des broches, stimuli, TMR0, WDT, SLEEP.
 * Niveaux logiques uniquement (L01). */
#include <string.h>
#include "p10_internal.h"

/* ------------------------------------------------------------------ */
/* Broches                                                             */
/* ------------------------------------------------------------------ */
uint8_t p10_eff_tris(const p10sim_t *s)
{
    unsigned t = (unsigned)s->tris | 0x08u;      /* GP3 : entree seule */
    if (s->option & OPT_T0CS) {
        t |= 0x04u;                              /* GP2 = T0CKI : entree */
    }
    return (uint8_t)(t & 0x0Fu);
}

uint8_t p10_pin_levels(const p10sim_t *s)
{
    unsigned t = p10_eff_tris(s);
    unsigned lv = 0;
    int i;
    for (i = 0; i < 4; i++) {
        unsigned level;
        if (((t >> i) & 1u) == 0u) {             /* sortie : suit le verrou */
            level = (unsigned)((s->gpio_latch >> i) & 1u);
        } else if (i == 3 && s->cfg_mclre) {     /* GP3 = MCLR : lu a 0 */
            level = 0;
        } else if (s->pin_ext[i] >= 0) {         /* pilotee de l'exterieur */
            level = (unsigned)s->pin_ext[i];
        } else if (!(s->option & OPT_GPPU) && i != 2) {
            level = 1;                           /* resistance de rappel */
        } else {
            level = 0;                           /* flottante lue a 0 */
        }
        lv |= level << i;
    }
    return (uint8_t)lv;
}

/* Journalise les changements de niveau ; retourne le masque des broches
 * qui ont change. Les horodatages sont croissants. */
uint8_t p10_log_pins(p10sim_t *s, uint64_t cycle)
{
    uint8_t now = p10_pin_levels(s);
    uint8_t changed = (uint8_t)(now ^ s->pins_prev);
    unsigned i;
    if (changed == 0u) {
        return 0u;
    }
    if (s->edge_count > 0u && cycle < s->edge[s->edge_count - 1u].cycle) {
        cycle = s->edge[s->edge_count - 1u].cycle;
    }
    for (i = 0; i < 4; i++) {
        if (((unsigned)changed >> i) & 1u) {
            if (s->edge_count < P10_TRACE_CAP) {
                p10_edge_t *e = &s->edge[s->edge_count++];
                e->cycle = cycle;
                e->pin = (uint8_t)i;
                e->level = (uint8_t)(((unsigned)now >> i) & 1u);
            } else {
                s->edge_dropped++;
            }
        }
    }
    s->pins_prev = now;
    return changed;
}

/* ------------------------------------------------------------------ */
/* TMR0 et prediviseur                                                 */
/* ------------------------------------------------------------------ */
static void t0_count(p10sim_t *s)
{
    if (s->option & OPT_PSA) {                   /* prediviseur sur le WDT */
        s->tmr0++;
    } else {
        s->presc++;
        if (s->presc >= (2u << (s->option & 7u))) {   /* 1:2 ... 1:256 */
            s->presc = 0;
            s->tmr0++;
        }
    }
}

void p10_tick_tmr0(p10sim_t *s, unsigned n)
{
    unsigned i;
    if (s->sleeping || (s->option & OPT_T0CS)) {
        return;                                  /* pas d'horloge interne */
    }
    for (i = 0; i < n; i++) {
        if (s->tmr0_inhibit > 0u) {
            s->tmr0_inhibit--;
        } else {
            t0_count(s);
        }
    }
}

/* ------------------------------------------------------------------ */
/* WDT                                                                 */
/* ------------------------------------------------------------------ */
uint64_t p10_wdt_threshold(const p10sim_t *s)
{
    uint64_t thr = s->wdt_period;
    if (s->option & OPT_PSA) {
        thr <<= (s->option & 7u);                /* 1:1 ... 1:128 */
    }
    return thr;
}

/* Retourne 1 si le WDT a deborde. */
int p10_tick_wdt(p10sim_t *s, uint64_t n)
{
    if (!s->cfg_wdte) {
        return 0;
    }
    s->wdt_count += n;
    return s->wdt_count >= p10_wdt_threshold(s);
}

/* ------------------------------------------------------------------ */
/* Reveil sur changement de broche (GP0, GP1, GP3)                     */
/* ------------------------------------------------------------------ */
static int wake_pending(const p10sim_t *s)
{
    unsigned mask;
    if (s->option & OPT_GPWU) {
        return 0;                                /* reveil desactive */
    }
    mask = 0x0Bu & p10_eff_tris(s);
    if (s->cfg_mclre) {
        mask &= ~0x08u;
    }
    return (((unsigned)p10_pin_levels(s) ^ s->wake_snapshot) & mask) != 0u;
}

/* ------------------------------------------------------------------ */
/* Pilotage des broches par l'exterieur                                */
/* ------------------------------------------------------------------ */
void p10_pin_apply(p10sim_t *s, int pin, int level, uint64_t stamp)
{
    int8_t old = s->pin_ext[pin];
    uint8_t changed;

    s->pin_ext[pin] = (int8_t)level;
    if (pin == 3 && s->cfg_mclre && level == 0 && old != 0) {
        p10_do_reset(s, P10_RESET_MCLR);         /* MCLR actif bas */
        return;
    }
    changed = p10_log_pins(s, stamp);
    if (pin == 2 && (changed & 0x04u) && (s->option & OPT_T0CS) && !s->sleeping) {
        int high = (p10_pin_levels(s) >> 2) & 1;
        int falling_edge = (s->option & OPT_T0SE) != 0u;
        if ((falling_edge && !high) || (!falling_edge && high)) {
            if (s->option & OPT_PSA) {
                s->tmr0++;
            } else {
                s->presc++;
                if (s->presc >= (2u << (s->option & 7u))) {
                    s->presc = 0;
                    s->tmr0++;
                }
            }
        }
    }
    if (s->sleeping && wake_pending(s)) {
        p10_do_reset(s, P10_RESET_WAKE);
    }
}

void p10_apply_due_stimuli(p10sim_t *s)
{
    while (s->stim_count > 0u && s->stim[0].cycle <= s->cycles) {
        p10_stim_t st = s->stim[0];
        memmove(&s->stim[0], &s->stim[1],
                (size_t)(s->stim_count - 1u) * sizeof s->stim[0]);
        s->stim_count--;
        p10_pin_apply(s, st.pin, st.level, st.cycle);
    }
}

/* ------------------------------------------------------------------ */
/* SLEEP : avance l'horloge virtuelle (le WDT continue de compter)     */
/* ------------------------------------------------------------------ */
uint64_t p10_sleep_advance(p10sim_t *s, uint64_t limit)
{
    uint64_t d = (limit == 0u) ? 1u : limit;
    if (s->stim_count > 0u) {
        uint64_t t = s->stim[0].cycle;
        uint64_t dist = (t > s->cycles) ? (t - s->cycles) : 1u;
        if (dist < d) {
            d = dist;
        }
    }
    if (s->cfg_wdte) {
        uint64_t thr = p10_wdt_threshold(s);
        uint64_t remaining = (thr > s->wdt_count) ? (thr - s->wdt_count) : 1u;
        if (remaining < d) {
            d = remaining;
        }
    }
    s->cycles += d;
    if (p10_tick_wdt(s, d)) {
        p10_do_reset(s, P10_RESET_WDT);          /* reveil par WDT : TO=0 PD=0 */
    }
    return d;
}

/* ------------------------------------------------------------------ */
/* API : broches                                                       */
/* ------------------------------------------------------------------ */
p10_status_t p10_set_pin(p10sim_t *s, int pin, int level)
{
    if (s == NULL) {
        return P10_ERR_ARG;
    }
    if (pin < 0 || pin > 3 || level < -1 || level > 1) {
        return P10_ERR_RANGE;
    }
    p10_pin_apply(s, pin, level, s->cycles);
    return P10_OK;
}

p10_status_t p10_schedule_pin(p10sim_t *s, uint64_t cycle, int pin, int level)
{
    unsigned i;
    if (s == NULL) {
        return P10_ERR_ARG;
    }
    if (pin < 0 || pin > 3 || level < -1 || level > 1) {
        return P10_ERR_RANGE;
    }
    if (cycle < s->cycles) {
        return P10_ERR_STATE;                    /* date deja passee */
    }
    if (s->stim_count >= P10_MAX_STIMULI) {
        return P10_ERR_FULL;
    }
    i = s->stim_count;                           /* insertion triee (stable) */
    while (i > 0u && s->stim[i - 1u].cycle > cycle) {
        s->stim[i] = s->stim[i - 1u];
        i--;
    }
    s->stim[i].cycle = cycle;
    s->stim[i].pin = (int8_t)pin;
    s->stim[i].level = (int8_t)level;
    s->stim_count++;
    return P10_OK;
}
