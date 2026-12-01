# Architecture

## Vue d'ensemble

```
Utilisateur
   │ langage naturel, validations
   ▼
Agent IA (scripts/p10_agent.py)  ────HTTPS────►  API du LLM (fournisseur configurable)
   │ appels de fonctions C (ctypes)
   ▼
┌────────────────── Bibliothèque C (libpic10sim) ──────────────────┐
│ API publique : include/pic10f200.h  (codes de retour, JSON)       │
│  p10_core   cycle de vie, resets, configuration, catalogue E01-E09│
│  p10_exec   fetch / decode / execute des 33 instructions, step/run│
│  p10_mem    RAM, registres spéciaux, INDF/FSR                     │
│  p10_periph GPIO, trace, stimuli, TMR0, WDT, SLEEP, réveil        │
│  p10_hex    chargeur Intel HEX                                    │
│  p10_json   état / trace / événements JSON, rendu texte           │
│  p10_dis    désassembleur                                         │
└───────────────────────────────────────────────────────────────────┘
```

## Modules et responsabilités (correspondance avec le cahier des charges)

| Module (cahier) | Fichiers | Responsabilité |
|---|---|---|
| 1 Simulation | `p10_core.c` | Instance, resets (POR, MCLR, WDT, réveil), configuration, points d'arrêt |
| 2 Exécution | `p10_exec.c`, `p10_dis.c` | Décodage et ALU, indicateurs, PC, pile, cycles |
| 3 Mémoire et registres | `p10_mem.c` | Adressage direct et indirect, registres spéciaux |
| 4 Entrées/sorties | `p10_periph.c` | GPIO, TRIS, trace des fronts, stimuli, TMR0, WDT, SLEEP |
| 5 API | `pic10f200.h`, `p10_hex.c`, `p10_json.c` | Fonctions exportées, codes, JSON |
| 6 Agent IA | `scripts/p10_agent.py` | Orchestration, outils, client du LLM, validation, journal |
| 7 Journalisation | `p10_core.c` (événements), `Journal` (agent) | Catalogue d'événements ; journal des échanges |

## Flux d'une instruction (`p10_exec_one`)

1. **Fetch** : lecture de `rom[PC]` ; le PC est incrémenté tout de suite (comme dans le matériel : lire
   `PCL` donne l'adresse de l'instruction suivante, ce qui fait fonctionner `ADDWF PCL,F`).
2. **Decode / execute** : décodage par les 4 bits de poids fort puis les 6 bits de poids fort ; le
   résultat est écrit **après** le calcul des indicateurs qui dépendent des anciens opérandes
   (l'écriture de W ne doit pas fausser C/DC de `ADDWF`/`SUBWF`, défaut détecté par les tests).
3. **Cycles** : 1 cycle ; 2 si le PC change (`GOTO`, `CALL`, `RETLW`, écriture de `PCL`) ou si un
   test de saut est vrai.
4. **Temps** : `cycles` avance, TMR0 et le prédiviseur comptent, le WDT compte, les fronts de broches
   sont horodatés, un débordement du WDT déclenche le reset.

## Choix d'architecture justifiés

- **Bibliothèque partagée à API C** : interface binaire stable, utilisable depuis Python par `ctypes`,
  sans serveur à déployer. La visibilité des symboles est restreinte (`-fvisibility=hidden`) : seules
  les fonctions `P10_API` sont exportées.
- **Contexte opaque** : `struct p10sim` n'est défini que dans `src/p10_internal.h`. L'agent ne peut
  pas écrire un registre ; il ne peut qu'appeler l'API. Il ne peut donc pas fabriquer un état.
- **Noyau sans dépendance réseau ni IA** : testable seul, déterministe, utilisable hors ligne
  (NF06, F42). Les valeurs « inconnues » (x) des tables de reset sont mises à 0 (NF02).
- **JSON toujours valide** : jamais de sortie tronquée ; un tampon trop petit est signalé.
- **Assemblage hors du noyau** : le simulateur consomme des fichiers HEX ; `gpasm` reste un outil
  externe remplaçable (F35).
- **Agent dans un script** : le fournisseur du LLM est isolé derrière l'interface `Provider`
  (`AnthropicProvider`, `MockProvider`) ; changer de fournisseur n'affecte ni l'API ni les tests.

## Sécurité de l'agent

| Mesure | Où |
|---|---|
| Clé d'accès uniquement dans une variable d'environnement | `AnthropicProvider.api_key` |
| Clé retirée de toute ligne de journal | `Journal._scrub` |
| HTTPS imposé | `AnthropicProvider.__init__` |
| Validation de l'utilisateur avant d'écrire un fichier ou lancer `gpasm` ; refus par défaut hors terminal | `Agent._assemble`, `_default_confirm` |
| Nom de fichier restreint à `[A-Za-z0-9_]{1,40}` (pas de traversée de répertoire), appel sans shell | `Agent._assemble` |
| Données envoyées limitées à la question, au code, à l'état, aux événements et à la trace | prompt + outils |
| Plafonds : appels au LLM par question et itérations assemblage/test | `max_llm_calls`, `max_iterations` |
| Ancrage : valeurs hexadécimales et nombres de cycles cités mais non lus sont signalés | `ungrounded_values` |
