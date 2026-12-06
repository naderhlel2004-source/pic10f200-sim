/* p10_hex.c - chargeur Intel HEX avec controle de validite (F02).
 * Memoire programme : octets 0x0000-0x01FF (256 mots de 12 bits, petit
 * boutiste). Mot de configuration : octets 0x1FFE-0x1FFF. La memoire du
 * simulateur n'est modifiee que si tout le fichier est valide. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "p10_internal.h"

#define HEX_PROG_BYTES   (P10_ROM_WORDS * 2u)
#define HEX_CONFIG_BASE  0x1FFEu
#define HEX_MAX_FILE     (1u << 20)

static int hexval(char c)
{
    if (c >= '0' && c <= '9') { return c - '0'; }
    if (c >= 'A' && c <= 'F') { return c - 'A' + 10; }
    if (c >= 'a' && c <= 'f') { return c - 'a' + 10; }
    return -1;
}

typedef struct {
    uint8_t  prog[HEX_PROG_BYTES];
    uint8_t  prog_set[HEX_PROG_BYTES];
    uint8_t  cfg[2];
    uint8_t  cfg_set[2];
} hex_image_t;

static p10_status_t put_byte(hex_image_t *img, uint32_t addr, uint8_t v)
{
    if (addr < HEX_PROG_BYTES) {
        img->prog[addr] = v;
        img->prog_set[addr] = 1;
        return P10_OK;
    }
    if (addr >= HEX_CONFIG_BASE && addr < HEX_CONFIG_BASE + 2u) {
        img->cfg[addr - HEX_CONFIG_BASE] = v;
        img->cfg_set[addr - HEX_CONFIG_BASE] = 1;
        return P10_OK;
    }
    return P10_ERR_RANGE;
}

/* Analyse une ligne ; *eof = 1 sur l'enregistrement de fin. */
static p10_status_t parse_line(const char *line, size_t n, hex_image_t *img,
                               uint32_t *base, int *eof)
{
    uint8_t rec[300];
    size_t nbytes, i;
    unsigned sum = 0;
    unsigned len, type;
    uint32_t addr;

    if (n < 11u || line[0] != ':' || ((n - 1u) % 2u) != 0u) {
        return P10_ERR_HEX_SYNTAX;
    }
    nbytes = (n - 1u) / 2u;
    if (nbytes > sizeof rec) {
        return P10_ERR_HEX_SYNTAX;
    }
    for (i = 0; i < nbytes; i++) {
        int hi = hexval(line[1u + 2u * i]);
        int lo = hexval(line[2u + 2u * i]);
        if (hi < 0 || lo < 0) {
            return P10_ERR_HEX_SYNTAX;
        }
        rec[i] = (uint8_t)((hi << 4) | lo);
        sum += rec[i];
    }
    len = rec[0];
    type = rec[3];
    if (nbytes != (size_t)len + 5u) {
        return P10_ERR_HEX_SYNTAX;
    }
    if ((sum & 0xFFu) != 0u) {
        return P10_ERR_HEX_CHECKSUM;
    }
    addr = ((uint32_t)rec[1] << 8) | rec[2];

    switch (type) {
    case 0x00:                                   /* donnees */
        for (i = 0; i < len; i++) {
            p10_status_t st = put_byte(img, *base + addr + (uint32_t)i, rec[4u + i]);
            if (st != P10_OK) {
                return st;
            }
        }
        return P10_OK;
    case 0x01:                                   /* fin de fichier */
        if (len != 0u) {
            return P10_ERR_HEX_SYNTAX;
        }
        *eof = 1;
        return P10_OK;
    case 0x02:                                   /* segment etendu */
        if (len != 2u) { return P10_ERR_HEX_SYNTAX; }
        *base = (((uint32_t)rec[4] << 8) | rec[5]) << 4;
        return P10_OK;
    case 0x04:                                   /* adresse lineaire etendue */
        if (len != 2u) { return P10_ERR_HEX_SYNTAX; }
        *base = (((uint32_t)rec[4] << 8) | rec[5]) << 16;
        return P10_OK;
    case 0x03: case 0x05:                        /* adresses de demarrage : ignorees */
        return P10_OK;
    default:
        return P10_ERR_HEX_SYNTAX;
    }
}

p10_status_t p10_load_hex_buffer(p10sim_t *s, const char *text)
{
    hex_image_t *img;
    uint32_t base = 0;
    int eof = 0;
    p10_status_t st = P10_OK;
    const char *p;
    unsigned w;

    if (s == NULL || text == NULL) {
        return P10_ERR_ARG;
    }
    img = calloc(1, sizeof *img);
    if (img == NULL) {
        return P10_ERR_IO;
    }

    p = text;
    while (*p != '\0' && !eof && st == P10_OK) {
        const char *e = p;
        size_t n;
        while (*e != '\0' && *e != '\n' && *e != '\r') {
            e++;
        }
        n = (size_t)(e - p);
        while (n > 0u && (p[n - 1u] == ' ' || p[n - 1u] == '\t')) {
            n--;
        }
        while (n > 0u && (*p == ' ' || *p == '\t')) {
            p++;
            n--;
        }
        if (n > 0u) {
            st = parse_line(p, n, img, &base, &eof);
        }
        p = e;
        while (*p == '\n' || *p == '\r') {
            p++;
        }
    }
    if (st == P10_OK && !eof) {
        st = P10_ERR_HEX_SYNTAX;                 /* enregistrement de fin absent */
    }

    /* Verification des mots (12 bits) avant toute modification. */
    for (w = 0; st == P10_OK && w < P10_ROM_WORDS; w++) {
        if (img->prog_set[2u * w] || img->prog_set[2u * w + 1u]) {
            unsigned hi = img->prog_set[2u * w + 1u] ? img->prog[2u * w + 1u] : 0x0Fu;
            if (hi > 0x0Fu) {
                st = P10_ERR_RANGE;              /* mot de plus de 12 bits */
            }
        }
    }
    if (st == P10_OK && img->cfg_set[1] && img->cfg[1] > 0x0Fu) {
        st = P10_ERR_RANGE;
    }

    if (st == P10_OK) {                          /* validation : on commit */
        for (w = 0; w < P10_ROM_WORDS; w++) {
            if (w != 0xFFu) {
                s->rom[w] = 0x0FFFu;             /* efface (flash vierge) */
            }
            if (img->prog_set[2u * w] || img->prog_set[2u * w + 1u]) {
                unsigned lo = img->prog_set[2u * w] ? img->prog[2u * w] : 0xFFu;
                unsigned hi = img->prog_set[2u * w + 1u] ? img->prog[2u * w + 1u] : 0x0Fu;
                s->rom[w] = (uint16_t)(((hi << 8) | lo) & 0x0FFFu);
            }
        }
        s->cfg_mclre = 0;                        /* defauts si pas de mot de config */
        s->cfg_wdte = 0;
        if (img->cfg_set[0] || img->cfg_set[1]) {
            unsigned lo = img->cfg_set[0] ? img->cfg[0] : 0xFFu;
            unsigned hi = img->cfg_set[1] ? img->cfg[1] : 0x0Fu;
            unsigned cfg = ((hi << 8) | lo) & 0x0FFFu;
            s->cfg_mclre = (uint8_t)((cfg >> 4) & 1u);   /* bit 4 : MCLRE */
            s->cfg_wdte  = (uint8_t)((cfg >> 2) & 1u);   /* bit 2 : WDTE  */
        }
        p10_do_reset(s, P10_RESET_POR);
    }
    free(img);
    return st;
}

p10_status_t p10_load_hex(p10sim_t *s, const char *path)
{
    FILE *fp;
    char *buf;
    size_t n;
    p10_status_t st;

    if (s == NULL || path == NULL) {
        return P10_ERR_ARG;
    }
    fp = fopen(path, "rb");
    if (fp == NULL) {
        return P10_ERR_IO;
    }
    buf = malloc(HEX_MAX_FILE + 1u);
    if (buf == NULL) {
        fclose(fp);
        return P10_ERR_IO;
    }
    n = fread(buf, 1, HEX_MAX_FILE, fp);
    if (ferror(fp) || n == HEX_MAX_FILE) {       /* erreur ou fichier trop gros */
        free(buf);
        fclose(fp);
        return P10_ERR_IO;
    }
    fclose(fp);
    buf[n] = '\0';
    st = p10_load_hex_buffer(s, buf);
    free(buf);
    return st;
}

p10_status_t p10_read_rom(const p10sim_t *s, unsigned addr, uint16_t *word)
{
    if (s == NULL || word == NULL) {
        return P10_ERR_ARG;
    }
    if (addr >= P10_ROM_WORDS) {
        return P10_ERR_RANGE;
    }
    *word = s->rom[addr];
    return P10_OK;
}
