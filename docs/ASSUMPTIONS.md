# Hypothèses de modélisation et points à vérifier dans le datasheet

Le datasheet **DS40001239F fait foi** (H01). Le texte intégral n'était pas disponible lors du
développement : les comportements ci-dessous reposent sur le cahier des charges (annexes A et B) et
sur la connaissance de la famille Baseline. **Chaque point doit être relu dans le document officiel
Microchip** ; si le datasheet diffère, la correction se fait à l'endroit indiqué et le test associé
échoue, ce qui signale l'écart.

## A. Points non confirmés (à relire en priorité)

| # | Comportement modélisé | À relire | Code | Test |
|---|---|---|---|---|
| 1 | Instruction de calibration à 0xFF = `MOVLW 0xFE` par défaut (= reset d'OSCCAL de l'annexe B). Configurable par `p10_configure`. | §4.1, §4.6 | `p10_create` | `test_reset` |
| 2 | STATUS : bits modifiables par programme = GPWUF, Z, DC, C ; TO et PD en lecture seule (E07 si changement tenté) | §4.4, Reg. 4-1 | `p10_mem.c` | `test_mem` |
| 3 | Adresses 07h–0Fh non implémentées (le cahier cite 08h–0Fh) | §4.3 | `p10_mem.c` | `test_mem` |
| 4 | OSCCAL : bit 0 non implémenté (lu à 0) ; l'effet fréquentiel n'est pas simulé (L03) | §4.6 | `p10_mem.c` | `test_mem` |
| 5 | **TMR0** : l'écriture inhibe l'incrémentation 2 cycles *après* l'instruction d'écriture et remet le prédiviseur à zéro. Le décalage exact par rapport aux figures 6-2 et 6-3 (V05) est à confirmer. | §6, Fig. 6-2, 6-3 | `p10_exec.c`, `p10_periph.c` | `test_timer`, `test_programs` (timer_poll : front au cycle 267) |
| 6 | Après un reset, OPTION = 0xFF : T0CS = 1 (TMR0 en mode compteur) et prédiviseur 1:128 sur le **WDT** (période 2,3 s) ; la période de 18 ms exige PSA = 1 et PS = 000 | §6, §9.6 | `p10_periph.c` | `test_wdt_sleep` |
| 7 | Quand T0CS = 1, GP2 est T0CKI : le pilote de sortie est coupé (TRIS sans effet) ; il faut mettre T0CS = 0 pour utiliser GP2 en sortie | §5.2, §6 | `p10_eff_tris` | `test_io` |
| 8 | MCLRE = 1 : GP3 lit 0 et un niveau bas déclenche un reset MCLR | §5.1, §9.4 | `p10_pin_levels`, `p10_pin_apply` | `test_io` |
| 9 | Table 9-5 : POR → TO=1, PD=1 ; MCLR hors SLEEP → TO, PD inchangés ; WDT hors SLEEP → TO=0 ; WDT en SLEEP → TO=0, PD=0 ; MCLR en SLEEP → TO=1, PD=0 ; réveil sur broche → GPWUF=1, TO=1, PD=0 | Table 9-5 | `p10_do_reset` | `test_reset`, `test_wdt_sleep` |
| 10 | Resets autres que POR : W, RAM, TMR0, verrou GPIO, Z/DC/C conservés (« u ») ; OPTION = 0xFF, TRIS = 0x0F, FSR bits 7:5 à 1 | Table 9-1 | `p10_do_reset` | `test_reset` |
| 11 | Réveil sur changement de broche : comparaison avec le niveau des broches **à l'entrée en SLEEP** (le datasheet parle de la dernière lecture de GPIO) ; actif sur GP0, GP1, GP3 en entrée si OPTION<7> = 0 | §9.8 | `wake_pending` | `test_wdt_sleep` |
| 12 | Résistances de rappel (OPTION<6> = 0) sur GP0, GP1, GP3 ; une broche non pilotée sans rappel est lue à 0 | §5.1 | `p10_pin_levels` | `test_io` |
| 13 | Bits de configuration lus dans le mot à l'adresse octet 0x1FFE : bit 4 = MCLRE, bit 2 = WDTE (CP ignoré) | §9.1 | `p10_hex.c` | `test_hex`, `sleep_wdt.hex` (gpasm) |
| 14 | `TRIS` n'est défini que pour `f = 6` (0x006) ; les mots 0x001, 0x005, 0x007 et les autres mots non définis sont exécutés comme `NOP` avec l'événement E08 (annexe C point 8) | §10 | `p10_exec.c` | `test_events` |
| 15 | `SLEEP` : TO=1, PD=0, WDT remis à zéro ; `CLRWDT` : TO=1, PD=1 | §9.9, Table 10-2 | `p10_exec.c` | `test_instr` |
| 16 | Une écriture de STATUS par une instruction qui modifie aussi Z/DC/C : les indicateurs de l'instruction l'emportent | §4.4 | `p10_exec.c` | – (à ajouter si besoin) |
| 17 | En SLEEP, TMR0 ne compte pas (horloge arrêtée) ; le WDT continue | §9.9 | `p10_tick_tmr0` | `test_wdt_sleep` |

## B. Choix de conception (non imposés par le datasheet)

| Sujet | Choix | Raison |
|---|---|---|
| Valeurs « x » après POR | 0 | Déterminisme (NF02) |
| Niveau d'une broche d'entrée non pilotée | 0 (ou 1 avec rappel) | Simulation logique uniquement (L01) |
| Source des bits de configuration (F10) | Mot de config du HEX **ou** `p10_configure` ; par défaut MCLRE = 0, WDTE = 0 | Les deux sont possibles, le dernier appel l'emporte |
| Horodatage d'un front de sortie | Cycle où l'instruction se **termine** | Seuls les intervalles comptent |
| Stimulus daté (F13) | Appliqué au premier début d'instruction ≥ cycle demandé, horodaté au cycle demandé | Granularité de l'instruction (L02) |
| Boucle sans fin (E09) | Saut sur soi-même (`GOTO $`) | Heuristique simple et sans faux positif ; `p10_run` s'arrête si ni WDT ni stimulus |
| Mémoire vierge | 0x0FFF (XORLW 0xFF) | Flash effacée = tous les bits à 1 |
| Adresses HEX hors 0x0000–0x01FF et 0x1FFE–0x1FFF | `P10_ERR_RANGE` (identifiants ID hors périmètre, L04) | F02 |
| Trace | 4 096 fronts, puis compteur `dropped` | Mémoire bornée |

## C. Hors périmètre (limites L01–L06)

Simulation électrique, phases Q1–Q4, dérive en tension/température, effet de OSCCAL sur la
fréquence, ICSP, protection du code, délais de mise sous tension (18 ms), autres références de la
famille. **Non modélisés par choix** : délai de synchronisation de T0CKI (2 Tcy), CWUF (bit réservé).

## D. Comment lever un point

1. Relire la section indiquée du DS40001239F.
2. Si le modèle est correct : cocher le point dans le rapport de tests.
3. Sinon : corriger la ligne du code indiquée, adapter l'assertion du test cité (il échoue d'abord,
   ce qui prouve que le test couvre le point), relancer `make check`.
