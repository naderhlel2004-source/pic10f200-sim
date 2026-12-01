/* p10sim.c - outil en ligne de commande du simulateur PIC10F200.
 * Charge un fichier Intel HEX, l'execute, puis affiche l'etat, la RAM, la pile
 * et un chronogramme texte des broches (F24), ou exporte en JSON (F25). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pic10f200.h"

#define OUT_SIZE (1u << 20)

static void usage(const char *prog)
{
    fprintf(stderr,
        "Usage : %s [options] programme.hex\n"
        "  -c N          cycles a executer (defaut 100000)\n"
        "  -b ADDR       point d'arret (hexa 0x.. ou decimal), repetable\n"
        "  -p P=L[@C]    impose la broche P (0-3) au niveau L (0,1,-1) ;\n"
        "                avec @C : au cycle C (stimulus date)\n"
        "  -w            active le WDT (periode nominale)  --wdt-period N (cycles)\n"
        "  -m            GP3 configure en MCLR\n"
        "  -d DEBUT:N    desassemble N mots a partir de DEBUT\n"
        "  --json        sortie JSON (etat, trace, evenements)\n"
        "  --version     version de la bibliotheque\n",
        prog);
}

static int check(p10_status_t st, const char *what)
{
    if (st != P10_OK) {
        fprintf(stderr, "erreur (%s) : %s\n", what, p10_strerror((int)st));
        return 0;
    }
    return 1;
}

int main(int argc, char **argv)
{
    const char *path = NULL;
    unsigned long long cycles = 100000ULL;
    unsigned long wdt_period = 0;
    int want_wdt = 0, want_mclr = 0, json = 0, i, stop = 0, rc = 1;
    unsigned dis_start = 0, dis_n = 0;
    p10sim_t *s;
    char *out;
    static const char *const stop_names[] = { "none", "cycles", "breakpoint", "sleep", "loop" };

    s = p10_create();
    out = malloc(OUT_SIZE);
    if (s == NULL || out == NULL) {
        fprintf(stderr, "memoire insuffisante\n");
        goto done;
    }
    /* premiere passe : options de configuration (avant le chargement) */
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-w") == 0) { want_wdt = 1; }
        else if (strcmp(argv[i], "-m") == 0) { want_mclr = 1; }
        else if (strcmp(argv[i], "--wdt-period") == 0 && i + 1 < argc) { wdt_period = strtoul(argv[++i], NULL, 0); }
        else if (strcmp(argv[i], "--json") == 0) { json = 1; }
        else if (strcmp(argv[i], "--version") == 0) {
            printf("pic10f200 %s (schema JSON %d)\n", p10_version(), p10_schema_version());
            rc = 0;
            goto done;
        }
    }
    for (i = 1; i < argc; i++) {
        if (argv[i][0] != '-') { path = argv[i]; }
    }
    if (path == NULL) {
        usage(argv[0]);
        goto done;
    }
    if (!check(p10_load_hex(s, path), "chargement")) { goto done; }
    if (want_wdt || want_mclr || wdt_period != 0u) {
        /* les bits de configuration du fichier sont remplaces par les options */
        if (!check(p10_configure(s, want_mclr, want_wdt, (uint32_t)wdt_period, -1), "configuration")) { goto done; }
        if (!check(p10_reset(s, P10_RESET_POR), "reset")) { goto done; }
    }
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            cycles = strtoull(argv[++i], NULL, 0);
        } else if (strcmp(argv[i], "-b") == 0 && i + 1 < argc) {
            if (!check(p10_set_breakpoint(s, (unsigned)strtoul(argv[++i], NULL, 0)), "point d'arret")) { goto done; }
        } else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
            int pin = 0, level = 0, n;
            unsigned long long at = 0;
            n = sscanf(argv[++i], "%d=%d@%llu", &pin, &level, &at);
            if (n == 3) {
                if (!check(p10_schedule_pin(s, at, pin, level), "stimulus")) { goto done; }
            } else if (n == 2) {
                if (!check(p10_set_pin(s, pin, level), "broche")) { goto done; }
            } else {
                fprintf(stderr, "format -p invalide : %s\n", argv[i]);
                goto done;
            }
        } else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) {
            if (sscanf(argv[++i], "%i:%u", (int *)&dis_start, &dis_n) < 1) { dis_n = 16; }
            if (dis_n == 0u) { dis_n = 16; }
        } else if (strcmp(argv[i], "--wdt-period") == 0) {
            i++;
        }
    }

    if (dis_n > 0u) {
        unsigned a;
        for (a = dis_start; a < dis_start + dis_n && a < 256u; a++) {
            char line[64];
            if (p10_disassemble(s, a, line, sizeof line) == P10_OK) {
                printf("%03X  %s\n", a, line);
            }
        }
        rc = 0;
        goto done;
    }

    if (!check(p10_run(s, cycles, &stop), "execution")) { goto done; }
    if (json) {
        if (!check(p10_get_state_json(s, out, OUT_SIZE), "etat")) { goto done; }
        printf("%s\n", out);
        if (!check(p10_get_trace_json(s, out, OUT_SIZE), "trace")) { goto done; }
        printf("%s\n", out);
        if (!check(p10_get_events_json(s, out, OUT_SIZE), "evenements")) { goto done; }
        printf("%s\n", out);
    } else {
        printf("Arret : %s\n", stop_names[stop]);
        if (!check(p10_render_text(s, out, OUT_SIZE), "rendu")) { goto done; }
        printf("%s", out);
        if (!check(p10_get_events_json(s, out, OUT_SIZE), "evenements")) { goto done; }
        printf("Evenements : %s\n", out);
    }
    rc = 0;
done:
    free(out);
    p10_destroy(s);
    return rc;
}
