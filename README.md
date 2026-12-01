# Simulateur du microcontrôleur PIC10F200 en C, avec agent IA

Projet semestriel – Télécommunications embarquées, systèmes embarqués et IA.
Cahier des charges : version 2.0 du 23/11/2026 (exigences F01–F43, NF01–NF12, V01–V12).

Le projet fournit :

| Composant | Contenu |
|---|---|
| **Bibliothèque C11** (`src/`, `include/`) | Simulateur fidèle au DS40001239F : 33 instructions, cycles exacts, GPIO, TMR0 + prédiviseur, WDT, SLEEP, resets, pile à 2 niveaux, adressage indirect, chargeur Intel HEX, événements E01–E09, état/trace/événements en JSON |
| **Outil console** (`tools/p10sim.c`) | Exécution d'un `.hex`, état, RAM, pile, chronogramme texte des broches, désassemblage, export JSON |
| **Liaison Python** (`scripts/p10sim.py`) | Chargement de la bibliothèque par `ctypes` |
| **Agent IA** (`scripts/p10_agent.py`) | Répond, rédige, assemble, teste et débogue **en appelant uniquement l'API** ; ancrage des valeurs ; validation utilisateur ; mode dégradé |
| **Tests** (`tests/`, `scripts/tests/`) | 1 062 vérifications en C + 23 tests Python, ASan/UBSan, valgrind, cppcheck |
| **Programmes de référence** (`examples/`) | 5 programmes `.asm` assemblés avec `gpasm`, dont les cycles attendus sont calculés à la main |

## Installation (Ubuntu / WSL)

```bash
sudo apt update
sudo apt install -y build-essential gdb make python3 gputils git valgrind cppcheck
cd pic10f200-sim
make            # bibliothèque (.so + .a) et outil build/p10sim
make test       # 10 programmes de test C
make check      # tout : tests, ASan/UBSan, valgrind, cppcheck, tests Python
```

`valgrind` et `cppcheck` ne sont nécessaires que pour `make valgrind`, `make lint` et `make check`.

## Utilisation rapide

```bash
./build/p10sim -c 500 examples/hex/blink.hex        # exécute 500 cycles, affiche état + chronogramme
./build/p10sim -d 0:8 examples/hex/blink.hex        # désassemble 8 mots
./build/p10sim --json -c 300 examples/hex/blink.hex # état, trace et événements en JSON
./build/p10sim -p 0=1@100 -c 500 prog.hex           # stimulus : GP0 = 1 au cycle 100
python3 scripts/p10sim.py examples/hex/blink.hex    # exemple de la liaison Python (F30)
```

### Agent IA

```bash
export ANTHROPIC_API_KEY="..."            # la clé n'est jamais écrite dans un fichier
cp scripts/config.example.json config.json   # fournisseur, modèle, délai, plafonds (F43)
python3 scripts/p10_agent.py --config config.json examples/hex/blink.hex
> Pourquoi GP0 reste-t-il haut 36 cycles ?
```

Au démarrage, l'agent informe de ce qui sera envoyé au LLM et demande l'accord. Sans réseau,
sans clé ou avec `--no-llm`, le simulateur reste entièrement utilisable (`/run`, `/state`,
`/trace`, `/events`, `/dis`, `/pin`).

## Organisation

```
include/pic10f200.h     API publique (contexte opaque p10sim_t)
src/                    noyau : core, mem, periph, exec, hex, dis, json
tools/p10sim.c          outil console
scripts/                liaison ctypes, agent IA, configuration, tests Python
tests/                  tests unitaires, d'intégration et de programmes de référence
examples/asm, hex       programmes de référence (sources et HEX assemblés)
docs/                   architecture, API, guide d'utilisation, hypothèses, rapport de tests
```

## Documentation

- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) – modules, échanges, choix justifiés
- [`docs/API.md`](docs/API.md) – fonctions, codes de retour, formats JSON, catalogue d'événements
- [`docs/USER_GUIDE.md`](docs/USER_GUIDE.md) – guide d'utilisation pas à pas
- [`docs/ASSUMPTIONS.md`](docs/ASSUMPTIONS.md) – **points à vérifier dans le datasheet** et choix de modélisation
- [`docs/TEST_REPORT.md`](docs/TEST_REPORT.md) – résultats et traçabilité exigences / tests

## Ce qu'il reste à faire par l'étudiant (honnêteté sur les limites)

1. **Vérifier `docs/ASSUMPTIONS.md` contre le datasheet DS40001239F officiel** : certaines valeurs
   (bits modifiables de STATUS, chronogrammes TMR0 des figures 6-2/6-3, Table 9-5…) ont été
   modélisées de mémoire. Chaque point est listé avec la section à relire ; un test le fige.
2. **V12** : comparer les traces avec **MPLAB X SIM** (non disponible ici). Les valeurs de
   référence actuelles sont calculées à la main à partir de la table des cycles.
3. **V10/V11 avec un LLM réel** : les tests utilisent un LLM simulé (reproductibilité). Il faut
   lancer l'évaluation sur un jeu de demandes réelles et reporter le taux de réussite (V11).
4. Compléter la page de garde et les champs `[À PRÉCISER]` (encadrant, établissement, échéances).
