/* test_hex.c - chargeur Intel HEX (F02, NF07, V07). */
#include "test_util.h"

static void add_rec(char *out, unsigned addr, unsigned type, const unsigned *d, unsigned n)
{
    unsigned sum = n + (addr >> 8) + (addr & 0xFFu) + type, i;
    char tmp[16];
    sprintf(tmp, ":%02X%04X%02X", n, addr & 0xFFFFu, type);
    strcat(out, tmp);
    for (i = 0; i < n; i++) {
        sprintf(tmp, "%02X", d[i]);
        strcat(out, tmp);
        sum += d[i];
    }
    sprintf(tmp, "%02X\n", (0x100u - (sum & 0xFFu)) & 0xFFu);
    strcat(out, tmp);
}

static void add_eof(char *out) { strcat(out, ":00000001FF\n"); }

int main(void)
{
    p10sim_t *s = p10_create();
    char h[1024];
    unsigned d[8];
    uint16_t w = 0;

    /* Fichier valide : MOVLW 0x3F ; NOP a l'adresse 0 */
    h[0] = '\0';
    d[0] = 0x3F; d[1] = 0x0C; d[2] = 0x00; d[3] = 0x00;
    add_rec(h, 0x0000, 0, d, 4);
    add_eof(h);
    CHECK_EQ(p10_load_hex_buffer(s, h), P10_OK);
    CHECK_EQ(s->rom[0], 0x0C3Fu);
    CHECK_EQ(s->rom[1], 0x0000u);
    CHECK_EQ(s->rom[2], 0x0FFFu);                 /* le reste est vierge */
    CHECK_EQ(s->rom[0xFF], 0x0CFEu);              /* calibration conservee */
    CHECK_EQ(s->pc, 0xFFu);                       /* reset POR effectue */
    CHECK_EQ(p10_read_rom(s, 0, &w), P10_OK);
    CHECK_EQ(w, 0x0C3Fu);
    CHECK_EQ(p10_read_rom(s, 256, &w), P10_ERR_RANGE);

    /* Mot de calibration fourni a l'adresse 0xFF (octet 0x1FE) */
    h[0] = '\0';
    d[0] = 0x80; d[1] = 0x0C;
    add_rec(h, 0x01FE, 0, d, 2);
    add_eof(h);
    CHECK_EQ(p10_load_hex_buffer(s, h), P10_OK);
    CHECK_EQ(s->rom[0xFF], 0x0C80u);
    CHECK_EQ(s->rom[0], 0x0FFFu);                 /* ancien programme efface */

    /* Mot de configuration a 0x1FFE : bit 4 = MCLRE, bit 2 = WDTE */
    h[0] = '\0';
    d[0] = 0xFF; d[1] = 0x0F;                     /* 0xFFF : MCLRE=1, WDTE=1 */
    add_rec(h, 0x1FFE, 0, d, 2);
    add_eof(h);
    CHECK_EQ(p10_load_hex_buffer(s, h), P10_OK);
    CHECK_EQ(s->cfg_mclre, 1u);
    CHECK_EQ(s->cfg_wdte, 1u);
    h[0] = '\0';
    d[0] = 0xEB; d[1] = 0x0F;                     /* 0xFEB : MCLRE=0, WDTE=0 */
    add_rec(h, 0x1FFE, 0, d, 2);
    add_eof(h);
    CHECK_EQ(p10_load_hex_buffer(s, h), P10_OK);
    CHECK_EQ(s->cfg_mclre, 0u);
    CHECK_EQ(s->cfg_wdte, 0u);

    /* Erreurs : la memoire reste inchangee */
    s->rom[5] = 0x0123;
    {
        char bad[1024];
        unsigned dd[4];
        size_t L;

        dd[0] = 0x3F; dd[1] = 0x0C; dd[2] = 0; dd[3] = 0;
        bad[0] = '\0';                            /* somme de controle erronee */
        add_rec(bad, 0x0000, 0, dd, 4);
        L = strlen(bad);
        bad[L - 2] = (bad[L - 2] == '0') ? '1' : '0';
        add_eof(bad);
        CHECK_EQ(p10_load_hex_buffer(s, bad), P10_ERR_HEX_CHECKSUM);
        CHECK_EQ(s->rom[5], 0x0123u);

        bad[0] = '\0';                            /* ':' absent */
        add_rec(bad, 0x0000, 0, dd, 4);
        add_eof(bad);
        CHECK_EQ(p10_load_hex_buffer(s, bad + 1), P10_ERR_HEX_SYNTAX);

        bad[0] = '\0';                            /* longueur incoherente */
        add_rec(bad, 0x0000, 0, dd, 4);
        L = strlen(bad);
        memmove(bad + L - 3, bad + L - 1, 2);     /* retire 2 chiffres hexa */
        bad[L - 1] = '\0';
        strcat(bad, ":00000001FF\n");
        CHECK_EQ(p10_load_hex_buffer(s, bad), P10_ERR_HEX_SYNTAX);

        bad[0] = '\0';                            /* caractere non hexadecimal */
        add_rec(bad, 0x0000, 0, dd, 4);
        bad[3] = 'Z';
        add_eof(bad);
        CHECK_EQ(p10_load_hex_buffer(s, bad), P10_ERR_HEX_SYNTAX);

        bad[0] = '\0';                            /* type d'enregistrement inconnu */
        add_rec(bad, 0x0000, 9, dd, 2);
        add_eof(bad);
        CHECK_EQ(p10_load_hex_buffer(s, bad), P10_ERR_HEX_SYNTAX);

        CHECK_EQ(p10_load_hex_buffer(s, ":00000001FF"), P10_OK);       /* fichier vide valide */
        s->rom[5] = 0x0123;
        CHECK_EQ(p10_load_hex_buffer(s, ""), P10_ERR_HEX_SYNTAX);      /* pas de fin de fichier */
        bad[0] = '\0';                            /* enregistrement de fin absent */
        add_rec(bad, 0x0000, 0, dd, 4);
        CHECK_EQ(p10_load_hex_buffer(s, bad), P10_ERR_HEX_SYNTAX);
        CHECK_EQ(s->rom[5], 0x0123u);

        /* adresse hors plage (octet 0x0200) */
        h[0] = '\0';
        d[0] = 0x00; d[1] = 0x00;
        add_rec(h, 0x0200, 0, d, 2);
        add_eof(h);
        CHECK_EQ(p10_load_hex_buffer(s, h), P10_ERR_RANGE);
        CHECK_EQ(s->rom[5], 0x0123u);

        /* adresse etendue non nulle */
        h[0] = '\0';
        d[0] = 0x00; d[1] = 0x01;
        add_rec(h, 0x0000, 4, d, 2);
        d[0] = 0x00; d[1] = 0x00;
        add_rec(h, 0x0000, 0, d, 2);
        add_eof(h);
        CHECK_EQ(p10_load_hex_buffer(s, h), P10_ERR_RANGE);

        /* mot de plus de 12 bits */
        h[0] = '\0';
        d[0] = 0x00; d[1] = 0x1F;
        add_rec(h, 0x0000, 0, d, 2);
        add_eof(h);
        CHECK_EQ(p10_load_hex_buffer(s, h), P10_ERR_RANGE);
        CHECK_EQ(s->rom[5], 0x0123u);

        /* adresse lineaire etendue nulle, fins de ligne CRLF, minuscules */
        h[0] = '\0';
        d[0] = 0x00; d[1] = 0x00;
        add_rec(h, 0x0000, 4, d, 2);
        d[0] = 0x3F; d[1] = 0x0C;
        add_rec(h, 0x0000, 0, d, 2);
        add_eof(h);
        {
            char crlf[1024];
            size_t i, j = 0;
            for (i = 0; h[i] != '\0'; i++) {
                if (h[i] == '\n') { crlf[j++] = '\r'; }
                crlf[j++] = h[i];
            }
            crlf[j] = '\0';
            CHECK_EQ(p10_load_hex_buffer(s, crlf), P10_OK);
            CHECK_EQ(s->rom[0], 0x0C3Fu);
        }
    }

    /* Arguments invalides, fichier absent */
    CHECK_EQ(p10_load_hex(s, "/nonexistent/file.hex"), P10_ERR_IO);
    CHECK_EQ(p10_load_hex(NULL, "x.hex"), P10_ERR_ARG);
    CHECK_EQ(p10_load_hex(s, NULL), P10_ERR_ARG);
    CHECK_EQ(p10_load_hex_buffer(s, NULL), P10_ERR_ARG);
    CHECK_EQ(p10_load_hex_buffer(NULL, ":00000001FF"), P10_ERR_ARG);

    /* Robustesse : entrees aleatoires, aucun plantage */
    {
        unsigned seed = 12345u, i, j;
        char junk[200];
        for (i = 0; i < 2000u; i++) {
            for (j = 0; j < sizeof junk - 1u; j++) {
                seed = seed * 1103515245u + 12345u;
                junk[j] = (char)(" :0123456789ABCDEFabcdef\n\r\t#"[(seed >> 16) % 28u]);
            }
            junk[sizeof junk - 1u] = '\0';
            (void)p10_load_hex_buffer(s, junk);
        }
        CHECK(1);
    }
    p10_destroy(s);
    TEST_END("test_hex");
}
