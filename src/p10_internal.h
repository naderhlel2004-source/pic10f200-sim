/* p10_internal.h - structures internes (non exposees par l'API publique). */
#ifndef P10_INTERNAL_H
#define P10_INTERNAL_H

#include "pic10f200.h"

#define P10_ROM_WORDS        256
#define P10_RAM_BYTES        16
#define P10_STACK_DEPTH      2
#define P10_MAX_BREAKPOINTS  8
#define P10_MAX_STIMULI      64
#define P10_EVENT_CAP        256
#define P10_TRACE_CAP        4096
#define P10_WDT_DEFAULT      18000u      /* 18 ms a 4 MHz (cycle = 1 us) */
#define P10_RESET_WAKE       3           /* cause interne : reveil sur broche */

/* Bits de STATUS */
#define ST_C      0x01u
#define ST_DC     0x02u
#define ST_Z      0x04u
#define ST_PD     0x08u
#define ST_TO     0x10u
#define ST_GPWUF  0x80u
/* Bits de OPTION */
#define OPT_GPWU  0x80u   /* 0 = reveil sur changement active */
#define OPT_GPPU  0x40u   /* 0 = resistances de rappel actives */
#define OPT_T0CS  0x20u   /* 1 = horloge sur T0CKI (GP2) */
#define OPT_T0SE  0x10u   /* 1 = front descendant */
#define OPT_PSA   0x08u   /* 1 = prediviseur affecte au WDT */

/* Catalogue d'evenements (par. 7.7) */
enum {
    P10_EV_E01 = 1, P10_EV_E02, P10_EV_E03, P10_EV_E04, P10_EV_E05,
    P10_EV_E06, P10_EV_E07, P10_EV_E08, P10_EV_E09
};
enum { P10_SEV_INFO = 0, P10_SEV_WARNING = 1, P10_SEV_ERROR = 2 };

typedef struct { uint64_t cycle; uint16_t pc; uint8_t id; } p10_event_t;
typedef struct { uint64_t cycle; uint8_t pin; uint8_t level; } p10_edge_t;
typedef struct { uint64_t cycle; int8_t pin; int8_t level; } p10_stim_t;

struct p10sim {
    /* memoire programme : 256 mots de 12 bits */
    uint16_t rom[P10_ROM_WORDS];
    /* memoire de donnees */
    uint8_t  ram[P10_RAM_BYTES];
    /* registres */
    uint16_t pc;            /* 9 bits */
    uint8_t  w, status, fsr, tmr0, osccal;
    uint8_t  option, tris;  /* ecriture seule */
    uint8_t  gpio_latch;
    int8_t   pin_ext[4];    /* niveau impose de l'exterieur, -1 = libre */
    uint8_t  pins_prev;     /* derniers niveaux journalises */
    uint8_t  trace_initial;
    /* pile materielle a 2 niveaux : stack[0] = sommet */
    uint16_t stack[P10_STACK_DEPTH];
    uint8_t  stack_count;
    uint64_t cycles;
    /* configuration */
    uint8_t  cfg_mclre, cfg_wdte;
    uint32_t wdt_period;
    /* temporisation */
    uint16_t presc;
    uint8_t  tmr0_inhibit, tmr0_written;
    uint64_t wdt_count;
    /* etat d'execution */
    uint8_t  sleeping, wake_snapshot, after_reset, loop_reported, last_reset;
    uint8_t  pc_written;
    uint16_t pc_target, cur_pc;
    /* points d'arret, stimuli */
    uint16_t bp[P10_MAX_BREAKPOINTS];
    uint8_t  bp_count;
    p10_stim_t stim[P10_MAX_STIMULI];
    uint8_t  stim_count;
    /* evenements et trace */
    p10_event_t ev[P10_EVENT_CAP];
    uint32_t ev_count, ev_dropped;
    p10_edge_t edge[P10_TRACE_CAP];
    uint32_t edge_count, edge_dropped;
};

/* p10_core.c */
void        p10_event(p10sim_t *s, int id);
void        p10_do_reset(p10sim_t *s, int cause);
const char *p10_event_name(int id);
const char *p10_event_message(int id);
int         p10_event_severity(int id);
/* p10_mem.c */
uint8_t     p10_mem_read(p10sim_t *s, uint8_t addr);
void        p10_mem_write(p10sim_t *s, uint8_t addr, uint8_t value);
/* p10_periph.c */
uint8_t     p10_pin_levels(const p10sim_t *s);
uint8_t     p10_eff_tris(const p10sim_t *s);
uint8_t     p10_log_pins(p10sim_t *s, uint64_t cycle);
void        p10_pin_apply(p10sim_t *s, int pin, int level, uint64_t stamp);
void        p10_apply_due_stimuli(p10sim_t *s);
void        p10_tick_tmr0(p10sim_t *s, unsigned n);
int         p10_tick_wdt(p10sim_t *s, uint64_t n);
uint64_t    p10_wdt_threshold(const p10sim_t *s);
uint64_t    p10_sleep_advance(p10sim_t *s, uint64_t limit);
/* p10_exec.c */
void        p10_exec_one(p10sim_t *s);
/* p10_dis.c */
void        p10_dis_word(uint16_t word, char *buf, size_t len);

#endif /* P10_INTERNAL_H */
