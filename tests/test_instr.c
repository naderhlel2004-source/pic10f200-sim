/* test_instr.c - les 33 instructions : opcode (via desassemblage), resultat,
 * indicateurs et cycles (F03, F04, F09, V01, V06). Annexe A du cahier. */
#include "test_util.h"

#define F_C(s)  (((s)->status & ST_C)  ? 1u : 0u)
#define F_DC(s) (((s)->status & ST_DC) ? 1u : 0u)
#define F_Z(s)  (((s)->status & ST_Z)  ? 1u : 0u)
#define R0 0x10u            /* premiere case de RAM */

/* Execute `word` avec W, RAM[0x10] et indicateurs choisis. */
static p10sim_t *setup(unsigned w, unsigned ram0, unsigned c_in)
{
    p10sim_t *s = boot_sim();
    s->w = (uint8_t)w;
    s->ram[0] = (uint8_t)ram0;
    s->status = (uint8_t)(0x18u | (c_in ? ST_C : 0u));
    return s;
}

static void test_arith(void)
{
    p10sim_t *s;

    s = setup(0x0F, 0x01, 0);                     /* ADDWF f,W */
    CHECK_EQ(exec_word(s, I_ADDWF(R0, 0)), 1u);
    CHECK_EQ(s->w, 0x10u); CHECK_EQ(s->ram[0], 0x01u);
    CHECK_EQ(F_C(s), 0u); CHECK_EQ(F_DC(s), 1u); CHECK_EQ(F_Z(s), 0u);
    p10_destroy(s);

    s = setup(0xFF, 0x01, 0);                     /* ADDWF f,F : retenue */
    CHECK_EQ(exec_word(s, I_ADDWF(R0, 1)), 1u);
    CHECK_EQ(s->ram[0], 0x00u); CHECK_EQ(s->w, 0xFFu);
    CHECK_EQ(F_C(s), 1u); CHECK_EQ(F_DC(s), 1u); CHECK_EQ(F_Z(s), 1u);
    p10_destroy(s);

    s = setup(0x03, 0x05, 0);                     /* SUBWF : 5 - 3 */
    CHECK_EQ(exec_word(s, I_SUBWF(R0, 0)), 1u);
    CHECK_EQ(s->w, 0x02u); CHECK_EQ(F_C(s), 1u); CHECK_EQ(F_DC(s), 1u); CHECK_EQ(F_Z(s), 0u);
    p10_destroy(s);

    s = setup(0x05, 0x03, 1);                     /* SUBWF : 3 - 5 (emprunt) */
    CHECK_EQ(exec_word(s, I_SUBWF(R0, 0)), 1u);
    CHECK_EQ(s->w, 0xFEu); CHECK_EQ(F_C(s), 0u); CHECK_EQ(F_DC(s), 0u); CHECK_EQ(F_Z(s), 0u);
    p10_destroy(s);

    s = setup(0x05, 0x05, 0);                     /* SUBWF : 5 - 5 */
    CHECK_EQ(exec_word(s, I_SUBWF(R0, 1)), 1u);
    CHECK_EQ(s->ram[0], 0x00u); CHECK_EQ(F_C(s), 1u); CHECK_EQ(F_DC(s), 1u); CHECK_EQ(F_Z(s), 1u);
    p10_destroy(s);

    s = setup(0x01, 0x10, 0);                     /* SUBWF : emprunt entre quartets */
    CHECK_EQ(exec_word(s, I_SUBWF(R0, 0)), 1u);
    CHECK_EQ(s->w, 0x0Fu); CHECK_EQ(F_C(s), 1u); CHECK_EQ(F_DC(s), 0u);
    p10_destroy(s);

    s = setup(0, 0xFF, 0);                        /* INCF */
    CHECK_EQ(exec_word(s, I_INCF(R0, 1)), 1u);
    CHECK_EQ(s->ram[0], 0x00u); CHECK_EQ(F_Z(s), 1u); CHECK_EQ(F_C(s), 0u);
    p10_destroy(s);

    s = setup(0, 0x00, 0);                        /* DECF */
    CHECK_EQ(exec_word(s, I_DECF(R0, 0)), 1u);
    CHECK_EQ(s->w, 0xFFu); CHECK_EQ(s->ram[0], 0x00u); CHECK_EQ(F_Z(s), 0u);
    p10_destroy(s);
    s = setup(0, 0x01, 0);
    CHECK_EQ(exec_word(s, I_DECF(R0, 1)), 1u);
    CHECK_EQ(s->ram[0], 0x00u); CHECK_EQ(F_Z(s), 1u);
    p10_destroy(s);
}

static void test_logic(void)
{
    p10sim_t *s;

    s = setup(0xF0, 0x3C, 0);                     /* ANDWF */
    CHECK_EQ(exec_word(s, I_ANDWF(R0, 0)), 1u);
    CHECK_EQ(s->w, 0x30u); CHECK_EQ(F_Z(s), 0u);
    p10_destroy(s);
    s = setup(0x0F, 0xF0, 0);
    CHECK_EQ(exec_word(s, I_ANDWF(R0, 1)), 1u);
    CHECK_EQ(s->ram[0], 0x00u); CHECK_EQ(F_Z(s), 1u);
    p10_destroy(s);

    s = setup(0xF0, 0x0F, 0);                     /* IORWF */
    CHECK_EQ(exec_word(s, I_IORWF(R0, 0)), 1u);
    CHECK_EQ(s->w, 0xFFu); CHECK_EQ(F_Z(s), 0u);
    p10_destroy(s);
    s = setup(0, 0, 0);
    CHECK_EQ(exec_word(s, I_IORWF(R0, 1)), 1u);
    CHECK_EQ(F_Z(s), 1u);
    p10_destroy(s);

    s = setup(0xFF, 0xFF, 0);                     /* XORWF */
    CHECK_EQ(exec_word(s, I_XORWF(R0, 0)), 1u);
    CHECK_EQ(s->w, 0x00u); CHECK_EQ(F_Z(s), 1u);
    p10_destroy(s);

    s = setup(0, 0x0F, 0);                        /* COMF */
    CHECK_EQ(exec_word(s, I_COMF(R0, 0)), 1u);
    CHECK_EQ(s->w, 0xF0u); CHECK_EQ(F_Z(s), 0u);
    p10_destroy(s);
    s = setup(0, 0xFF, 0);
    CHECK_EQ(exec_word(s, I_COMF(R0, 1)), 1u);
    CHECK_EQ(s->ram[0], 0x00u); CHECK_EQ(F_Z(s), 1u);
    p10_destroy(s);

    s = setup(0x12, 0x00, 0);                     /* MOVF */
    CHECK_EQ(exec_word(s, I_MOVF(R0, 0)), 1u);
    CHECK_EQ(s->w, 0x00u); CHECK_EQ(F_Z(s), 1u);
    p10_destroy(s);
    s = setup(0x12, 0x34, 0);
    CHECK_EQ(exec_word(s, I_MOVF(R0, 1)), 1u);    /* MOVF f,F : teste f */
    CHECK_EQ(s->w, 0x12u); CHECK_EQ(s->ram[0], 0x34u); CHECK_EQ(F_Z(s), 0u);
    p10_destroy(s);

    s = setup(0xA5, 0, 0);                        /* MOVWF : aucun indicateur */
    CHECK_EQ(exec_word(s, I_MOVWF(R0)), 1u);
    CHECK_EQ(s->ram[0], 0xA5u); CHECK_EQ(s->status, 0x18u);
    p10_destroy(s);

    s = setup(5, 0x55, 0);                        /* CLRF, CLRW */
    CHECK_EQ(exec_word(s, I_CLRF(R0)), 1u);
    CHECK_EQ(s->ram[0], 0x00u); CHECK_EQ(F_Z(s), 1u);
    p10_destroy(s);
    s = setup(5, 0x55, 0);
    CHECK_EQ(exec_word(s, I_CLRW), 1u);
    CHECK_EQ(s->w, 0x00u); CHECK_EQ(F_Z(s), 1u); CHECK_EQ(s->ram[0], 0x55u);
    p10_destroy(s);

    s = setup(0, 0xA5, 0);                        /* SWAPF : aucun indicateur */
    CHECK_EQ(exec_word(s, I_SWAPF(R0, 1)), 1u);
    CHECK_EQ(s->ram[0], 0x5Au); CHECK_EQ(s->status, 0x18u);
    p10_destroy(s);

    s = setup(0, 0x81, 0);                        /* RLF : passage par C */
    CHECK_EQ(exec_word(s, I_RLF(R0, 1)), 1u);
    CHECK_EQ(s->ram[0], 0x02u); CHECK_EQ(F_C(s), 1u);
    CHECK_EQ(exec_word(s, I_RLF(R0, 1)), 1u);
    CHECK_EQ(s->ram[0], 0x05u); CHECK_EQ(F_C(s), 0u);
    p10_destroy(s);

    s = setup(0, 0x01, 0);                        /* RRF : passage par C */
    CHECK_EQ(exec_word(s, I_RRF(R0, 1)), 1u);
    CHECK_EQ(s->ram[0], 0x00u); CHECK_EQ(F_C(s), 1u);
    CHECK_EQ(exec_word(s, I_RRF(R0, 1)), 1u);
    CHECK_EQ(s->ram[0], 0x80u); CHECK_EQ(F_C(s), 0u);
    p10_destroy(s);
}

static void test_bits_skips(void)
{
    p10sim_t *s;

    s = setup(0, 0xFF, 0);                        /* BCF / BSF */
    CHECK_EQ(exec_word(s, I_BCF(R0, 3)), 1u);
    CHECK_EQ(s->ram[0], 0xF7u);
    CHECK_EQ(exec_word(s, I_BSF(R0, 3)), 1u);
    CHECK_EQ(s->ram[0], 0xFFu);
    CHECK_EQ(exec_word(s, I_BCF(R0, 7)), 1u);
    CHECK_EQ(s->ram[0], 0x7Fu);
    p10_destroy(s);

    s = setup(0, 0x04, 0);                        /* BTFSC bit 2 = 1 : pas de saut */
    CHECK_EQ(exec_word(s, I_BTFSC(R0, 2)), 1u);
    CHECK_EQ(s->pc, 0x001u);
    CHECK_EQ(exec_word(s, I_BTFSC(R0, 1)), 2u);   /* bit 1 = 0 : saut de l'instruction suivante */
    CHECK_EQ(s->pc, 0x003u);
    p10_destroy(s);

    s = setup(0, 0x04, 0);                        /* BTFSS */
    CHECK_EQ(exec_word(s, I_BTFSS(R0, 2)), 2u);   /* bit 2 = 1 : saut */
    CHECK_EQ(s->pc, 0x002u);
    CHECK_EQ(exec_word(s, I_BTFSS(R0, 1)), 1u);   /* bit 1 = 0 : pas de saut */
    CHECK_EQ(s->pc, 0x003u);
    p10_destroy(s);

    s = setup(0, 0x02, 0);                        /* DECFSZ */
    CHECK_EQ(exec_word(s, I_DECFSZ(R0, 1)), 1u);
    CHECK_EQ(s->ram[0], 0x01u); CHECK_EQ(s->pc, 0x001u);
    CHECK_EQ(exec_word(s, I_DECFSZ(R0, 1)), 2u);  /* resultat 0 : saut */
    CHECK_EQ(s->ram[0], 0x00u); CHECK_EQ(s->pc, 0x003u);
    CHECK_EQ(s->status, 0x18u);                   /* aucun indicateur */
    p10_destroy(s);

    s = setup(0, 0xFE, 0);                        /* INCFSZ */
    CHECK_EQ(exec_word(s, I_INCFSZ(R0, 1)), 1u);
    CHECK_EQ(s->ram[0], 0xFFu);
    CHECK_EQ(exec_word(s, I_INCFSZ(R0, 0)), 2u);  /* resultat 0 dans W */
    CHECK_EQ(s->w, 0x00u); CHECK_EQ(s->ram[0], 0xFFu);
    p10_destroy(s);
}

static void test_literals_control(void)
{
    p10sim_t *s;

    s = setup(0xF3, 0, 0);
    CHECK_EQ(exec_word(s, I_ANDLW(0x0F)), 1u);
    CHECK_EQ(s->w, 0x03u); CHECK_EQ(F_Z(s), 0u);
    CHECK_EQ(exec_word(s, I_ANDLW(0xF0)), 1u);
    CHECK_EQ(s->w, 0x00u); CHECK_EQ(F_Z(s), 1u);
    CHECK_EQ(exec_word(s, I_IORLW(0x81)), 1u);
    CHECK_EQ(s->w, 0x81u); CHECK_EQ(F_Z(s), 0u);
    CHECK_EQ(exec_word(s, I_XORLW(0x81)), 1u);
    CHECK_EQ(s->w, 0x00u); CHECK_EQ(F_Z(s), 1u);
    CHECK_EQ(exec_word(s, I_MOVLW(0x3F)), 1u);
    CHECK_EQ(s->w, 0x3Fu);
    CHECK_EQ(exec_word(s, I_NOP), 1u);
    CHECK_EQ(s->w, 0x3Fu);
    p10_destroy(s);

    s = setup(0, 0, 0);                           /* CALL / RETLW / GOTO */
    CHECK_EQ(exec_word(s, I_CALL(0x20)), 2u);
    CHECK_EQ(s->pc, 0x020u); CHECK_EQ(s->stack_count, 1u); CHECK_EQ(s->stack[0], 0x001u);
    CHECK_EQ(exec_word(s, I_RETLW(0x42)), 2u);
    CHECK_EQ(s->pc, 0x001u); CHECK_EQ(s->w, 0x42u); CHECK_EQ(s->stack_count, 0u);
    CHECK_EQ(exec_word(s, I_GOTO(0x0AB)), 2u);
    CHECK_EQ(s->pc, 0x0ABu);
    p10_destroy(s);

    s = setup(0, 0, 0);                           /* CLRWDT, OPTION, TRIS, SLEEP */
    s->status = 0x00;
    CHECK_EQ(exec_word(s, I_CLRWDT), 1u);
    CHECK_EQ(s->status & 0x18u, 0x18u);           /* TO = PD = 1 */
    s->w = 0x5A;
    CHECK_EQ(exec_word(s, I_OPTION), 1u);
    CHECK_EQ(s->option, 0x5Au);
    s->w = 0x00;
    CHECK_EQ(exec_word(s, I_TRIS), 1u);
    CHECK_EQ(s->tris, 0x08u);                     /* GP3 reste une entree */
    s->w = 0x05;
    CHECK_EQ(exec_word(s, I_TRIS), 1u);
    CHECK_EQ(s->tris, 0x0Du);
    CHECK_EQ(exec_word(s, I_SLEEP), 1u);
    CHECK_EQ(s->sleeping, 1u);
    CHECK_EQ(s->status & 0x18u, ST_TO);           /* TO = 1, PD = 0 */
    p10_destroy(s);
}

static void test_pcl(void)
{
    p10sim_t *s;

    s = setup(0x30, 0, 0);                        /* ecriture de PCL = saut, 2 cycles */
    CHECK_EQ(exec_word(s, I_MOVWF(REG_PCL)), 2u);
    CHECK_EQ(s->pc, 0x030u);
    p10_destroy(s);

    s = setup(0x04, 0, 0);                        /* GOTO calcule : ADDWF PCL,F */
    CHECK_EQ(exec_word(s, I_ADDWF(REG_PCL, 1)), 2u);
    CHECK_EQ(s->pc, 0x005u);                      /* PCL lu = adresse suivante (1) + 4 */
    p10_destroy(s);

    s = setup(0, 0, 0);                           /* lecture de PCL */
    CHECK_EQ(exec_word(s, I_MOVF(REG_PCL, 0)), 1u);
    CHECK_EQ(s->w, 0x01u);
    p10_destroy(s);
}

static void test_disassembly(void)
{
    static const struct { unsigned word; const char *mnem; } T[33] = {
        { I_ADDWF(R0, 0), "ADDWF" }, { I_ANDWF(R0, 0), "ANDWF" },
        { I_CLRF(R0), "CLRF" },      { I_CLRW, "CLRW" },
        { I_COMF(R0, 0), "COMF" },   { I_DECF(R0, 0), "DECF" },
        { I_DECFSZ(R0, 0), "DECFSZ" },{ I_INCF(R0, 0), "INCF" },
        { I_INCFSZ(R0, 0), "INCFSZ" },{ I_IORWF(R0, 0), "IORWF" },
        { I_MOVF(R0, 0), "MOVF" },   { I_MOVWF(R0), "MOVWF" },
        { I_NOP, "NOP" },            { I_RLF(R0, 0), "RLF" },
        { I_RRF(R0, 0), "RRF" },     { I_SUBWF(R0, 0), "SUBWF" },
        { I_SWAPF(R0, 0), "SWAPF" }, { I_XORWF(R0, 0), "XORWF" },
        { I_BCF(R0, 1), "BCF" },     { I_BSF(R0, 1), "BSF" },
        { I_BTFSC(R0, 1), "BTFSC" }, { I_BTFSS(R0, 1), "BTFSS" },
        { I_ANDLW(1), "ANDLW" },     { I_CALL(1), "CALL" },
        { I_CLRWDT, "CLRWDT" },      { I_GOTO(1), "GOTO" },
        { I_IORLW(1), "IORLW" },     { I_MOVLW(1), "MOVLW" },
        { I_OPTION, "OPTION" },      { I_RETLW(1), "RETLW" },
        { I_SLEEP, "SLEEP" },        { I_TRIS, "TRIS" },
        { I_XORLW(1), "XORLW" }
    };
    p10sim_t *s = p10_create();
    char buf[64], tok[32];
    size_t i;

    for (i = 0; i < 33u; i++) {
        s->rom[i] = (uint16_t)T[i].word;
        CHECK_EQ(p10_disassemble(s, (unsigned)i, buf, sizeof buf), P10_OK);
        tok[0] = '\0';
        (void)sscanf(buf, "%31s", tok);
        CHECK(strcmp(tok, T[i].mnem) == 0);
    }
    s->rom[40] = (uint16_t)I_MOVLW(0x3F);
    (void)p10_disassemble(s, 40, buf, sizeof buf);
    CHECK(strcmp(buf, "MOVLW  0x3F") == 0);
    s->rom[41] = (uint16_t)I_BSF(REG_GPIO, 2);
    (void)p10_disassemble(s, 41, buf, sizeof buf);
    CHECK(strcmp(buf, "BSF    GPIO, 2") == 0);
    s->rom[42] = (uint16_t)I_ADDWF(0x10, 1);
    (void)p10_disassemble(s, 42, buf, sizeof buf);
    CHECK(strcmp(buf, "ADDWF  0x10, F") == 0);
    s->rom[43] = 0x001u;                          /* non defini */
    (void)p10_disassemble(s, 43, buf, sizeof buf);
    CHECK(strncmp(buf, "DW", 2) == 0);
    CHECK_EQ(p10_disassemble(s, 256, buf, sizeof buf), P10_ERR_RANGE);
    CHECK_EQ(p10_disassemble(s, 40, buf, 4), P10_ERR_BUFFER);
    CHECK_EQ(p10_disassemble(NULL, 40, buf, sizeof buf), P10_ERR_ARG);
    p10_destroy(s);
}

int main(void)
{
    test_arith();
    test_logic();
    test_bits_skips();
    test_literals_control();
    test_pcl();
    test_disassembly();
    TEST_END("test_instr");
}
