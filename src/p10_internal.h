#ifndef P10_INTERNAL_H
#define P10_INTERNAL_H

#include "pic10f200.h"

#define P10_ROM_WORDS   256   /* memoire programme : 256 mots de 12 bits */
#define P10_RAM_BYTES   16    /* RAM generale : adresses 0x10 a 0x1F     */
#define P10_STACK_DEPTH 2     /* pile materielle a 2 niveaux             */

struct p10sim {
    /* Memoire programme */
    uint16_t rom[P10_ROM_WORDS];   /* chaque mot utilise 12 bits */

    /* Memoire de donnees */
    uint8_t  ram[P10_RAM_BYTES];

    /* Registres du processeur */
    uint16_t pc;       /* compteur ordinal, 9 bits utiles */
    uint8_t  w;        /* registre de travail             */
    uint8_t  status;
    uint8_t  fsr;
    uint8_t  tmr0;
    uint8_t  osccal;

    /* Registres a ecriture seule */
    uint8_t  option;
    uint8_t  tris;

    /* Broches */
    uint8_t  gpio_latch;  /* ce que le programme a ecrit  */
    uint8_t  gpio_pins;   /* niveau reel present sur les broches */

    /* Pile materielle */
    uint16_t stack[P10_STACK_DEPTH];
    uint8_t  stack_count;

    /* Horloge */
    uint64_t cycles;      /* cycles d'instruction ecoules */
};
uint8_t      p10_mem_read(const p10sim_t *s, uint8_t addr);
p10_status_t p10_mem_write(p10sim_t *s, uint8_t addr, uint8_t value);
#endif /* P10_INTERNAL_H */