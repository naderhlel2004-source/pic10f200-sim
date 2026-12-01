/* test_io.c - GPIO, TRIS, GP3 entree seule, lecture-modification-ecriture,
 * resistances de rappel, stimuli, trace des fronts, MCLR (F11-F14, F19, V04). */
#include "test_util.h"

static unsigned count_ev(const p10sim_t *s, int id)
{
    unsigned i, n = 0;
    for (i = 0; i < s->ev_count; i++) {
        if (s->ev[i].id == id) { n++; }
    }
    return n;
}

int main(void)
{
    p10sim_t *s;
    int stop = 0;

    /* Avec OPTION = 0xFF (T0CS = 1), GP2 est T0CKI : le pilote de sortie est
     * desactive, TRIS est sans effet sur GP2. */
    s = boot_sim();
    {
        const unsigned prog[] = { I_MOVLW(0x00), I_TRIS, I_MOVLW(0x07), I_MOVWF(REG_GPIO) };
        put_prog(s, prog, 4);
    }
    CHECK_EQ(p10_step(s, 4, NULL), P10_OK);
    CHECK_EQ(p10_pin_levels(s), 0x03u);
    p10_destroy(s);

    /* Sorties : MOVLW 0xDF ; OPTION (T0CS = 0) ; MOVLW 0 ; TRIS ; MOVLW 7 ; MOVWF GPIO */
    s = boot_sim();
    {
        const unsigned prog[] = { I_MOVLW(0xDF), I_OPTION, I_MOVLW(0x00), I_TRIS,
                                  I_MOVLW(0x07), I_MOVWF(REG_GPIO) };
        put_prog(s, prog, 6);
    }
    CHECK_EQ(p10_step(s, 6, NULL), P10_OK);
    CHECK_EQ(s->tris, 0x08u);                     /* GP3 reste une entree */
    CHECK_EQ(s->gpio_latch, 0x07u);
    CHECK_EQ(p10_mem_read(s, REG_GPIO), 0x07u);
    CHECK_EQ(p10_pin_levels(s), 0x07u);

    /* GP3 = entree seule : ecrire 1 n'a aucun effet (E06) */
    exec_word(s, I_MOVLW(0x0F));
    exec_word(s, I_MOVWF(REG_GPIO));
    CHECK_EQ(s->gpio_latch, 0x07u);
    CHECK_EQ(p10_pin_levels(s) & 0x08u, 0u);
    CHECK_EQ(count_ev(s, P10_EV_E06), 1u);
    p10_destroy(s);

    /* Entrees pilotees de l'exterieur */
    s = boot_sim();
    CHECK_EQ(p10_set_pin(s, 0, 1), P10_OK);
    CHECK_EQ(p10_mem_read(s, REG_GPIO), 0x01u);
    CHECK_EQ(p10_set_pin(s, 3, 1), P10_OK);
    CHECK_EQ(p10_mem_read(s, REG_GPIO), 0x09u);
    CHECK_EQ(p10_set_pin(s, 0, -1), P10_OK);      /* broche liberee */
    CHECK_EQ(p10_mem_read(s, REG_GPIO), 0x08u);
    /* une broche en sortie ignore le niveau impose */
    s->tris = 0x0D;                               /* GP1 en sortie, latch = 0 */
    CHECK_EQ(p10_set_pin(s, 1, 1), P10_OK);
    CHECK_EQ(p10_mem_read(s, REG_GPIO) & 0x02u, 0u);
    /* arguments */
    CHECK_EQ(p10_set_pin(s, 4, 1), P10_ERR_RANGE);
    CHECK_EQ(p10_set_pin(s, -1, 1), P10_ERR_RANGE);
    CHECK_EQ(p10_set_pin(s, 0, 2), P10_ERR_RANGE);
    CHECK_EQ(p10_set_pin(NULL, 0, 1), P10_ERR_ARG);
    p10_destroy(s);

    /* BSF/BCF relisent les broches avant reecriture (lecture-modif-ecriture) */
    s = boot_sim();
    CHECK_EQ(p10_set_pin(s, 0, 1), P10_OK);       /* GP0 : entree a 1 */
    {
        const unsigned prog[] = { I_MOVLW(0x0D), I_TRIS, I_BSF(REG_GPIO, 1) };
        put_prog(s, prog, 3);
    }
    CHECK_EQ(p10_step(s, 3, NULL), P10_OK);
    CHECK_EQ(s->gpio_latch, 0x03u);               /* le niveau de GP0 a ete recopie */
    CHECK_EQ(p10_mem_read(s, REG_GPIO), 0x03u | 0x01u);
    p10_destroy(s);

    /* Resistances de rappel : OPTION<6> = 0 sur GP0, GP1, GP3 */
    s = boot_sim();
    exec_word(s, I_MOVLW(0xBF));
    exec_word(s, I_OPTION);
    CHECK_EQ(p10_mem_read(s, REG_GPIO), 0x0Bu);   /* GP2 n'a pas de rappel */
    CHECK_EQ(p10_set_pin(s, 0, 0), P10_OK);
    CHECK_EQ(p10_mem_read(s, REG_GPIO), 0x0Au);   /* niveau impose prioritaire */
    CHECK_EQ(p10_configure(s, 1, 0, 0, -1), P10_OK);  /* MCLRE : GP3 = MCLR */
    CHECK_EQ(p10_mem_read(s, REG_GPIO) & 0x08u, 0u);
    p10_destroy(s);

    /* Trace des fronts, horodatee en cycles */
    s = boot_sim();
    {
        const unsigned prog[] = { I_MOVLW(0x00), I_TRIS, I_BSF(REG_GPIO, 0), I_NOP,
                                  I_BCF(REG_GPIO, 0) };
        put_prog(s, prog, 5);
    }
    CHECK_EQ(p10_step(s, 5, NULL), P10_OK);
    CHECK_EQ(s->edge_count, 2u);
    CHECK_EQ(s->edge[0].cycle, 4u); CHECK_EQ(s->edge[0].pin, 0u); CHECK_EQ(s->edge[0].level, 1u);
    CHECK_EQ(s->edge[1].cycle, 6u); CHECK_EQ(s->edge[1].pin, 0u); CHECK_EQ(s->edge[1].level, 0u);
    {
        char buf[512];
        CHECK_EQ(p10_get_trace_json(s, buf, sizeof buf), P10_OK);
        CHECK(json_valid(buf));
        CHECK(strstr(buf, "\"cycle\":4") != NULL);
        CHECK_EQ(p10_clear_trace(s), P10_OK);
        CHECK_EQ(s->edge_count, 0u);
    }
    p10_destroy(s);

    /* Stimulus date : modifie la broche exactement au cycle demande */
    s = boot_sim();
    s->rom[0] = (uint16_t)I_GOTO(0);
    CHECK_EQ(p10_schedule_pin(s, 0, 0, 1), P10_ERR_STATE);   /* date passee */
    CHECK_EQ(p10_schedule_pin(s, 100, 0, 1), P10_OK);
    CHECK_EQ(p10_schedule_pin(s, 40, 1, 1), P10_OK);          /* insertion triee */
    CHECK_EQ(p10_schedule_pin(s, 150, 0, 0), P10_OK);
    CHECK_EQ(p10_run(s, 200, &stop), P10_OK);
    CHECK_EQ(s->edge_count, 3u);
    CHECK_EQ(s->edge[0].cycle, 40u);  CHECK_EQ(s->edge[0].pin, 1u);
    CHECK_EQ(s->edge[1].cycle, 100u); CHECK_EQ(s->edge[1].pin, 0u); CHECK_EQ(s->edge[1].level, 1u);
    CHECK_EQ(s->edge[2].cycle, 150u); CHECK_EQ(s->edge[2].level, 0u);
    {
        unsigned i;
        int rc = P10_OK;
        for (i = 0; i < P10_MAX_STIMULI + 2u; i++) {
            rc = p10_schedule_pin(s, 1000u + i, 0, 1);
            if (rc != P10_OK) { break; }
        }
        CHECK_EQ(rc, P10_ERR_FULL);
    }
    CHECK_EQ(p10_schedule_pin(s, 500, 9, 1), P10_ERR_RANGE);
    p10_destroy(s);

    /* MCLR : reset sur niveau bas de GP3 quand MCLRE = 1 */
    s = boot_sim();
    CHECK_EQ(p10_configure(s, 1, 0, 0, -1), P10_OK);
    CHECK_EQ(p10_set_pin(s, 3, 1), P10_OK);
    CHECK_EQ(s->last_reset, (unsigned)P10_RESET_POR);
    s->ram[0] = 0x66;
    CHECK_EQ(p10_set_pin(s, 3, 0), P10_OK);
    CHECK_EQ(s->last_reset, (unsigned)P10_RESET_MCLR);
    CHECK_EQ(s->pc, 0xFFu);
    CHECK_EQ(s->ram[0], 0x66u);
    p10_destroy(s);

    TEST_END("test_io");
}
