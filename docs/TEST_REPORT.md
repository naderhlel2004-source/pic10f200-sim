# Rapport de tests et traçabilité

Exécution du 30/11/2026, Ubuntu 24.04, gcc 13.3, gputils 1.4.0, Python 3.12.3, CPU Xeon 2,1 GHz.
Commande : `make check`. **Résultat : tout est passé.**

## 1. Résultats

| Niveau | Outil | Résultat |
|---|---|---|
| Compilation stricte | `gcc -std=c11 -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wstrict-prototypes -Werror` | 0 avertissement |
| Tests C (10 programmes) | `make test` | **1 062 vérifications, 0 échec** |
| Comportements indéfinis et mémoire | ASan + UBSan (`make asan`) | Aucune erreur |
| Fuites et accès invalides | valgrind (`make valgrind`) | Aucune erreur, aucune fuite |
| Analyse statique | cppcheck (`make lint`) | 0 problème (3 faux positifs documentés en ligne) |
| Tests Python | `unittest` (liaison + agent avec LLM simulé) | **23 tests, 0 échec** |

| Programme de test C | Vérifications | Objet |
|---|---|---|
| `test_reset` | 40 | États de reset, causes MCLR/WDT/POR, déterminisme |
| `test_instr` | 236 | 33 instructions : résultat, indicateurs, cycles ; désassemblage |
| `test_mem` | 34 | RAM, FSR, INDF, STATUS, PCL, GPIO, OSCCAL |
| `test_hex` | 41 | HEX valide, 7 types d'erreurs, mémoire inchangée, 2 000 entrées aléatoires |
| `test_io` | 66 | GPIO, TRIS, GP3, lecture-modif-écriture, rappels, trace, stimuli, MCLR |
| `test_timer` | 48 | Prédiviseur 1:2 à 1:256, PSA, mode compteur, inhibition d'écriture |
| `test_wdt_sleep` | 158 | WDT 18 ms, 1:128, CLRWDT, SLEEP, réveils, Table 9-5 |
| `test_events` | 120 | E01 à E09 chacun déclenché par un programme dédié |
| `test_api` | 210 | Arguments nuls, tampons, JSON valide, instances alternées, 200 simulations aléatoires |
| `test_programs` | 109 | 5 programmes `gpasm` : cycles et fronts calculés à la main |

### Performance (NF03)

`build/p10sim -c 100000000 examples/hex/blink.hex` : **1,4 s** pour 100 millions de cycles, soit
environ 70 Mcycles/s. Le composant réel exécute 1 Mcycle/s : le simulateur est environ **70 fois
plus rapide que le temps réel** sur cette machine de référence (1 cœur à 2,1 GHz).

## 2. Critères de validation V01–V12

| Critère | Statut | Preuve |
|---|---|---|
| V01 Exactitude des instructions (33/33) | **OK** | `test_instr` : opcode via désassemblage, résultat, indicateurs, cycles |
| V02 États de reset | **OK** | `test_reset`, `test_wdt_sleep` ; valeurs de l'annexe B |
| V03 Invariants internes | **OK** | PC masqué, 07h–0Fh lues à 0, GPIO bits 7:4 à 0 (`test_mem`, `test_io`) ; tests aléatoires sous UBSan |
| V04 Entrées/sorties | **OK** (à confirmer) | `test_io` ; l'exemple 5-1 du datasheet est à rejouer à la main |
| V05 Timer et WDT | **OK** pour le modèle ; **à confirmer** pour le décalage des figures 6-2/6-3 | `test_timer`, `test_wdt_sleep` ; ASSUMPTIONS A5 |
| V06 Comptage de cycles (écart nul) | **OK** | `test_programs` : Blink (35 cycles de temporisation, période 74), `timer_poll`, `sleep_wdt` |
| V07 Fiabilité de l'API | **OK** | `test_api`, `test_hex`, ASan/valgrind, JSON valide dans 100 % des appels |
| V08 Communication avec l'agent | **OK** (LLM simulé) | `test_agent` : chaque appel d'outil reçoit un résultat reflété |
| V09 Détection des erreurs | **OK** | `test_events` : E01 à E09 |
| V10 Ancrage | **OK** (LLM simulé) | Valeur inventée signalée ; valeur lue non signalée ; période dérivée de la trace acceptée |
| V11 Qualité du code rédigé | **À mesurer avec un LLM réel** | Mécanique validée (UC05 : rédaction → assemblage → simulation) ; taux de réussite à relever |
| V12 Comparaison à une référence | **Partiel** | Références calculées à la main ; comparaison MPLAB X SIM à faire |

## 3. Couverture des exigences

| Exigences | Tests | État |
|---|---|---|
| F01 reset | `test_reset` | Fait |
| F02 HEX | `test_hex` | Fait |
| F03, F04 instructions, indicateurs | `test_instr` | Fait |
| F05, F06 PC, pile | `test_instr`, `test_events` | Fait |
| F07, F08 mémoire, OPTION/TRIS | `test_mem`, `test_instr` | Fait |
| F09 cycles | `test_instr`, `test_programs` | Fait |
| F10 configuration | `test_hex`, `test_wdt_sleep`, `sleep_wdt.hex` | Fait (HEX ou `p10_configure`) |
| F11, F12, F14 GPIO, stimuli, trace | `test_io`, `test_programs` | Fait |
| F13 stimuli datés (optionnel) | `test_io`, `test_wdt_sleep` | Fait |
| F15 TMR0 | `test_timer` | Fait |
| F16 T0CKI (optionnel) | `test_timer` | Fait |
| F17, F18 WDT, SLEEP, resets | `test_wdt_sleep`, `test_reset` | Fait |
| F19 réveil, rappels (optionnel) | `test_wdt_sleep`, `test_io` | Fait |
| F20, F21 contrôle, état | `test_api`, `test_instr` | Fait |
| F22 erreurs | `test_events` | Fait |
| F23 désassembleur | `test_instr` | Fait |
| F24 visualisation texte | `test_api`, `p10sim` | Fait |
| F25 export | JSON via API et `--json` | Fait (JSON ; pas de CSV) |
| F26 interface graphique | – | Hors livraison (Future) |
| F27 à F29 API, codes, JSON | `test_api` | Fait |
| F30 liaison script | `test_binding.py` | Fait (Python) |
| F31 version | `test_api`, `test_binding.py` | Fait |
| F32 multi-threads, F36 assembleur intégré | – | Hors livraison (Future) |
| F33 à F35, F37 à F39 agent | `test_agent.py` | Fait (LLM simulé) |
| F40 validation utilisateur | `test_agent.py` | Fait |
| F41 journal sans clé | `test_agent.py` | Fait |
| F42 simulateur sans agent ni réseau | `test_agent.py` (mode dégradé), noyau sans dépendance | Fait |
| F43 configuration sans recompilation | `test_agent.py` | Fait |
| NF01 fidélité | voir V01–V06 | Fait, sous réserve de la relecture du datasheet |
| NF02 déterminisme | `test_reset` | Fait |
| NF03 performance | mesure ci-dessus | Fait |
| NF04 portabilité C11 | `-std=c11 -Wpedantic` | Fait (plateformes testées : Ubuntu/gcc ; `.dll`/`.dylib` prévus dans le Makefile, non testés) |
| NF05 qualité | 0 avertissement, ASan/UBSan, cppcheck | Fait |
| NF06 modularité | le noyau compile sans l'API Python ni l'agent | Fait |
| NF07 robustesse | `test_api`, `test_hex` (aléatoires) | Fait |
| NF08 sécurité | `test_agent.py` | Fait |
| NF09 indépendance du LLM | `test_agent.py` | Fait |
| NF10 documentation | `README.md`, `docs/` | Fait |
| NF11 couverture (optionnel) | non mesurée | À faire (`gcov`) |
| NF12 évolutivité | structure modulaire | Variantes 202/204/206 non implémentées |

## 4. Anomalies trouvées et corrigées pendant les tests

| Anomalie | Détectée par | Correction |
|---|---|---|
| `ADDWF`/`SUBWF` avec destination W : DC et C calculés avec le **nouveau** W | `test_instr` | Capture de W avant l'écriture du résultat |
| Index hors limites dans un test aléatoire HEX | UBSan | Test corrigé |
| 5 avertissements de conversion signée en mode `-O1` | GCC avec ASan | Conversions explicites |

## 5. Limites connues

- Le datasheet n'a pas pu être relu : voir `docs/ASSUMPTIONS.md` (17 points à confirmer).
- L'agent n'a pas été exécuté contre un vrai LLM (pas de clé dans l'environnement de développement) ;
  l'appel HTTP réel (`AnthropicProvider.chat`) n'est testé que pour la construction de la requête.
- Plateformes : seuls Ubuntu 24.04 et gcc 13 ont été testés.
