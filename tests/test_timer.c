/* test_timer.c - TMR0 temporisateur, prediviseur 1:2 a 1:256, ecriture de TMR0,
 * mode compteur sur T0CKI (F15, F16, V05). */
#include "test_util.h"

/* MOVLW opt ; OPTION ; CLRF TMR0 ; GOTO 3, puis n pas de GOTO (2 cycles). */
static unsigned tmr0_after(unsigned opt, unsigned n)
{
    p10sim_t *s = boot_sim();
    unsigned v;
    const unsigned prog[] = { I_MOVLW(opt), I_OPTION, I_CLRF(REG_TMR0), I_GOTO(3) };
    put_prog(s, prog, 4);
    (void)p10_step(s, 3, NULL);
    (void)p10_step(s, n, NULL);
    v = s->tmr0;
    p10_destroy(s);
    return v;
}

int main(void)
{
    unsigned ps;
    p10sim_t *s;

    /* Prediviseur affecte a TMR0 : un increment tous les 2^(ps+1) cycles.
     * L'ecriture de TMR0 (CLRF) inhibe l'incrementation pendant 2 cycles :
     * la premiere instruction GOTO (2 cycles) est donc ignoree. */
    for (ps = 0; ps < 8u; ps++) {
        unsigned rate = 2u << ps;
        unsigned n = 3u * rate + 7u;
        unsigned expected = ((2u * n - 2u) / rate) & 0xFFu;
        CHECK_EQ(tmr0_after(0xC0u | ps, n), expected);
    }

    /* Prediviseur affecte au WDT (PSA = 1) : TMR0 compte chaque cycle */
    for (ps = 0; ps < 8u; ps++) {
        unsigned n = 20u + ps;
        CHECK_EQ(tmr0_after(0xC8u | ps, n), (2u * n - 2u) & 0xFFu);
    }

    /* Mode compteur (T0CS = 1) : l'horloge interne est sans effet */
    s = boot_sim();
    s->rom[0] = (uint16_t)I_GOTO(0);
    CHECK_EQ(p10_step(s, 100, NULL), P10_OK);
    CHECK_EQ(s->tmr0, 0u);                        /* reset : OPTION = 0xFF, T0CS = 1 */
    /* front descendant (T0SE = 1) : 3 impulsions = 3 incrementations */
    {
        int i;
        for (i = 0; i < 3; i++) {
            CHECK_EQ(p10_set_pin(s, 2, 1), P10_OK);
            CHECK_EQ(p10_set_pin(s, 2, 0), P10_OK);
        }
    }
    CHECK_EQ(s->tmr0, 3u);
    p10_destroy(s);

    /* front montant (T0SE = 0) avec prediviseur 1:2 : OPTION = 0xE0 */
    s = boot_sim();
    s->option = 0xE0;
    {
        int i;
        for (i = 0; i < 4; i++) {
            CHECK_EQ(p10_set_pin(s, 2, 1), P10_OK);
            CHECK_EQ(p10_set_pin(s, 2, 0), P10_OK);
        }
    }
    CHECK_EQ(s->tmr0, 2u);
    p10_destroy(s);

    /* Ecrire TMR0 : incrementation inhibee 2 cycles (PSA = 1, T0CS = 0) */
    s = boot_sim();
    {
        const unsigned prog[] = { I_MOVLW(0xC8), I_OPTION, I_MOVLW(0x50), I_MOVWF(REG_TMR0),
                                  I_NOP, I_NOP, I_NOP, I_NOP };
        put_prog(s, prog, 8);
    }
    CHECK_EQ(p10_step(s, 4, NULL), P10_OK);
    CHECK_EQ(s->tmr0, 0x50u);
    CHECK_EQ(p10_step(s, 1, NULL), P10_OK); CHECK_EQ(s->tmr0, 0x50u);
    CHECK_EQ(p10_step(s, 1, NULL), P10_OK); CHECK_EQ(s->tmr0, 0x50u);
    CHECK_EQ(p10_step(s, 1, NULL), P10_OK); CHECK_EQ(s->tmr0, 0x51u);
    CHECK_EQ(p10_step(s, 1, NULL), P10_OK); CHECK_EQ(s->tmr0, 0x52u);
    p10_destroy(s);

    /* Ecrire TMR0 remet le prediviseur a zero (prediviseur sur TMR0) */
    s = boot_sim();
    {
        const unsigned prog[] = { I_MOVLW(0xC1), I_OPTION, I_CLRF(REG_TMR0), I_NOP, I_NOP,
                                  I_NOP, I_NOP, I_MOVWF(REG_TMR0) };
        put_prog(s, prog, 8);
    }
    CHECK_EQ(p10_step(s, 7, NULL), P10_OK);       /* 1:4 : 2 cycles inhibes + 2 comptes */
    CHECK_EQ(s->presc, 2u);
    CHECK_EQ(p10_step(s, 1, NULL), P10_OK);
    CHECK_EQ(s->presc, 0u);
    p10_destroy(s);

    TEST_END("test_timer");
}
