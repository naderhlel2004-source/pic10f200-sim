/* p10_json.c - serialisation JSON de l'etat, des evenements et de la trace,
 * et rendu texte (F21, F24, F29). Le JSON est toujours valide : si le
 * tampon est trop petit, il est vide et P10_ERR_BUFFER est retourne. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "p10_internal.h"

typedef struct {
    char  *buf;
    size_t cap;
    size_t len;
    int    over;
} wbuf_t;

#if defined(__GNUC__)
__attribute__((format(printf, 2, 3)))
#endif
static void wr(wbuf_t *w, const char *fmt, ...)
{
    va_list ap;
    int n;
    if (w->over) {
        return;
    }
    va_start(ap, fmt);
    n = vsnprintf(w->buf + w->len, w->cap - w->len, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= w->cap - w->len) {
        w->over = 1;
        return;
    }
    w->len += (size_t)n;
}

static p10_status_t wfinish(wbuf_t *w)
{
    if (w->over) {
        w->buf[0] = '\0';
        return P10_ERR_BUFFER;
    }
    return P10_OK;
}

static int wstart(wbuf_t *w, char *buf, size_t len)
{
    if (buf == NULL || len == 0u) {
        return 0;
    }
    w->buf = buf;
    w->cap = len;
    w->len = 0;
    w->over = 0;
    buf[0] = '\0';
    return 1;
}

static const char *sev_name(int sev)
{
    return (sev == P10_SEV_ERROR) ? "error"
         : (sev == P10_SEV_WARNING) ? "warning" : "info";
}

static const char *reset_name(unsigned c)
{
    return (c == P10_RESET_POR) ? "por" : (c == P10_RESET_MCLR) ? "mclr"
         : (c == P10_RESET_WDT) ? "wdt" : "wake";
}

/* ------------------------------------------------------------------ */
p10_status_t p10_get_state_json(const p10sim_t *s, char *buf, size_t len)
{
    wbuf_t w;
    unsigned i;
    uint8_t fsr_r;

    if (s == NULL || !wstart(&w, buf, len)) {
        return P10_ERR_ARG;
    }
    fsr_r = (uint8_t)(s->fsr | 0xE0u);
    wr(&w, "{\"api_version\":%d,\"cycles\":%llu,\"pc\":\"0x%03X\","
           "\"w\":\"0x%02X\",\"status\":\"0x%02X\",\"fsr\":\"0x%02X\","
           "\"tmr0\":\"0x%02X\",\"option\":\"0x%02X\",\"tris\":\"0x%02X\","
           "\"osccal\":\"0x%02X\",\"gpio_pins\":\"0x%02X\",\"gpio_latch\":\"0x%02X\",",
       P10_JSON_SCHEMA_VERSION, (unsigned long long)s->cycles,
       (unsigned)s->pc, s->w, s->status, fsr_r, s->tmr0, s->option,
       p10_eff_tris(s), s->osccal, p10_pin_levels(s), s->gpio_latch);
    wr(&w, "\"flags\":{\"C\":%d,\"DC\":%d,\"Z\":%d,\"PD\":%d,\"TO\":%d,\"GPWUF\":%d},",
       (s->status & ST_C) ? 1 : 0, (s->status & ST_DC) ? 1 : 0,
       (s->status & ST_Z) ? 1 : 0, (s->status & ST_PD) ? 1 : 0,
       (s->status & ST_TO) ? 1 : 0, (s->status & ST_GPWUF) ? 1 : 0);
    wr(&w, "\"stack\":[");
    for (i = 0; i < s->stack_count; i++) {
        wr(&w, "%s\"0x%03X\"", i ? "," : "", (unsigned)s->stack[i]);
    }
    wr(&w, "],\"ram\":[");
    for (i = 0; i < P10_RAM_BYTES; i++) {
        wr(&w, "%s\"0x%02X\"", i ? "," : "", s->ram[i]);
    }
    wr(&w, "],\"forced\":[%d,%d,%d,%d],\"sleeping\":%s,\"last_reset\":\"%s\","
           "\"prescaler\":%u,\"wdt_count\":%llu,",
       (int)s->pin_ext[0], (int)s->pin_ext[1], (int)s->pin_ext[2], (int)s->pin_ext[3],
       s->sleeping ? "true" : "false", reset_name(s->last_reset),
       (unsigned)s->presc, (unsigned long long)s->wdt_count);
    wr(&w, "\"config\":{\"mclre\":%d,\"wdte\":%d,\"wdt_period\":%u},",
       (int)s->cfg_mclre, (int)s->cfg_wdte, (unsigned)s->wdt_period);
    wr(&w, "\"breakpoints\":[");
    for (i = 0; i < s->bp_count; i++) {
        wr(&w, "%s\"0x%03X\"", i ? "," : "", (unsigned)s->bp[i]);
    }
    wr(&w, "],\"pending_events\":%u,\"trace_edges\":%u}",
       (unsigned)s->ev_count, (unsigned)s->edge_count);
    return wfinish(&w);
}

p10_status_t p10_get_trace_json(const p10sim_t *s, char *buf, size_t len)
{
    wbuf_t w;
    unsigned i;
    if (s == NULL || !wstart(&w, buf, len)) {
        return P10_ERR_ARG;
    }
    wr(&w, "{\"api_version\":%d,\"initial\":\"0x%02X\",\"edges\":[",
       P10_JSON_SCHEMA_VERSION, s->trace_initial);
    for (i = 0; i < s->edge_count; i++) {
        wr(&w, "%s{\"cycle\":%llu,\"pin\":%u,\"level\":%u}", i ? "," : "",
           (unsigned long long)s->edge[i].cycle,
           (unsigned)s->edge[i].pin, (unsigned)s->edge[i].level);
    }
    wr(&w, "],\"dropped\":%u}", (unsigned)s->edge_dropped);
    return wfinish(&w);
}

p10_status_t p10_get_events_json(p10sim_t *s, char *buf, size_t len)
{
    wbuf_t w;
    unsigned i;
    p10_status_t st;
    if (s == NULL || !wstart(&w, buf, len)) {
        return P10_ERR_ARG;
    }
    wr(&w, "{\"api_version\":%d,\"events\":[", P10_JSON_SCHEMA_VERSION);
    for (i = 0; i < s->ev_count; i++) {
        const p10_event_t *e = &s->ev[i];
        wr(&w, "%s{\"id\":\"%s\",\"cycle\":%llu,\"pc\":\"0x%03X\","
               "\"severity\":\"%s\",\"message\":\"%s\"}",
           i ? "," : "", p10_event_name(e->id), (unsigned long long)e->cycle,
           (unsigned)e->pc, sev_name(p10_event_severity(e->id)),
           p10_event_message(e->id));
    }
    wr(&w, "],\"dropped\":%u}", (unsigned)s->ev_dropped);
    st = wfinish(&w);
    if (st == P10_OK) {                          /* la file n'est videe qu'en cas de succes */
        s->ev_count = 0;
        s->ev_dropped = 0;
    }
    return st;
}

p10_status_t p10_clear_trace(p10sim_t *s)
{
    if (s == NULL) {
        return P10_ERR_ARG;
    }
    s->edge_count = 0;
    s->edge_dropped = 0;
    s->trace_initial = s->pins_prev;
    return P10_OK;
}

/* ------------------------------------------------------------------ */
/* Rendu texte                                                         */
/* ------------------------------------------------------------------ */
#define CHRONO_COLS 64u

static unsigned level_at(const p10sim_t *s, unsigned pin, uint64_t t)
{
    unsigned lv = (unsigned)((s->trace_initial >> pin) & 1u);
    unsigned i;
    for (i = 0; i < s->edge_count; i++) {
        if (s->edge[i].cycle > t) {
            break;
        }
        if (s->edge[i].pin == pin) {
            lv = s->edge[i].level;
        }
    }
    return lv;
}

p10_status_t p10_render_text(const p10sim_t *s, char *buf, size_t len)
{
    wbuf_t w;
    unsigned i, pin, c;
    uint64_t total;

    if (s == NULL || !wstart(&w, buf, len)) {
        return P10_ERR_ARG;
    }
    wr(&w, "PIC10F200 - cycles=%llu  PC=0x%03X  W=0x%02X  %s\n",
       (unsigned long long)s->cycles, (unsigned)s->pc, s->w,
       s->sleeping ? "[SLEEP]" : "");
    wr(&w, "STATUS=0x%02X (C=%d DC=%d Z=%d PD=%d TO=%d)  FSR=0x%02X  TMR0=0x%02X\n",
       s->status, (s->status & ST_C) ? 1 : 0, (s->status & ST_DC) ? 1 : 0,
       (s->status & ST_Z) ? 1 : 0, (s->status & ST_PD) ? 1 : 0,
       (s->status & ST_TO) ? 1 : 0, (unsigned)(s->fsr | 0xE0u), s->tmr0);
    wr(&w, "OPTION=0x%02X  TRIS=0x%02X  GPIO(pins)=0x%02X  OSCCAL=0x%02X\n",
       s->option, p10_eff_tris(s), p10_pin_levels(s), s->osccal);
    wr(&w, "Pile (%u/2) :", (unsigned)s->stack_count);
    for (i = 0; i < s->stack_count; i++) {
        wr(&w, " 0x%03X", (unsigned)s->stack[i]);
    }
    wr(&w, "\nRAM 0x10-0x1F :");
    for (i = 0; i < P10_RAM_BYTES; i++) {
        wr(&w, " %02X", s->ram[i]);
    }
    wr(&w, "\n\nChronogramme (0 a %llu cycles, '#'=haut '_'=bas) :\n",
       (unsigned long long)s->cycles);
    total = (s->cycles == 0u) ? 1u : s->cycles;
    for (pin = 0; pin < 4u; pin++) {
        wr(&w, "GP%u |", pin);
        for (c = 0; c < CHRONO_COLS; c++) {
            uint64_t t = (total * (uint64_t)c) / CHRONO_COLS;
            wr(&w, "%c", level_at(s, pin, t) ? '#' : '_');
        }
        wr(&w, "|\n");
    }
    return wfinish(&w);
}
