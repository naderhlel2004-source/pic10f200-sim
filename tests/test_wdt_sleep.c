/* test_wdt_sleep.c - WDT, CLRWDT, SLEEP, causes de reset, reveil (F17-F19, V05). */
#include "test_util.h"

static void load_loop(p10sim_t *s)
{
    s->rom[0] = (uint16_t)I_GOTO(0);
}

int main(void)
{
    p10sim_t *s;
    int stop = 0;

    /* WDT desactive par defaut : aucun reset */
    s = boot_sim();
    load_loop(s);
    CHECK_EQ(p10_run(s, 200000, &stop), P10_OK);
    CHECK_EQ(s->last_reset, (unsigned)P10_RESET_POR);
    p10_destroy(s);

    /* Periode nominale : 18 ms = 18000 cycles a 4 MHz (prediviseur 1:1).
     * Apres un reset OPTION = 0xFF : prediviseur 1:128 sur le WDT (2,3 s). */
    s = p10_create();
    CHECK_EQ(p10_wdt_threshold(s), 18000u * 128u);
    {
        const unsigned prog[] = { I_MOVLW(0xC8), I_OPTION, I_GOTO(2) };   /* PSA = 1, 1:1 */
        put_prog(s, prog, 3);
    }
    CHECK_EQ(p10_configure(s, 0, 1, 0, -1), P10_OK);
    CHECK_EQ(p10_reset(s, P10_RESET_POR), P10_OK);
    CHECK_EQ(p10_run(s, 17990, &stop), P10_OK);
    CHECK_EQ(s->last_reset, (unsigned)P10_RESET_POR);   /* pas encore */
    CHECK_EQ(p10_run(s, 20, &stop), P10_OK);
    CHECK_EQ(s->last_reset, (unsigned)P10_RESET_WDT);
    CHECK_EQ(s->status & ST_TO, 0u);                    /* WDT : TO = 0 */
    CHECK(s->cycles >= 18000u && s->cycles <= 18030u);
    p10_destroy(s);

    /* Periode parametrable et prediviseur 1:128 : environ 2,3 s */
    s = p10_create();
    {
        const unsigned prog[] = { I_MOVLW(0xDF), I_OPTION, I_GOTO(2) };  /* PSA = 1, 1:128 */
        put_prog(s, prog, 3);
    }
    CHECK_EQ(p10_configure(s, 0, 1, 100, -1), P10_OK);
    CHECK_EQ(p10_reset(s, P10_RESET_POR), P10_OK);
    CHECK_EQ(p10_run(s, 12700, &stop), P10_OK);          /* 100 x 128 = 12800 */
    CHECK_EQ(s->last_reset, (unsigned)P10_RESET_POR);
    CHECK_EQ(p10_run(s, 200, &stop), P10_OK);
    CHECK_EQ(s->last_reset, (unsigned)P10_RESET_WDT);
    p10_destroy(s);

    /* CLRWDT empeche le debordement */
    s = p10_create();
    {
        const unsigned prog[] = { I_MOVLW(0xC8), I_OPTION, I_CLRWDT, I_GOTO(2) };
        put_prog(s, prog, 4);
    }
    CHECK_EQ(p10_configure(s, 0, 1, 100, -1), P10_OK);
    CHECK_EQ(p10_reset(s, P10_RESET_POR), P10_OK);
    CHECK_EQ(p10_run(s, 10000, &stop), P10_OK);
    CHECK_EQ(s->last_reset, (unsigned)P10_RESET_POR);
    CHECK_EQ(s->status & 0x18u, 0x18u);
    p10_destroy(s);

    /* SLEEP : TO = 1, PD = 0 ; sans cause de reveil, p10_run s'arrete */
    s = boot_sim();
    s->rom[0] = (uint16_t)I_SLEEP;
    CHECK_EQ(p10_step(s, 1, NULL), P10_OK);
    CHECK_EQ(s->sleeping, 1u);
    CHECK_EQ(s->status & 0x18u, ST_TO);
    CHECK_EQ(p10_run(s, 1000, &stop), P10_OK);
    CHECK_EQ(stop, P10_STOP_SLEEP);
    p10_destroy(s);

    /* Reveil par le WDT : TO = 0, PD = 0, reset */
    s = p10_create();
    {
        const unsigned prog[] = { I_MOVLW(0xC8), I_OPTION, I_SLEEP };
        put_prog(s, prog, 3);
    }
    CHECK_EQ(p10_configure(s, 0, 1, 100, -1), P10_OK);
    CHECK_EQ(p10_reset(s, P10_RESET_POR), P10_OK);
    CHECK_EQ(p10_step(s, 4, NULL), P10_OK);              /* calibration, MOVLW, OPTION, SLEEP */
    CHECK_EQ(s->sleeping, 1u);
    {
        unsigned guard = 0;
        while (s->sleeping && guard < 1000u) {
            CHECK_EQ(p10_step(s, 1, NULL), P10_OK);
            guard++;
        }
        CHECK(guard < 1000u);
    }
    CHECK_EQ(s->last_reset, (unsigned)P10_RESET_WDT);
    CHECK_EQ(s->status & 0x18u, 0u);                      /* TO = 0, PD = 0 */
    CHECK_EQ(s->pc, 0xFFu);
    CHECK(s->cycles >= 100u);
    /* en SLEEP, p10_run avance directement jusqu'au debordement du WDT */
    CHECK_EQ(p10_run(s, 150, &stop), P10_OK);
    p10_destroy(s);

    /* Reveil sur changement de broche (OPTION<7> = 0) : reset avec GPWUF = 1 */
    s = boot_sim();
    {
        const unsigned prog[] = { I_MOVLW(0x7F), I_OPTION, I_SLEEP };
        put_prog(s, prog, 3);
    }
    CHECK_EQ(p10_step(s, 3, NULL), P10_OK);
    CHECK_EQ(s->sleeping, 1u);
    CHECK_EQ(p10_set_pin(s, 2, 1), P10_OK);               /* GP2 : pas de reveil */
    CHECK_EQ(s->sleeping, 1u);
    CHECK_EQ(p10_set_pin(s, 0, 1), P10_OK);               /* GP0 : reveil */
    CHECK_EQ(s->sleeping, 0u);
    CHECK_EQ(s->status & ST_GPWUF, ST_GPWUF);
    CHECK_EQ(s->status & 0x18u, ST_TO);                   /* TO = 1, PD = 0 */
    CHECK_EQ(s->pc, 0xFFu);
    p10_destroy(s);

    /* Reveil desactive (OPTION<7> = 1) : le circuit reste endormi */
    s = boot_sim();
    s->rom[0] = (uint16_t)I_SLEEP;
    CHECK_EQ(p10_step(s, 1, NULL), P10_OK);
    CHECK_EQ(p10_set_pin(s, 0, 1), P10_OK);
    CHECK_EQ(s->sleeping, 1u);
    p10_destroy(s);

    /* Stimulus date pendant SLEEP : p10_run avance l'horloge jusqu'au reveil */
    s = boot_sim();
    {
        const unsigned prog[] = { I_MOVLW(0x7F), I_OPTION, I_SLEEP };
        put_prog(s, prog, 3);
    }
    CHECK_EQ(p10_schedule_pin(s, 500, 1, 1), P10_OK);
    CHECK_EQ(p10_run(s, 2000, &stop), P10_OK);
    CHECK(s->cycles >= 500u);
    CHECK_EQ(s->edge_count >= 1u, 1u);
    CHECK_EQ(s->edge[0].cycle, 500u);
    p10_destroy(s);

    /* MCLR pendant SLEEP : TO = 1, PD = 0 */
    s = boot_sim();
    s->rom[0] = (uint16_t)I_SLEEP;
    CHECK_EQ(p10_step(s, 1, NULL), P10_OK);
    CHECK_EQ(p10_reset(s, P10_RESET_MCLR), P10_OK);
    CHECK_EQ(s->status & 0x18u, ST_TO);
    CHECK_EQ(s->sleeping, 0u);
    p10_destroy(s);

    TEST_END("test_wdt_sleep");
}
