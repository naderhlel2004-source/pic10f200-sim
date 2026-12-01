/* test_reset.c - etat de reset (annexe B, V02), causes de reset (F18). */
#include "test_util.h"

int main(void)
{
    p10sim_t *s = p10_create();
    uint64_t cyc = 0;
    char json[2048];

    CHECK(s != NULL);

    /* Etat apres POR : annexe B du cahier des charges */
    CHECK_EQ(s->pc, 0xFFu);                 /* l'execution debute a 0xFF */
    CHECK_EQ(s->status, 0x18u);             /* 00-1 1xxx : TO=1, PD=1 */
    CHECK_EQ(s->fsr | 0xE0u, 0xE0u);
    CHECK_EQ(p10_mem_read(s, REG_FSR), 0xE0u);   /* bits 7:5 lus a 1 */
    CHECK_EQ(s->osccal, 0xFEu);
    CHECK_EQ(s->option, 0xFFu);
    CHECK_EQ(s->tris, 0x0Fu);
    CHECK_EQ(s->cycles, 0u);
    CHECK_EQ(s->stack_count, 0u);

    /* Premier pas : instruction de calibration puis PC = 0x000 */
    CHECK_EQ(p10_step(s, 1, &cyc), P10_OK);
    CHECK_EQ(cyc, 1u);
    CHECK_EQ(s->pc, 0x000u);
    CHECK_EQ(s->w, 0xFEu);
    CHECK_EQ(s->cycles, 1u);

    /* La calibration est configurable */
    CHECK_EQ(p10_configure(s, 0, 0, 0, 0x7A), P10_OK);
    CHECK_EQ(p10_reset(s, P10_RESET_POR), P10_OK);
    CHECK_EQ(p10_step(s, 1, NULL), P10_OK);
    CHECK_EQ(s->w, 0x7Au);
    CHECK_EQ(p10_configure(s, 0, 0, 0, 256), P10_ERR_RANGE);
    CHECK_EQ(p10_configure(s, 2, 0, 0, -1), P10_ERR_ARG);

    /* Resets MCLR et WDT en fonctionnement normal (Table 9-5) */
    s->rom[0] = (uint16_t)I_BCF(REG_STATUS, 4);   /* tente d'effacer TO */
    s->ram[0] = 0x55;
    CHECK_EQ(p10_reset(s, P10_RESET_MCLR), P10_OK);
    CHECK_EQ(s->status & 0x18u, 0x18u);      /* TO, PD inchanges par MCLR */
    CHECK_EQ(s->pc, 0xFFu);
    CHECK_EQ(s->ram[0], 0x55u);              /* RAM conservee (u) */
    CHECK_EQ(p10_reset(s, P10_RESET_WDT), P10_OK);
    CHECK_EQ(s->status & ST_TO, 0u);         /* WDT : TO = 0 */
    CHECK_EQ(s->status & ST_PD, ST_PD);
    CHECK_EQ(s->last_reset, P10_RESET_WDT);

    /* POR efface tout, conserve la ROM */
    CHECK_EQ(p10_reset(s, P10_RESET_POR), P10_OK);
    CHECK_EQ(s->ram[0], 0u);
    CHECK_EQ(s->status, 0x18u);
    CHECK_EQ(s->rom[0], I_BCF(REG_STATUS, 4));

    /* Arguments invalides */
    CHECK_EQ(p10_reset(NULL, P10_RESET_POR), P10_ERR_ARG);
    CHECK_EQ(p10_reset(s, 7), P10_ERR_ARG);
    CHECK_EQ(p10_reset(s, -1), P10_ERR_ARG);

    /* Deterministe : deux instances donnent le meme etat JSON */
    {
        p10sim_t *a = p10_create();
        char ja[2048];
        CHECK_EQ(p10_get_state_json(a, ja, sizeof ja), P10_OK);
        CHECK_EQ(p10_reset(s, P10_RESET_POR), P10_OK);
        CHECK_EQ(p10_get_state_json(s, json, sizeof json), P10_OK);
        CHECK(strcmp(ja, json) == 0);
        p10_destroy(a);
    }

    p10_destroy(s);
    p10_destroy(NULL);                       /* sans effet */
    TEST_END("test_reset");
}
