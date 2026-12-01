/* p10_dis.c - desassembleur des 33 instructions (F23). */
#include <stdio.h>
#include <string.h>
#include "p10_internal.h"

static const char *regname(unsigned f)
{
    static const char *const names[7] = {
        "INDF", "TMR0", "PCL", "STATUS", "FSR", "OSCCAL", "GPIO"
    };
    return (f < 7u) ? names[f] : NULL;
}

static void freg(char *out, size_t n, unsigned f)
{
    const char *nm = regname(f);
    if (nm != NULL) {
        snprintf(out, n, "%s", nm);
    } else {
        snprintf(out, n, "0x%02X", f);
    }
}

void p10_dis_word(uint16_t word, char *buf, size_t len)
{
    char r[16];
    unsigned f, d, b, k;
    const char *m = NULL;

    word = (uint16_t)(word & 0x0FFFu);
    f = (unsigned)(word & 0x1Fu);
    d = (unsigned)((word >> 5) & 1u);
    b = (unsigned)((word >> 5) & 7u);
    k = (unsigned)(word & 0xFFu);
    freg(r, sizeof r, f);

    if ((word >> 8) >= 4u) {
        switch (word >> 8) {
        case 0x4: snprintf(buf, len, "BCF    %s, %u", r, b); return;
        case 0x5: snprintf(buf, len, "BSF    %s, %u", r, b); return;
        case 0x6: snprintf(buf, len, "BTFSC  %s, %u", r, b); return;
        case 0x7: snprintf(buf, len, "BTFSS  %s, %u", r, b); return;
        case 0x8: snprintf(buf, len, "RETLW  0x%02X", k); return;
        case 0x9: snprintf(buf, len, "CALL   0x%02X", k); return;
        case 0xA: case 0xB:
            snprintf(buf, len, "GOTO   0x%03X", (unsigned)(word & 0x1FFu)); return;
        case 0xC: snprintf(buf, len, "MOVLW  0x%02X", k); return;
        case 0xD: snprintf(buf, len, "IORLW  0x%02X", k); return;
        case 0xE: snprintf(buf, len, "ANDLW  0x%02X", k); return;
        default:  snprintf(buf, len, "XORLW  0x%02X", k); return;
        }
    }

    switch (word >> 6) {
    case 0x00:
        if ((word >> 5) == 1u) {
            snprintf(buf, len, "MOVWF  %s", r);
        } else if (word == 0x000u) {
            snprintf(buf, len, "NOP");
        } else if (word == 0x002u) {
            snprintf(buf, len, "OPTION");
        } else if (word == 0x003u) {
            snprintf(buf, len, "SLEEP");
        } else if (word == 0x004u) {
            snprintf(buf, len, "CLRWDT");
        } else if (word == 0x006u) {
            snprintf(buf, len, "TRIS   GPIO");
        } else {
            snprintf(buf, len, "DW     0x%03X", (unsigned)word);
        }
        return;
    case 0x01:
        if ((word >> 5) == 2u && f == 0u) {
            snprintf(buf, len, "CLRW");
        } else if ((word >> 5) == 3u) {
            snprintf(buf, len, "CLRF   %s", r);
        } else {
            snprintf(buf, len, "DW     0x%03X", (unsigned)word);
        }
        return;
    case 0x02: m = "SUBWF";  break;
    case 0x03: m = "DECF";   break;
    case 0x04: m = "IORWF";  break;
    case 0x05: m = "ANDWF";  break;
    case 0x06: m = "XORWF";  break;
    case 0x07: m = "ADDWF";  break;
    case 0x08: m = "MOVF";   break;
    case 0x09: m = "COMF";   break;
    case 0x0A: m = "INCF";   break;
    case 0x0B: m = "DECFSZ"; break;
    case 0x0C: m = "RRF";    break;
    case 0x0D: m = "RLF";    break;
    case 0x0E: m = "SWAPF";  break;
    default:   m = "INCFSZ"; break;
    }
    snprintf(buf, len, "%-6s %s, %c", m, r, d ? 'F' : 'W');
}

p10_status_t p10_disassemble(const p10sim_t *s, unsigned addr, char *buf, size_t len)
{
    if (s == NULL || buf == NULL || len == 0u) {
        return P10_ERR_ARG;
    }
    if (addr >= P10_ROM_WORDS) {
        return P10_ERR_RANGE;
    }
    {
        char tmp[48];
        p10_dis_word(s->rom[addr], tmp, sizeof tmp);
        if (strlen(tmp) + 1u > len) {
            buf[0] = '\0';
            return P10_ERR_BUFFER;
        }
        memcpy(buf, tmp, strlen(tmp) + 1u);
    }
    return P10_OK;
}
