# Guide d'utilisation

## 1. Installer et construire

Sous Ubuntu ou WSL :

```bash
sudo apt update
sudo apt install -y build-essential gdb make python3 gputils git valgrind cppcheck
make          # produit build/libpic10sim.so, build/libpic10sim.a et build/p10sim
make test     # lance les 10 programmes de test C
```

Sous Windows, utilisez WSL (recommandé). Avec MSYS2/MinGW, `make` produit `libpic10sim.dll`
(le Makefile détecte `OS=Windows_NT`).

## 2. Écrire, assembler et simuler un programme

1. Écrivez un fichier assembleur `gpasm` (voir `examples/asm/blink.asm`). Le PIC10F200 n'a
   **pas** d'instruction `ADDLW` ni `SUBLW` ; ses constantes passent par `MOVLW`, `IORLW`, `ANDLW`, `XORLW`.
2. Assemblez : `gpasm -o blink.hex blink.asm`.
3. Simulez : `./build/p10sim -c 1000 blink.hex`.

Conseils pour les broches : après un reset, `OPTION = 0xFF` donne `T0CS = 1`, ce qui désactive la
sortie de **GP2**. Pour utiliser GP2 en sortie, commencez par `movlw b'11011111'` puis `option`.

## 3. L'outil console `p10sim`

| Option | Effet |
|---|---|
| `-c N` | Nombre de cycles à exécuter (défaut 100 000) |
| `-b ADDR` | Point d'arrêt (répétable) |
| `-p P=L` | Impose la broche P (0–3) au niveau L (0, 1, -1) |
| `-p P=L@C` | Idem, au cycle C (stimulus daté) |
| `-w`, `--wdt-period N` | Active le WDT, période en cycles |
| `-m` | GP3 configurée en MCLR |
| `-d DEBUT:N` | Désassemble N mots |
| `--json` | Sort l'état, la trace et les événements en JSON |

Exemple : simuler un bouton sur GP3 (entrée) qui s'enfonce au cycle 200 :

```bash
./build/p10sim -p 3=0@0 -p 3=1@200 -c 1000 programme.hex
```

La sortie contient l'état, la RAM, la pile, un chronogramme texte (`#` = haut, `_` = bas) et les événements.

## 4. Lire un résultat

```
PIC10F200 - cycles=301  PC=0x004  W=0x00
STATUS=0x18 (C=0 DC=0 Z=0 PD=1 TO=1)  FSR=0xE0  TMR0=0x2B
Chronogramme (0 a 301 cycles, '#'=haut '_'=bas) :
GP0 |__#######_________#######________########________#######_______|
```

Le chronogramme est mis à l'échelle sur 64 colonnes. Pour les valeurs exactes, utilisez `--json`
et lisez les `cycle` de la trace.

## 5. Déboguer

1. Cherchez les **événements** (`Evenements : ...`) : E01 (pile débordée), E02 (retour sans appel),
   E03 (adresse inexistante), E08 (instruction invalide)…
2. Posez un point d'arrêt (`-b 0x10`) et regardez l'état.
3. Désassemblez (`-d 0:32`) pour vérifier le code réellement chargé.

## 6. L'agent IA

```bash
export ANTHROPIC_API_KEY="votre-clé"
cp scripts/config.example.json config.json
python3 scripts/p10_agent.py --config config.json
```

- Il informe de ce qui sera envoyé au LLM et demande l'autorisation.
- **Poser une question** : l'agent lit l'état avec `get_state`, puis répond. Toute valeur citée
  (`0x..`, nombre de cycles) qui n'a pas été lue dans le simulateur est signalée par un
  avertissement d'ancrage.
- **Faire rédiger un programme** : l'agent propose le code ; **vous validez** l'écriture du fichier
  et le lancement de `gpasm` ; il charge le HEX, l'exécute, compare le résultat et corrige
  (au plus `max_iterations` fois).
- **Déboguer** : donnez-lui un programme ; il consulte événements, état, trace et désassemblage
  et cite cycle, PC et registres.
- Journal : `agent_log.jsonl` (requêtes, appels d'outils, réponses, sans la clé).
- **Mode dégradé** : `--no-llm`, absence de clé ou de réseau → commandes locales `/load`, `/run N`,
  `/step N`, `/state`, `/trace`, `/events`, `/dis ADDR N`, `/pin P L`, `/quit`.

## 7. Utiliser la bibliothèque depuis Python

```python
from p10sim import P10Sim
with P10Sim() as sim:
    sim.load_hex("examples/hex/blink.hex")
    sim.run(1000)
    print(sim.state()["pc"], sim.trace()["edges"][:2])
```

## 8. Tout vérifier

```bash
make check    # tests C, ASan/UBSan, valgrind, cppcheck, tests Python
make clean
```

## 9. Dépannage

| Message | Cause probable |
|---|---|
| `bibliotheque introuvable` | Lancez `make lib` ou définissez `P10_LIB` |
| `ligne Intel HEX mal formee` | Fichier non HEX ou sautant des lignes |
| `adresse, broche ou valeur hors plage` | Programme de plus de 256 mots, ou HEX d'un autre composant |
| `LLM indisponible` | Pas de réseau, clé absente ou quota épuisé : utilisez les commandes locales |
