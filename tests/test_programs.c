/* test_programs.c - programmes de reference assembles avec gpasm (V01, V04,
 * V05, V06). Les valeurs attendues sont calculees a la main a partir de la
 * table des cycles de l'annexe A, independamment du simulateur. */
#include "test_util.h"

static const char *hexdir = "examples/hex";

static p10sim_t *load(const char *name)
{
    char path[512];
    p10sim_t *s = p10_create();
    snprintf(path, sizeof path, "%s/%s", hexdir, name);
    if (p10_load_hex(s, path) != P10_OK) {
        fprintf(stderr, "impossible de charger %s\n", path);
        exit(2);
    }
    return s;
}

static void test_blink(void)
{
    p10sim_t *s = load("blink.hex");
    int stop = 0;
    /* Temporisation D : CALL 2 + MOVLW 1 + MOVWF 1 + 9*(DECFSZ 1 + GOTO 2)
     * + DECFSZ(saut) 2 + RETLW 2 = 35 cycles. */
    const unsigned D = 2u + 1u + 1u + 9u * 3u + 2u + 2u;
    const unsigned high = D + 1u;                 /* + BCF */
    const unsigned low = D + 2u + 1u;             /* + GOTO + BSF */
    unsigned i;
    uint64_t expected;

    CHECK_EQ(D, 35u);
    CHECK_EQ(s->cfg_wdte, 0u);
    CHECK_EQ(s->cfg_mclre, 0u);
    CHECK_EQ(p10_run(s, 2000, &stop), P10_OK);
    CHECK_EQ(stop, P10_STOP_CYCLES);
    CHECK(s->edge_count >= 20u);
    /* calibration + MOVLW + OPTION + MOVLW + TRIS + BSF = 6 cycles */
    expected = 6u;
    for (i = 0; i < 20u && i < s->edge_count; i++) {
        CHECK_EQ(s->edge[i].pin, 0u);
        CHECK_EQ(s->edge[i].level, (i % 2u == 0u) ? 1u : 0u);
        CHECK_EQ(s->edge[i].cycle, expected);
        expected += (i % 2u == 0u) ? high : low;
    }
    /* periode totale 74 cycles = 74 us a 4 MHz */
    CHECK_EQ(high + low, 74u);
    p10_destroy(s);
}

static void test_indf(void)
{
    p10sim_t *s = load("indf.hex");
    int stop = 0;
    unsigned i;
    CHECK_EQ(p10_run(s, 100000, &stop), P10_OK);
    CHECK_EQ(stop, P10_STOP_LOOP);
    for (i = 0; i < P10_RAM_BYTES; i++) {
        CHECK_EQ(s->ram[i], 0x10u + i);
    }
    CHECK_EQ(p10_mem_read(s, REG_FSR), 0xE0u);            /* FSR a boucle a 0 */
    p10_destroy(s);
}

static void test_stack(void)
{
    p10sim_t *s = load("stack.hex");
    int stop = 0;
    unsigned i, e01 = 0, e02 = 0;
    CHECK_EQ(p10_run(s, 1000, &stop), P10_OK);
    CHECK_EQ(stop, P10_STOP_LOOP);
    CHECK_EQ(s->ram[0], 0x07u);
    CHECK_EQ(s->stack_count, 0u);                          /* appels equilibres */
    for (i = 0; i < s->ev_count; i++) {
        e01 += (s->ev[i].id == P10_EV_E01);
        e02 += (s->ev[i].id == P10_EV_E02);
    }
    CHECK_EQ(e01 + e02, 0u);
    p10_destroy(s);
}

static void test_timer_poll(void)
{
    p10sim_t *s = load("timer_poll.hex");
    int stop = 0;
    /* CLRF TMR0 termine au cycle 6. Incrementation inhibee 2 cycles, puis un
     * increment tous les 2 cycles : TMR0 = 0x80 apres 6 + 2 + 256 = 264
     * cycles. BTFSS (cycles 264-265, saut) puis BSF (266-267). */
    CHECK_EQ(p10_run(s, 2000, &stop), P10_OK);
    CHECK_EQ(stop, P10_STOP_LOOP);
    CHECK_EQ(s->edge_count, 1u);
    CHECK_EQ(s->edge[0].cycle, 267u);
    CHECK_EQ(s->edge[0].pin, 0u);
    CHECK_EQ(s->edge[0].level, 1u);
    CHECK(s->tmr0 >= 0x80u);
    p10_destroy(s);
}

static void test_sleep_wdt(void)
{
    p10sim_t *s = load("sleep_wdt.hex");
    int stop = 0;
    CHECK_EQ(s->cfg_wdte, 1u);                            /* bit WDTE du fichier HEX */
    CHECK_EQ(p10_run(s, 20000, &stop), P10_OK);
    /* GP0 monte au cycle 6 ; SLEEP au cycle 7 efface le WDT ; debordement
     * 18000 cycles plus tard (7 + 18000) : reset, TRIS repasse GP0 en entree
     * (niveau 0). Le verrou GPIO est conserve : au TRIS suivant (cycle 18012),
     * GP0 reprend la valeur du verrou (1). */
    CHECK_EQ(s->edge_count, 3u);
    CHECK_EQ(s->edge[0].cycle, 6u);     CHECK_EQ(s->edge[0].level, 1u);
    CHECK_EQ(s->edge[1].cycle, 18007u); CHECK_EQ(s->edge[1].level, 0u);
    CHECK_EQ(s->edge[2].cycle, 18012u); CHECK_EQ(s->edge[2].level, 1u);
    CHECK_EQ(s->last_reset, (unsigned)P10_RESET_WDT);
    CHECK_EQ(s->status & ST_GPWUF, 0u);
    p10_destroy(s);
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        hexdir = argv[1];
    }
    test_blink();
    test_indf();
    test_stack();
    test_timer_poll();
    test_sleep_wdt();
    TEST_END("test_programs");
}
