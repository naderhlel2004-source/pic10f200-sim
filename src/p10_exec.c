#include "p10_internal.h"

/* Execute UNE instruction. Ne modifie l'etat qu'en cas de succes. */
static p10_status_t exec_one(p10sim_t *s, unsigned *cyc)
{
    uint16_t word = s->rom[s->pc] & 0x0FFF;   /* 1. LIRE le mot de 12 bits */

    if (word == 0x000) {                      /* 2. COMPRENDRE : NOP */
        /* 3. EXECUTER : ne rien faire */
    } else if ((word & 0x0F00) == 0x0C00) {   /* MOVLW k = 1100 kkkk kkkk */
        s->w = (uint8_t)(word & 0x00FF);      /* W recoit la constante k */
    }  else if ((word & 0x0FE0) == 0x0020) {   /* MOVWF f = 0000 001f ffff */
        p10_status_t st = p10_mem_write(s, (uint8_t)(word & 0x1F), s->w);
        if (st != P10_OK) {
            return st;                        /* rien n'a ete modifie */
        }}
     else {
        return P10_ERR_STATE;                 /* recette pas encore apprise */
    }

    s->pc = (uint16_t)((s->pc + 1) & 0xFF);   /* le doigt avance d'une ligne */
    *cyc = 1;                                 /* NOP et MOVLW coutent 1 cycle */
    return P10_OK;
}

p10_status_t p10_step(p10sim_t *s, uint32_t n_instr, uint64_t *cycles)
{
    uint64_t total = 0;

    if (s == NULL) {
        return P10_ERR_ARG;
    }
    for (uint32_t i = 0; i < n_instr; i++) {
        unsigned c = 0;
        p10_status_t st = exec_one(s, &c);
        if (st != P10_OK) {
            if (cycles != NULL) { *cycles = total; }
            return st;
        }
        s->cycles += c;
        total += c;
    }
    if (cycles != NULL) { *cycles = total; }
    return P10_OK;
}