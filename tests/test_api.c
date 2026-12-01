/* test_api.c - fiabilite de l'API : arguments invalides, tampons, JSON valide
 * dans 100 % des appels, instances independantes, points d'arret, robustesse
 * face a des programmes et des stimuli aleatoires (F27-F31, NF07, V07). */
#include "test_util.h"

static char big_buf[1 << 19];                   /* la trace peut atteindre ~200 Ko */

static int all_json_ok(p10sim_t *s)
{
    char buf[16384];
    int ok = 1;
    ok &= (p10_get_state_json(s, buf, sizeof buf) == P10_OK) && json_valid(buf);
    ok &= (p10_get_trace_json(s, big_buf, sizeof big_buf) == P10_OK) && json_valid(big_buf);
    ok &= (p10_get_events_json(s, big_buf, sizeof big_buf) == P10_OK) && json_valid(big_buf);
    return ok;
}

int main(void)
{
    p10sim_t *s, *a, *b;
    char buf[8192], tiny[8];
    uint16_t w;
    uint64_t cyc;
    int stop = 0;
    unsigned i;

    /* Arguments nuls */
    CHECK_EQ(p10_step(NULL, 1, &cyc), P10_ERR_ARG);
    CHECK_EQ(p10_run(NULL, 1, &stop), P10_ERR_ARG);
    s = p10_create();
    CHECK_EQ(p10_run(s, 1, NULL), P10_ERR_ARG);
    CHECK_EQ(p10_get_state_json(NULL, buf, sizeof buf), P10_ERR_ARG);
    CHECK_EQ(p10_get_state_json(s, NULL, 10), P10_ERR_ARG);
    CHECK_EQ(p10_get_state_json(s, buf, 0), P10_ERR_ARG);
    CHECK_EQ(p10_get_trace_json(NULL, buf, sizeof buf), P10_ERR_ARG);
    CHECK_EQ(p10_get_events_json(NULL, buf, sizeof buf), P10_ERR_ARG);
    CHECK_EQ(p10_render_text(NULL, buf, sizeof buf), P10_ERR_ARG);
    CHECK_EQ(p10_clear_trace(NULL), P10_ERR_ARG);
    CHECK_EQ(p10_read_rom(NULL, 0, &w), P10_ERR_ARG);
    CHECK_EQ(p10_read_rom(s, 0, NULL), P10_ERR_ARG);
    CHECK_EQ(p10_set_breakpoint(NULL, 1), P10_ERR_ARG);
    CHECK_EQ(p10_clear_breakpoint(NULL, 1), P10_ERR_ARG);
    CHECK_EQ(p10_configure(NULL, 0, 0, 0, -1), P10_ERR_ARG);
    CHECK_EQ(p10_schedule_pin(NULL, 0, 0, 0), P10_ERR_ARG);

    /* Tampon trop petit : code dedie, tampon vide, JSON jamais tronque */
    CHECK_EQ(p10_get_state_json(s, tiny, sizeof tiny), P10_ERR_BUFFER);
    CHECK_EQ(tiny[0], 0);
    CHECK_EQ(p10_get_trace_json(s, tiny, sizeof tiny), P10_ERR_BUFFER);
    CHECK_EQ(p10_get_events_json(s, tiny, sizeof tiny), P10_ERR_BUFFER);
    CHECK_EQ(p10_render_text(s, tiny, sizeof tiny), P10_ERR_BUFFER);
    for (i = 1; i < 400u; i += 7u) {               /* toutes tailles : OK ou BUFFER */
        char small[512];
        int rc = p10_get_state_json(s, small, i);
        CHECK(rc == P10_OK || rc == P10_ERR_BUFFER);
        if (rc == P10_OK) { CHECK(json_valid(small)); } else { CHECK_EQ(small[0], 0); }
    }
    /* un tampon trop petit ne vide pas la file d'evenements */
    s->cur_pc = 0;
    p10_event(s, P10_EV_E03);
    CHECK_EQ(p10_get_events_json(s, tiny, sizeof tiny), P10_ERR_BUFFER);
    CHECK_EQ(s->ev_count, 1u);
    CHECK_EQ(p10_get_events_json(s, buf, sizeof buf), P10_OK);
    CHECK_EQ(s->ev_count, 0u);

    /* Etat JSON : champs de F21 */
    CHECK_EQ(p10_get_state_json(s, buf, sizeof buf), P10_OK);
    CHECK(json_valid(buf));
    {
        static const char *const keys[] = { "api_version", "cycles", "pc", "w", "status", "fsr",
            "tmr0", "option", "tris", "osccal", "gpio_pins", "gpio_latch", "flags", "stack",
            "ram", "sleeping", "config", "breakpoints" };
        for (i = 0; i < sizeof keys / sizeof keys[0]; i++) {
            char k[40];
            sprintf(k, "\"%s\":", keys[i]);
            CHECK(strstr(buf, k) != NULL);
        }
    }
    CHECK_EQ(p10_render_text(s, buf, sizeof buf), P10_OK);
    CHECK(strstr(buf, "GP0 |") != NULL && strstr(buf, "RAM") != NULL && strstr(buf, "Pile") != NULL);

    /* Messages d'erreur et version */
    for (i = 0; i <= P10_ERR_FULL + 1u; i++) {
        CHECK(p10_strerror((int)i) != NULL && p10_strerror((int)i)[0] != '\0');
    }
    CHECK(strcmp(p10_strerror(P10_OK), "succes") == 0);
    CHECK(strcmp(p10_version(), "1.0.0") == 0);
    CHECK_EQ(p10_schema_version(), 1u);

    /* Points d'arret */
    p10_destroy(s);
    s = boot_sim();
    {
        const unsigned prog[] = { I_NOP, I_NOP, I_NOP, I_MOVLW(0x77), I_NOP, I_NOP };
        put_prog(s, prog, 6);
    }
    CHECK_EQ(p10_set_breakpoint(s, 3), P10_OK);
    CHECK_EQ(p10_set_breakpoint(s, 3), P10_OK);           /* doublon sans effet */
    CHECK_EQ(s->bp_count, 1u);
    CHECK_EQ(p10_run(s, 1000, &stop), P10_OK);
    CHECK_EQ(stop, P10_STOP_BREAKPOINT);
    CHECK_EQ(s->pc, 3u);                                   /* arret avant l'instruction */
    CHECK_EQ(s->w, 0xFEu);                                 /* MOVLW pas encore execute */
    CHECK_EQ(p10_step(s, 1, &cyc), P10_OK);
    CHECK_EQ(s->w, 0x77u);
    CHECK_EQ(p10_clear_breakpoint(s, 3), P10_OK);
    CHECK_EQ(s->bp_count, 0u);
    CHECK_EQ(p10_set_breakpoint(s, 256), P10_ERR_RANGE);
    for (i = 0; i < P10_MAX_BREAKPOINTS; i++) { CHECK_EQ(p10_set_breakpoint(s, i), P10_OK); }
    CHECK_EQ(p10_set_breakpoint(s, 100), P10_ERR_FULL);
    p10_destroy(s);

    /* Limite de cycles : p10_run(0) ne fait rien */
    s = boot_sim();
    s->rom[0] = (uint16_t)I_NOP;
    CHECK_EQ(p10_run(s, 0, &stop), P10_OK);
    CHECK_EQ(stop, P10_STOP_CYCLES);
    CHECK_EQ(s->pc, 0u);
    p10_destroy(s);

    /* Deux instances alternees n'interferent pas (F27) */
    a = boot_sim();
    b = boot_sim();
    a->rom[0] = (uint16_t)I_MOVLW(0x11);
    a->rom[1] = (uint16_t)I_MOVWF(0x10);
    b->rom[0] = (uint16_t)I_MOVLW(0x22);
    b->rom[1] = (uint16_t)I_MOVWF(0x10);
    CHECK_EQ(p10_step(a, 1, NULL), P10_OK);
    CHECK_EQ(p10_step(b, 1, NULL), P10_OK);
    CHECK_EQ(p10_set_pin(a, 0, 1), P10_OK);
    CHECK_EQ(p10_step(a, 1, NULL), P10_OK);
    CHECK_EQ(p10_step(b, 1, NULL), P10_OK);
    CHECK_EQ(a->ram[0], 0x11u);
    CHECK_EQ(b->ram[0], 0x22u);
    CHECK_EQ(a->w, 0x11u);
    CHECK_EQ(b->w, 0x22u);
    CHECK_EQ(p10_pin_levels(a), 0x01u);
    CHECK_EQ(p10_pin_levels(b), 0x00u);
    p10_destroy(a);
    p10_destroy(b);

    /* Robustesse : programmes, broches et stimuli aleatoires. Le JSON reste
     * valide dans 100 % des appels ; aucun plantage (a executer aussi sous
     * ASan/UBSan et valgrind). */
    {
        unsigned seed = 2026u, run;
        for (run = 0; run < 200u; run++) {
            p10sim_t *f = p10_create();
            unsigned k;
            for (k = 0; k < 256u; k++) {
                seed = seed * 1664525u + 1013904223u;
                f->rom[k] = (uint16_t)((seed >> 12) & 0x0FFFu);
            }
            seed = seed * 1664525u + 1013904223u;
            (void)p10_configure(f, (int)(seed & 1u), (int)((seed >> 1) & 1u),
                                (seed >> 2) % 500u, -1);
            for (k = 0; k < 8u; k++) {
                seed = seed * 1664525u + 1013904223u;
                (void)p10_schedule_pin(f, (seed >> 8) % 3000u, (int)(seed & 3u),
                                       (int)((seed >> 4) % 3u) - 1);
            }
            seed = seed * 1664525u + 1013904223u;
            (void)p10_set_breakpoint(f, (seed >> 4) & 0xFFu);
            for (k = 0; k < 6u; k++) {
                (void)p10_run(f, 2000, &stop);
                (void)p10_step(f, 50, NULL);
                seed = seed * 1664525u + 1013904223u;
                (void)p10_set_pin(f, (int)(seed & 3u), (int)((seed >> 3) % 3u) - 1);
                if (!all_json_ok(f)) { CHECK(0); break; }
            }
            (void)p10_render_text(f, buf, sizeof buf);
            p10_destroy(f);
        }
        CHECK(1);
    }
    TEST_END("test_api");
}
