/* test_events.c - catalogue d'evenements E01 a E09 (F22, V09). Chaque evenement
 * est declenche par un programme de test dedie. */
#include "test_util.h"

static unsigned count_ev(const p10sim_t *s, int id)
{
    unsigned i, n = 0;
    for (i = 0; i < s->ev_count; i++) {
        if (s->ev[i].id == id) { n++; }
    }
    return n;
}

static void check_json(p10sim_t *s, const char *id, const char *sev)
{
    char buf[4096];
    char key[32];
    CHECK_EQ(p10_get_events_json(s, buf, sizeof buf), P10_OK);
    CHECK(json_valid(buf));
    sprintf(key, "\"id\":\"%s\"", id);
    CHECK(strstr(buf, key) != NULL);
    sprintf(key, "\"severity\":\"%s\"", sev);
    CHECK(strstr(buf, key) != NULL);
    CHECK(strstr(buf, "\"cycle\":") != NULL);
    CHECK(strstr(buf, "\"pc\":\"0x") != NULL);
    CHECK_EQ(s->ev_count, 0u);                            /* file videe */
    CHECK_EQ(p10_get_events_json(s, buf, sizeof buf), P10_OK);
    CHECK(strstr(buf, "\"events\":[]") != NULL);
}

int main(void)
{
    p10sim_t *s;
    int stop = 0;

    /* E01 : plus de 2 CALL imbriques */
    s = boot_sim();
    s->rom[0] = (uint16_t)I_CALL(0x10);
    s->rom[0x10] = (uint16_t)I_CALL(0x20);
    s->rom[0x20] = (uint16_t)I_CALL(0x30);
    s->rom[0x30] = (uint16_t)I_RETLW(0x11);
    CHECK_EQ(p10_step(s, 3, NULL), P10_OK);
    CHECK_EQ(count_ev(s, P10_EV_E01), 1u);
    CHECK_EQ(s->stack_count, 2u);
    CHECK_EQ(s->stack[0], 0x021u);                        /* les 2 plus recentes */
    CHECK_EQ(s->stack[1], 0x011u);
    CHECK_EQ(p10_step(s, 1, NULL), P10_OK);               /* RETLW */
    CHECK_EQ(s->pc, 0x021u);
    check_json(s, "E01", "warning");
    p10_destroy(s);

    /* E02 : RETLW sur pile vide */
    s = boot_sim();
    s->rom[0] = (uint16_t)I_RETLW(0x00);
    CHECK_EQ(p10_step(s, 1, NULL), P10_OK);
    CHECK_EQ(count_ev(s, P10_EV_E02), 1u);
    check_json(s, "E02", "warning");
    p10_destroy(s);

    /* E03 : adresse non implementee 08h */
    s = boot_sim();
    s->w = 0x55;
    s->rom[0] = (uint16_t)I_MOVF(0x08, 0);
    CHECK_EQ(p10_step(s, 1, NULL), P10_OK);
    CHECK_EQ(s->w, 0x00u);
    CHECK_EQ(count_ev(s, P10_EV_E03), 1u);
    check_json(s, "E03", "warning");
    p10_destroy(s);

    /* E04 : repli du PC au-dela de 256 mots (GOTO 0x100) */
    s = boot_sim();
    s->rom[0] = (uint16_t)I_GOTO(0x100);
    CHECK_EQ(p10_step(s, 1, NULL), P10_OK);
    CHECK_EQ(s->pc, 0x100u);
    CHECK_EQ(count_ev(s, P10_EV_E04), 0u);
    CHECK_EQ(p10_step(s, 1, NULL), P10_OK);               /* repli a 0x000 */
    CHECK_EQ(count_ev(s, P10_EV_E04), 1u);
    check_json(s, "E04", "warning");
    p10_destroy(s);

    /* E04 aussi quand le PC deborde apres 0xFF (hors vecteur de reset) */
    s = boot_sim();
    s->pc = 0xFF;
    s->rom[0xFF] = (uint16_t)I_NOP;
    CHECK_EQ(p10_step(s, 2, NULL), P10_OK);
    CHECK_EQ(count_ev(s, P10_EV_E04), 1u);
    p10_destroy(s);

    /* Le passage normal 0xFF -> 0x000 au reset n'emet pas d'evenement */
    s = p10_create();
    CHECK_EQ(p10_step(s, 3, NULL), P10_OK);
    CHECK_EQ(count_ev(s, P10_EV_E04), 0u);
    p10_destroy(s);

    /* E05 : ecriture via INDF avec FSR = 0 */
    s = boot_sim();
    s->rom[0] = (uint16_t)I_MOVWF(REG_INDF);
    CHECK_EQ(p10_step(s, 1, NULL), P10_OK);
    CHECK_EQ(count_ev(s, P10_EV_E05), 1u);
    check_json(s, "E05", "info");
    p10_destroy(s);

    /* E06 : ecriture de GP3 (entree seule) */
    s = boot_sim();
    {
        const unsigned prog[] = { I_MOVLW(0x08), I_MOVWF(REG_GPIO) };
        put_prog(s, prog, 2);
    }
    CHECK_EQ(p10_step(s, 2, NULL), P10_OK);
    CHECK_EQ(count_ev(s, P10_EV_E06), 1u);
    check_json(s, "E06", "info");
    p10_destroy(s);

    /* E07 : ecriture de bits non modifiables de STATUS (TO, PD) */
    s = boot_sim();
    {
        const unsigned prog[] = { I_MOVLW(0x00), I_MOVWF(REG_STATUS) };
        put_prog(s, prog, 2);
    }
    CHECK_EQ(p10_step(s, 2, NULL), P10_OK);
    CHECK_EQ(count_ev(s, P10_EV_E07), 1u);
    CHECK_EQ(s->status & 0x18u, 0x18u);
    check_json(s, "E07", "info");
    p10_destroy(s);

    /* E08 : mot d'instruction non defini (execute comme NOP) */
    s = boot_sim();
    s->rom[0] = 0x001u;
    s->rom[1] = (uint16_t)I_MOVLW(0x42);
    CHECK_EQ(p10_step(s, 2, NULL), P10_OK);
    CHECK_EQ(count_ev(s, P10_EV_E08), 1u);
    CHECK_EQ(s->w, 0x42u);                                /* l'execution continue */
    check_json(s, "E08", "error");
    p10_destroy(s);

    /* E09 : boucle sans fin (saut sur soi-meme) ; p10_run s'arrete */
    s = boot_sim();
    s->rom[0] = (uint16_t)I_GOTO(0);
    CHECK_EQ(p10_run(s, 1000000, &stop), P10_OK);
    CHECK_EQ(stop, P10_STOP_LOOP);
    CHECK_EQ(count_ev(s, P10_EV_E09), 1u);
    CHECK(s->cycles < 100u);
    check_json(s, "E09", "info");
    p10_destroy(s);

    /* Evenements : horodatage et adresse de l'instruction fautive */
    s = boot_sim();
    {
        const unsigned prog[] = { I_NOP, I_NOP, I_MOVF(0x09, 0) };
        put_prog(s, prog, 3);
    }
    CHECK_EQ(p10_step(s, 3, NULL), P10_OK);
    CHECK_EQ(s->ev_count, 1u);
    CHECK_EQ(s->ev[0].pc, 0x002u);
    CHECK_EQ(s->ev[0].cycle, 3u);
    p10_destroy(s);

    TEST_END("test_events");
}
