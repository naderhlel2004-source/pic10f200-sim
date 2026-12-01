/*
 * pic10f200.h - API publique du simulateur PIC10F200 (bibliotheque C).
 *
 * Reference normative : Microchip DS40001239F (PIC10F200/202/204/206).
 * Le contexte p10sim_t est opaque : aucun etat global, plusieurs instances
 * independantes peuvent coexister (exigence F27).
 *
 * Conventions :
 *  - toute fonction retourne un p10_status_t (jamais d'exit() ni d'abort()) ;
 *  - les donnees structurees sont des chaines JSON UTF-8 ecrites dans un
 *    tampon fourni par l'appelant ; P10_ERR_BUFFER si le tampon est trop petit ;
 *  - les valeurs produites sont ecrites dans des parametres de sortie.
 */
#ifndef PIC10F200_H
#define PIC10F200_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) || defined(__CYGWIN__)
#  ifdef P10_BUILD_SHARED
#    define P10_API __declspec(dllexport)
#  else
#    define P10_API
#  endif
#elif defined(__GNUC__)
#  define P10_API __attribute__((visibility("default")))
#else
#  define P10_API
#endif

#define P10_VERSION_STRING "1.0.0"
#define P10_JSON_SCHEMA_VERSION 1

/* Codes de retour normalises (cahier des charges, par. 7.8) */
typedef enum {
    P10_OK = 0,
    P10_ERR_ARG,           /* argument invalide (pointeur nul, hors domaine) */
    P10_ERR_HEX_SYNTAX,    /* ligne Intel HEX mal formee */
    P10_ERR_HEX_CHECKSUM,  /* somme de controle incorrecte */
    P10_ERR_RANGE,         /* adresse, broche ou valeur hors plage */
    P10_ERR_STATE,         /* operation impossible dans l'etat courant */
    P10_ERR_BUFFER,        /* tampon de sortie trop petit */
    P10_ERR_IO,            /* fichier illisible */
    P10_ERR_FULL           /* table interne pleine (points d'arret, stimuli) */
} p10_status_t;

/* Causes de reset (p10_reset) */
typedef enum {
    P10_RESET_POR = 0,     /* mise sous tension */
    P10_RESET_MCLR = 1,    /* broche MCLR */
    P10_RESET_WDT = 2      /* chien de garde */
} p10_reset_cause_t;

/* Raisons d'arret de p10_run */
typedef enum {
    P10_STOP_NONE = 0,
    P10_STOP_CYCLES = 1,       /* limite de cycles atteinte */
    P10_STOP_BREAKPOINT = 2,   /* point d'arret atteint (avant execution) */
    P10_STOP_SLEEP = 3,        /* en SLEEP sans cause de reveil possible */
    P10_STOP_LOOP = 4          /* boucle sans fin (saut sur soi-meme) */
} p10_stop_t;

typedef struct p10sim p10sim_t;   /* contexte opaque */

/* --- Cycle de vie ---------------------------------------------------- */
P10_API p10sim_t    *p10_create(void);
P10_API void         p10_destroy(p10sim_t *s);
P10_API p10_status_t p10_reset(p10sim_t *s, int cause);
/* mclre, wdte : 0 ou 1. wdt_period_cycles : periode nominale du WDT en
 * cycles d'instruction (0 = 18000, soit 18 ms a 4 MHz). calibration :
 * 0..255 pour fixer l'instruction MOVLW de calibration a 0xFF, -1 = inchange. */
P10_API p10_status_t p10_configure(p10sim_t *s, int mclre, int wdte,
                                   uint32_t wdt_period_cycles, int calibration);

/* --- Programme ------------------------------------------------------- */
/* Charge un fichier Intel HEX (ou un tampon texte) puis effectue un reset
 * POR. En cas d'erreur, la memoire n'est pas modifiee. */
P10_API p10_status_t p10_load_hex(p10sim_t *s, const char *path);
P10_API p10_status_t p10_load_hex_buffer(p10sim_t *s, const char *text);
P10_API p10_status_t p10_read_rom(const p10sim_t *s, unsigned addr, uint16_t *word);
P10_API p10_status_t p10_disassemble(const p10sim_t *s, unsigned addr,
                                     char *buf, size_t len);

/* --- Execution ------------------------------------------------------- */
/* Execute n instructions (en SLEEP, chaque pas avance l'horloge d'au plus
 * un cycle). *cycles recoit les cycles consommes (peut etre NULL). */
P10_API p10_status_t p10_step(p10sim_t *s, uint32_t n_instr, uint64_t *cycles);
/* Execute jusqu'a max_cycles cycles ou un arret ; *stop_reason : p10_stop_t. */
P10_API p10_status_t p10_run(p10sim_t *s, uint64_t max_cycles, int *stop_reason);
P10_API p10_status_t p10_set_breakpoint(p10sim_t *s, unsigned addr);
P10_API p10_status_t p10_clear_breakpoint(p10sim_t *s, unsigned addr);

/* --- Broches --------------------------------------------------------- */
/* pin : 0..3 (GP0..GP3). level : 0, 1, ou -1 (broche non pilotee). */
P10_API p10_status_t p10_set_pin(p10sim_t *s, int pin, int level);
/* Stimulus date : le niveau est impose au cycle absolu donne. */
P10_API p10_status_t p10_schedule_pin(p10sim_t *s, uint64_t cycle, int pin, int level);

/* --- Observation (JSON UTF-8 dans un tampon appelant) ---------------- */
P10_API p10_status_t p10_get_state_json(const p10sim_t *s, char *buf, size_t len);
P10_API p10_status_t p10_get_trace_json(const p10sim_t *s, char *buf, size_t len);
/* Retourne puis vide la file d'evenements. */
P10_API p10_status_t p10_get_events_json(p10sim_t *s, char *buf, size_t len);
P10_API p10_status_t p10_clear_trace(p10sim_t *s);
/* Rendu texte : etat, RAM, pile et chronogramme des broches (F24). */
P10_API p10_status_t p10_render_text(const p10sim_t *s, char *buf, size_t len);

/* --- Divers ---------------------------------------------------------- */
P10_API const char *p10_strerror(int status);
P10_API const char *p10_version(void);
P10_API int         p10_schema_version(void);

#ifdef __cplusplus
}
#endif
#endif /* PIC10F200_H */
