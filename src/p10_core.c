/* p10_core.c - cycle de vie, resets (DS40001239F tables 9-1 a 9-5),
 * configuration, points d'arret et catalogue d'evenements. */
#include <stdlib.h>
#include <string.h>
#include "p10_internal.h"

/* ------------------------------------------------------------------ */
/* Catalogue d'evenements (cahier des charges, par. 7.7)               */
/* ------------------------------------------------------------------ */
static const struct { const char *name; int sev; const char *msg; } EVT[] = {
    { "E00", P10_SEV_INFO,    "evenement inconnu" },
    { "E01", P10_SEV_WARNING, "plus de 2 CALL imbriques : l'adresse de retour la plus ancienne est perdue" },
    { "E02", P10_SEV_WARNING, "RETLW au-dela du contenu valide de la pile" },
    { "E03", P10_SEV_WARNING, "acces a une adresse non implementee (07h-0Fh), lue a 00h" },
    { "E04", P10_SEV_WARNING, "repli du compteur ordinal au-dela de 256 mots" },
    { "E05", P10_SEV_INFO,    "ecriture indirecte via INDF avec FSR=0, sans effet" },
    { "E06", P10_SEV_INFO,    "ecriture dans GP3 (entree seule) sans effet sur la broche" },
    { "E07", P10_SEV_INFO,    "ecriture dans des bits non modifiables de STATUS (TO, PD)" },
    { "E08", P10_SEV_ERROR,   "mot d'instruction non defini, execute comme NOP" },
    { "E09", P10_SEV_INFO,    "boucle sans fin suspectee (saut sur soi-meme)" }
};

static int evt_ok(int id) { return id >= 1 && id <= 9; }
const char *p10_event_name(int id)    { return EVT[evt_ok(id) ? id : 0].name; }
const char *p10_event_message(int id) { return EVT[evt_ok(id) ? id : 0].msg; }
int         p10_event_severity(int id){ return EVT[evt_ok(id) ? id : 0].sev; }

void p10_event(p10sim_t *s, int id)
{
    p10_event_t *e;
    if (s->ev_count >= P10_EVENT_CAP) {
        s->ev_dropped++;
        return;
    }
    e = &s->ev[s->ev_count++];
    e->cycle = s->cycles;
    e->pc    = s->cur_pc;
    e->id    = (uint8_t)id;
}

/* ------------------------------------------------------------------ */
/* Resets                                                              */
/* ------------------------------------------------------------------ */
void p10_do_reset(p10sim_t *s, int cause)
{
    int was_sleeping = s->sleeping;

    if (cause == P10_RESET_POR) {
        /* Valeurs "inconnues" (x) mises a 0 : simulation deterministe (NF02). */
        memset(s->ram, 0, sizeof s->ram);
        memset(s->stack, 0, sizeof s->stack);
        s->w = 0;
        s->tmr0 = 0;
        s->gpio_latch = 0;
        s->status = (uint8_t)(ST_TO | ST_PD);          /* 00-1 1xxx */
        s->cycles = 0;
        s->stim_count = 0;
        s->edge_count = 0;
        s->edge_dropped = 0;
        s->ev_count = 0;
        s->ev_dropped = 0;
    } else if (cause == P10_RESET_MCLR) {
        s->status = (uint8_t)(s->status & ~ST_GPWUF);
        if (was_sleeping) {                              /* MCLR pendant SLEEP */
            s->status = (uint8_t)((s->status | ST_TO) & ~ST_PD);
        }
    } else if (cause == P10_RESET_WDT) {
        s->status = (uint8_t)((s->status & ~(ST_GPWUF | ST_TO)));
        if (was_sleeping) {                              /* reveil par WDT */
            s->status = (uint8_t)(s->status & ~ST_PD);
        }
    } else {                                             /* reveil sur broche */
        s->status = (uint8_t)((s->status | ST_GPWUF | ST_TO) & ~ST_PD);
    }

    s->pc = 0xFF;                       /* vecteur de reset : calibration */
    s->fsr = (uint8_t)(0xE0u | (s->fsr & 0x1Fu));
    if (cause == P10_RESET_POR) {
        s->fsr = 0xE0;
    }
    s->osccal = 0xFE;
    s->option = 0xFF;
    s->tris = 0x0F;
    s->stack_count = 0;
    s->sleeping = 0;
    s->presc = 0;
    s->tmr0_inhibit = 0;
    s->tmr0_written = 0;
    s->wdt_count = 0;
    s->pc_written = 0;
    s->after_reset = 1;
    s->loop_reported = 0;
    s->last_reset = (uint8_t)cause;
    s->cur_pc = 0xFF;

    if (cause == P10_RESET_POR) {
        s->pins_prev = p10_pin_levels(s);
        s->trace_initial = s->pins_prev;
    } else {
        (void)p10_log_pins(s, s->cycles);
    }
}

/* ------------------------------------------------------------------ */
/* API : cycle de vie                                                  */
/* ------------------------------------------------------------------ */
p10sim_t *p10_create(void)
{
    p10sim_t *s = calloc(1, sizeof *s);
    int i;
    if (s == NULL) {
        return NULL;
    }
    for (i = 0; i < P10_ROM_WORDS; i++) {
        s->rom[i] = 0x0FFFu;               /* flash vierge */
    }
    s->rom[0xFF] = 0x0CFEu;                /* calibration : MOVLW 0xFE */
    for (i = 0; i < 4; i++) {
        s->pin_ext[i] = -1;
    }
    s->cfg_mclre = 0;                      /* GP3 = entree par defaut */
    s->cfg_wdte = 0;                       /* WDT desactive par defaut */
    s->wdt_period = P10_WDT_DEFAULT;
    p10_do_reset(s, P10_RESET_POR);
    return s;
}

void p10_destroy(p10sim_t *s)
{
    free(s);
}

p10_status_t p10_reset(p10sim_t *s, int cause)
{
    if (s == NULL) {
        return P10_ERR_ARG;
    }
    if (cause != P10_RESET_POR && cause != P10_RESET_MCLR && cause != P10_RESET_WDT) {
        return P10_ERR_ARG;
    }
    p10_do_reset(s, cause);
    return P10_OK;
}

p10_status_t p10_configure(p10sim_t *s, int mclre, int wdte,
                           uint32_t wdt_period_cycles, int calibration)
{
    if (s == NULL || (mclre != 0 && mclre != 1) || (wdte != 0 && wdte != 1)) {
        return P10_ERR_ARG;
    }
    if (calibration < -1 || calibration > 255) {
        return P10_ERR_RANGE;
    }
    s->cfg_mclre = (uint8_t)mclre;
    s->cfg_wdte = (uint8_t)wdte;
    s->wdt_period = (wdt_period_cycles == 0u) ? P10_WDT_DEFAULT : wdt_period_cycles;
    if (calibration >= 0) {
        s->rom[0xFF] = (uint16_t)(0x0C00u | (unsigned)calibration);
    }
    (void)p10_log_pins(s, s->cycles);
    return P10_OK;
}

/* ------------------------------------------------------------------ */
/* Points d'arret                                                      */
/* ------------------------------------------------------------------ */
p10_status_t p10_set_breakpoint(p10sim_t *s, unsigned addr)
{
    unsigned i;
    if (s == NULL) {
        return P10_ERR_ARG;
    }
    if (addr >= P10_ROM_WORDS) {
        return P10_ERR_RANGE;
    }
    for (i = 0; i < s->bp_count; i++) {
        if (s->bp[i] == addr) {
            return P10_OK;
        }
    }
    if (s->bp_count >= P10_MAX_BREAKPOINTS) {
        return P10_ERR_FULL;
    }
    s->bp[s->bp_count++] = (uint16_t)addr;
    return P10_OK;
}

p10_status_t p10_clear_breakpoint(p10sim_t *s, unsigned addr)
{
    unsigned i;
    if (s == NULL) {
        return P10_ERR_ARG;
    }
    if (addr >= P10_ROM_WORDS) {
        return P10_ERR_RANGE;
    }
    for (i = 0; i < s->bp_count; i++) {
        if (s->bp[i] == addr) {
            s->bp[i] = s->bp[--s->bp_count];
            return P10_OK;
        }
    }
    return P10_OK;
}

/* ------------------------------------------------------------------ */
/* Divers                                                              */
/* ------------------------------------------------------------------ */
const char *p10_strerror(int status)
{
    switch (status) {
    case P10_OK:               return "succes";
    case P10_ERR_ARG:          return "argument invalide";
    case P10_ERR_HEX_SYNTAX:   return "ligne Intel HEX mal formee";
    case P10_ERR_HEX_CHECKSUM: return "somme de controle Intel HEX incorrecte";
    case P10_ERR_RANGE:        return "adresse, broche ou valeur hors plage";
    case P10_ERR_STATE:        return "operation impossible dans l'etat courant";
    case P10_ERR_BUFFER:       return "tampon de sortie trop petit";
    case P10_ERR_IO:           return "fichier illisible";
    case P10_ERR_FULL:         return "table interne pleine";
    default:                   return "code d'erreur inconnu";
    }
}

const char *p10_version(void)       { return P10_VERSION_STRING; }
int         p10_schema_version(void) { return P10_JSON_SCHEMA_VERSION; }
