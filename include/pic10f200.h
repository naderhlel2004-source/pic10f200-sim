#ifndef PIC10F200_H
#define PIC10F200_H

#include <stdint.h>
#include <stddef.h>

/* Codes de retour normalises (cahier des charges, par. 7.8) */
typedef enum {
    P10_OK = 0,
    P10_ERR_ARG,
    P10_ERR_HEX_SYNTAX,
    P10_ERR_HEX_CHECKSUM,
    P10_ERR_RANGE,
    P10_ERR_STATE,
    P10_ERR_BUFFER
} p10_status_t;

/* Contexte opaque : le contenu est cache a l'utilisateur de l'API */
typedef struct p10sim p10sim_t;

p10sim_t    *p10_create(void);
void         p10_destroy(p10sim_t *s);
p10_status_t p10_reset(p10sim_t *s);
p10_status_t p10_step(p10sim_t *s, uint32_t n_instr, uint64_t *cycles);
#endif /* PIC10F200_H */