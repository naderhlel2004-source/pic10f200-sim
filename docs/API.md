# Documentation de l'API C (`include/pic10f200.h`)

## Conventions

- **Contexte opaque** : `p10sim_t *` ; aucun état global ; plusieurs instances indépendantes (F27).
- Toute fonction retourne un `p10_status_t`. **Aucune fonction ne termine le processus** (F28).
- Les données structurées sont des **chaînes JSON UTF-8** écrites dans un tampon fourni par
  l'appelant. Si le tampon est trop petit : `P10_ERR_BUFFER`, le tampon contient `""` et rien
  n'est tronqué ; `p10_get_events_json` ne vide alors **pas** la file d'événements (F29).
- Aucune allocation à libérer par l'appelant, hors `p10_create` / `p10_destroy`.
- Les opérations sont synchrones ; l'observation (`get_*`) est distincte de la commande.
- Un cycle = un cycle d'instruction (1 µs à 4 MHz).

## Codes de retour

| Code | Valeur | Situation |
|---|---|---|
| `P10_OK` | 0 | Succès |
| `P10_ERR_ARG` | 1 | Pointeur nul, cause de reset inconnue, `mclre`/`wdte` hors {0,1} |
| `P10_ERR_HEX_SYNTAX` | 2 | Ligne mal formée, longueur incohérente, type inconnu, fin de fichier absente |
| `P10_ERR_HEX_CHECKSUM` | 3 | Somme de contrôle incorrecte |
| `P10_ERR_RANGE` | 4 | Adresse, broche (0–3), niveau (-1..1), calibration (0–255) hors plage ; mot de plus de 12 bits |
| `P10_ERR_STATE` | 5 | Stimulus daté dans le passé |
| `P10_ERR_BUFFER` | 6 | Tampon de sortie trop petit |
| `P10_ERR_IO` | 7 | Fichier illisible ou trop gros (> 1 Mo) |
| `P10_ERR_FULL` | 8 | Table pleine : 8 points d'arrêt, 64 stimuli |

`p10_strerror(code)` retourne le message en français.

## Fonctions

| Fonction | Rôle | Exigences |
|---|---|---|
| `p10_create`, `p10_destroy` | Crée / détruit une instance (état POR) | F27, OP01 |
| `p10_reset(s, cause)` | Reset `P10_RESET_POR`, `_MCLR`, `_WDT` | F01, F18 |
| `p10_configure(s, mclre, wdte, période, calibration)` | Bits de configuration, période du WDT en cycles (0 = 18 000), mot de calibration de 0xFF (-1 = inchangé) | F10, F17 |
| `p10_load_hex(s, chemin)`, `p10_load_hex_buffer(s, texte)` | Charge un Intel HEX puis POR ; **mémoire inchangée en cas d'erreur** | F02 |
| `p10_read_rom`, `p10_disassemble` | Lecture et désassemblage de la mémoire programme | F23 |
| `p10_step(s, n, &cycles)` | Exécute `n` instructions et retourne les cycles consommés | F20 |
| `p10_run(s, max_cycles, &raison)` | Exécute jusqu'à la limite ou un arrêt | F20 |
| `p10_set_breakpoint`, `p10_clear_breakpoint` | Points d'arrêt (arrêt **avant** l'instruction) | F20 |
| `p10_set_pin(s, broche, niveau)` | Niveau d'une entrée : 0, 1, ou -1 (non pilotée) | F12 |
| `p10_schedule_pin(s, cycle, broche, niveau)` | Stimulus daté | F13 |
| `p10_get_state_json`, `p10_get_trace_json`, `p10_get_events_json` | Observation | F21, F14, F22, F29 |
| `p10_clear_trace`, `p10_render_text` | Effacement de la trace ; rendu texte et chronogramme | F24 |
| `p10_version`, `p10_schema_version` | Version de la bibliothèque et du schéma JSON | F31 |

### Raisons d'arrêt de `p10_run`

`P10_STOP_CYCLES` (limite atteinte), `P10_STOP_BREAKPOINT`, `P10_STOP_SLEEP` (endormi sans cause
de réveil : WDT désactivé et aucun stimulus en attente), `P10_STOP_LOOP` (saut sur soi-même, sans
WDT ni stimulus en attente).

### Exemple en C

```c
#include "pic10f200.h"
#include <stdio.h>

int main(void) {
    p10sim_t *s = p10_create();
    char json[8192]; int stop;
    if (p10_load_hex(s, "examples/hex/blink.hex") != P10_OK) return 1;
    p10_run(s, 1000, &stop);
    p10_get_trace_json(s, json, sizeof json);
    puts(json);
    p10_destroy(s);
    return 0;
}
```

Compilation : `gcc -std=c11 -Iinclude exemple.c build/libpic10sim.a -o exemple`.

## Formats JSON (schéma version 1)

### État – `p10_get_state_json`

```json
{"api_version":1,"cycles":301,"pc":"0x004","w":"0x00","status":"0x18","fsr":"0xE0",
 "tmr0":"0x2B","option":"0xDF","tris":"0x0E","osccal":"0xFE","gpio_pins":"0x00",
 "gpio_latch":"0x00","flags":{"C":0,"DC":0,"Z":0,"PD":1,"TO":1,"GPWUF":0},
 "stack":[],"ram":["0x00","..."],"sleeping":false,"last_reset":"por","prescaler":0,
 "wdt_count":0,"config":{"mclre":0,"wdte":0,"wdt_period":18000},
 "breakpoints":[],"pending_events":0,"trace_edges":4}
```

`ram` contient les 16 octets de 0x10 à 0x1F ; `stack[0]` est le sommet. `last_reset` vaut
`por`, `mclr`, `wdt` ou `wake`.

### Trace – `p10_get_trace_json`

```json
{"api_version":1,"initial":"0x00","edges":[{"cycle":6,"pin":0,"level":1}],"dropped":0}
```

Un front est horodaté au cycle où l'instruction se **termine** (stimulus : au cycle demandé). La
trace garde 4 096 fronts (`dropped` compte les suivants).

### Événements – `p10_get_events_json`

```json
{"api_version":1,"events":[{"id":"E01","cycle":4,"pc":"0x020","severity":"warning",
 "message":"plus de 2 CALL imbriques : ..."}],"dropped":0}
```

## Catalogue des événements (par. 7.7)

| ID | Condition | Gravité |
|---|---|---|
| E01 | Plus de 2 `CALL` imbriqués : l'adresse la plus ancienne est perdue | warning |
| E02 | `RETLW` au-delà du contenu valide de la pile | warning |
| E03 | Accès aux adresses non implémentées 07h–0Fh (lues à 00h) | warning |
| E04 | Repli du PC au-delà de 256 mots (hors passage normal du vecteur de reset) | warning |
| E05 | Écriture via `INDF` avec `FSR = 0` (sans effet) | info |
| E06 | Écriture de GP3 (entrée seule), sans effet sur la broche | info |
| E07 | Écriture de bits non modifiables de STATUS (TO, PD) | info |
| E08 | Mot d'instruction non défini, exécuté comme `NOP` | error |
| E09 | Boucle sans fin suspectée (saut sur soi-même) | info |

Chaque événement porte le **cycle** et le **PC** de l'instruction concernée.
