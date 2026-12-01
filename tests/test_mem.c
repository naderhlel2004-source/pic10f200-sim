/* test_mem.c - memoire de donnees, adressage direct/indirect (F07, F08). */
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
    p10sim_t *s = boot_sim();

    /* RAM generale 0x10-0x1F */
    p10_mem_write(s, 0x10, 0xAB);
    p10_mem_write(s, 0x1F, 0xCD);
    CHECK_EQ(p10_mem_read(s, 0x10), 0xABu);
    CHECK_EQ(p10_mem_read(s, 0x1F), 0xCDu);
    CHECK_EQ(s->ram[0], 0xABu);
    CHECK_EQ(s->ram[15], 0xCDu);
    CHECK_EQ(p10_mem_read(s, 0x30), 0xABu);      /* adresse sur 5 bits */

    /* Adresses 07h-0Fh : lues a 0, ecriture sans effet, evenement E03 */
    CHECK_EQ(count_ev(s, P10_EV_E03), 0u);
    p10_mem_write(s, 0x0A, 0xFF);
    CHECK_EQ(p10_mem_read(s, 0x0A), 0x00u);
    CHECK_EQ(p10_mem_read(s, 0x07), 0x00u);
    CHECK_EQ(p10_mem_read(s, 0x0F), 0x00u);
    CHECK_EQ(count_ev(s, P10_EV_E03), 4u);

    /* FSR : 5 bits utiles, bits 7:5 lus a 1 */
    p10_mem_write(s, REG_FSR, 0x12);
    CHECK_EQ(p10_mem_read(s, REG_FSR), 0xF2u);
    p10_mem_write(s, REG_FSR, 0xFF);
    CHECK_EQ(p10_mem_read(s, REG_FSR), 0xFFu);
    p10_mem_write(s, REG_FSR, 0x00);
    CHECK_EQ(p10_mem_read(s, REG_FSR), 0xE0u);

    /* Adressage indirect : INDF -> case pointee par FSR */
    p10_mem_write(s, REG_FSR, 0x12);              /* 0x12 = ram[2] */
    p10_mem_write(s, REG_INDF, 0x77);
    CHECK_EQ(s->ram[2], 0x77u);
    CHECK_EQ(p10_mem_read(s, REG_INDF), 0x77u);
    p10_mem_write(s, REG_FSR, 0x01);              /* INDF -> TMR0 */
    p10_mem_write(s, REG_INDF, 0x5A);
    CHECK_EQ(s->tmr0, 0x5Au);
    p10_mem_write(s, REG_FSR, 0x03);              /* INDF -> STATUS */
    CHECK_EQ(p10_mem_read(s, REG_INDF), s->status);

    /* FSR = 0 : INDF lit 00h, ecriture sans effet (E05) */
    p10_mem_write(s, REG_FSR, 0x00);
    CHECK_EQ(p10_mem_read(s, REG_INDF), 0x00u);
    CHECK_EQ(count_ev(s, P10_EV_E05), 0u);
    p10_mem_write(s, REG_INDF, 0x55);
    CHECK_EQ(count_ev(s, P10_EV_E05), 1u);
    CHECK_EQ(s->ram[0], 0xABu);

    /* STATUS : TO et PD non modifiables, GPWUF/Z/DC/C modifiables (E07) */
    s->status = 0x18;
    p10_mem_write(s, REG_STATUS, 0x07);
    CHECK_EQ(s->status, 0x1Fu);                   /* TO, PD conserves, C/DC/Z ecrits */
    CHECK_EQ(count_ev(s, P10_EV_E07), 1u);
    s->status = 0x18;
    p10_mem_write(s, REG_STATUS, 0x1F);           /* TO, PD inchanges : pas d'evenement */
    CHECK_EQ(s->status & 0x18u, 0x18u);
    CHECK_EQ(s->status & 0x07u, 0x07u);
    CHECK_EQ(count_ev(s, P10_EV_E07), 1u);

    /* OSCCAL : bit 0 non implemente */
    p10_mem_write(s, REG_OSCCAL, 0xFF);
    CHECK_EQ(p10_mem_read(s, REG_OSCCAL), 0xFEu);

    /* PCL : lecture = octet bas du PC ; ecriture = saut demande */
    s->pc = 0x042;
    CHECK_EQ(p10_mem_read(s, REG_PCL), 0x42u);
    p10_mem_write(s, REG_PCL, 0x99);
    CHECK_EQ(s->pc_written, 1u);
    CHECK_EQ(s->pc_target, 0x99u);

    /* GPIO : bits 7:4 lus a 0, GP3 entree seule */
    s->pc_written = 0;
    p10_mem_write(s, REG_GPIO, 0xFF);
    CHECK_EQ(s->gpio_latch, 0x07u);
    CHECK_EQ(p10_mem_read(s, REG_GPIO) & 0xF0u, 0u);

    /* OPTION et TRIS ne sont pas adressables : aucune adresse ne les modifie */
    {
        unsigned a;
        uint8_t opt = s->option, tris = s->tris;
        for (a = 0; a < 32u; a++) {
            p10_mem_write(s, (uint8_t)a, 0x00);
        }
        CHECK_EQ(s->option, opt);
        CHECK_EQ(s->tris, tris);
    }
    p10_destroy(s);
    TEST_END("test_mem");
}
