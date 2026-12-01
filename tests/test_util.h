/* test_util.h - utilitaires communs des tests unitaires.
 * Les verifications ne dependent pas de NDEBUG (contrairement a assert). */
#ifndef TEST_UTIL_H
#define TEST_UTIL_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "p10_internal.h"

static int t_fail;
static int t_count;

#define CHECK(c) do {                                                        \
        t_count++;                                                           \
        if (!(c)) {                                                          \
            t_fail++;                                                        \
            fprintf(stderr, "%s:%d: ECHEC : %s\n", __FILE__, __LINE__, #c);  \
        }                                                                    \
    } while (0)

#define CHECK_EQ(a, b) do {                                                  \
        unsigned long long va_ = (unsigned long long)(a);                    \
        unsigned long long vb_ = (unsigned long long)(b);                    \
        t_count++;                                                           \
        if (va_ != vb_) {                                                    \
            t_fail++;                                                        \
            fprintf(stderr, "%s:%d: ECHEC : %s == %s (obtenu 0x%llX, attendu 0x%llX)\n", \
                    __FILE__, __LINE__, #a, #b, va_, vb_);                   \
        }                                                                    \
    } while (0)

#define TEST_END(name) do {                                                  \
        printf("%-14s : %s (%d verifications)\n", name,                      \
               t_fail ? "ECHEC" : "OK", t_count);                            \
        return t_fail ? 1 : 0;                                               \
    } while (0)

/* Assemblage de mots d'instruction pour les tests */
#define I_NOP        0x000u
#define I_OPTION     0x002u
#define I_SLEEP      0x003u
#define I_CLRWDT     0x004u
#define I_TRIS       0x006u
#define I_MOVWF(f)   (0x020u | (f))
#define I_CLRW       0x040u
#define I_CLRF(f)    (0x060u | (f))
#define I_SUBWF(f,d) (0x080u | ((d) << 5) | (f))
#define I_DECF(f,d)  (0x0C0u | ((d) << 5) | (f))
#define I_IORWF(f,d) (0x100u | ((d) << 5) | (f))
#define I_ANDWF(f,d) (0x140u | ((d) << 5) | (f))
#define I_XORWF(f,d) (0x180u | ((d) << 5) | (f))
#define I_ADDWF(f,d) (0x1C0u | ((d) << 5) | (f))
#define I_MOVF(f,d)  (0x200u | ((d) << 5) | (f))
#define I_COMF(f,d)  (0x240u | ((d) << 5) | (f))
#define I_INCF(f,d)  (0x280u | ((d) << 5) | (f))
#define I_DECFSZ(f,d) (0x2C0u | ((d) << 5) | (f))
#define I_RRF(f,d)   (0x300u | ((d) << 5) | (f))
#define I_RLF(f,d)   (0x340u | ((d) << 5) | (f))
#define I_SWAPF(f,d) (0x380u | ((d) << 5) | (f))
#define I_INCFSZ(f,d) (0x3C0u | ((d) << 5) | (f))
#define I_BCF(f,b)   (0x400u | ((b) << 5) | (f))
#define I_BSF(f,b)   (0x500u | ((b) << 5) | (f))
#define I_BTFSC(f,b) (0x600u | ((b) << 5) | (f))
#define I_BTFSS(f,b) (0x700u | ((b) << 5) | (f))
#define I_RETLW(k)   (0x800u | (k))
#define I_CALL(k)    (0x900u | (k))
#define I_GOTO(k)    (0xA00u | (k))
#define I_MOVLW(k)   (0xC00u | (k))
#define I_IORLW(k)   (0xD00u | (k))
#define I_ANDLW(k)   (0xE00u | (k))
#define I_XORLW(k)   (0xF00u | (k))

#define REG_INDF   0x00u
#define REG_TMR0   0x01u
#define REG_PCL    0x02u
#define REG_STATUS 0x03u
#define REG_FSR    0x04u
#define REG_OSCCAL 0x05u
#define REG_GPIO   0x06u

/* Cree un simulateur et execute la calibration (PC = 0, cycles = 1). */
static inline p10sim_t *boot_sim(void)
{
    p10sim_t *s = p10_create();
    uint64_t cyc = 0;
    if (s == NULL) {
        fprintf(stderr, "p10_create a echoue\n");
        exit(2);
    }
    if (p10_step(s, 1, &cyc) != P10_OK || s->pc != 0u) {
        fprintf(stderr, "boot_sim : calibration inattendue\n");
        exit(2);
    }
    return s;
}

/* Place un programme a l'adresse 0 (sans toucher a l'etat). */
static inline void put_prog(p10sim_t *s, const unsigned *w, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        s->rom[i] = (uint16_t)w[i];
    }
}

/* Execute une instruction placee a l'adresse courante ; retourne les cycles. */
static inline unsigned exec_word(p10sim_t *s, unsigned word)
{
    uint64_t cyc = 0;
    s->rom[s->pc & 0xFFu] = (uint16_t)word;
    if (p10_step(s, 1, &cyc) != P10_OK) {
        return 0xFFFFu;
    }
    return (unsigned)cyc;
}

/* ---- Validateur JSON minimal (RFC 8259, sans nombres exotiques) ---- */
static inline const char *jv_value(const char *p);

static inline const char *jv_ws(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') { p++; }
    return p;
}

static inline const char *jv_string(const char *p)
{
    if (*p != '"') { return NULL; }
    p++;
    while (*p != '"') {
        if (*p == '\0' || (unsigned char)*p < 0x20u) { return NULL; }
        if (*p == '\\') {
            p++;
            if (*p == '\0') { return NULL; }
        }
        p++;
    }
    return p + 1;
}

static inline const char *jv_number(const char *p)
{
    const char *q = p;
    if (*q == '-') { q++; }
    if (*q < '0' || *q > '9') { return NULL; }
    while (*q >= '0' && *q <= '9') { q++; }
    if (*q == '.') {
        q++;
        if (*q < '0' || *q > '9') { return NULL; }
        while (*q >= '0' && *q <= '9') { q++; }
    }
    return q;
}

static inline const char *jv_value(const char *p)
{
    p = jv_ws(p);
    if (*p == '{') {
        p = jv_ws(p + 1);
        if (*p == '}') { return p + 1; }
        for (;;) {
            p = jv_string(jv_ws(p));
            if (p == NULL) { return NULL; }
            p = jv_ws(p);
            if (*p != ':') { return NULL; }
            p = jv_value(p + 1);
            if (p == NULL) { return NULL; }
            p = jv_ws(p);
            if (*p == ',') { p++; continue; }
            if (*p == '}') { return p + 1; }
            return NULL;
        }
    }
    if (*p == '[') {
        p = jv_ws(p + 1);
        if (*p == ']') { return p + 1; }
        for (;;) {
            p = jv_value(p);
            if (p == NULL) { return NULL; }
            p = jv_ws(p);
            if (*p == ',') { p++; continue; }
            if (*p == ']') { return p + 1; }
            return NULL;
        }
    }
    if (*p == '"') { return jv_string(p); }
    if (strncmp(p, "true", 4) == 0) { return p + 4; }
    if (strncmp(p, "false", 5) == 0) { return p + 5; }
    if (strncmp(p, "null", 4) == 0) { return p + 4; }
    return jv_number(p);
}

/* 1 si la chaine est un document JSON valide. */
static inline int json_valid(const char *s)
{
    const char *p = jv_value(s);
    if (p == NULL) { return 0; }
    return *jv_ws(p) == '\0';
}

#endif /* TEST_UTIL_H */
