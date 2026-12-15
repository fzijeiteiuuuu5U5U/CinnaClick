# CinnaClick

AutoClicker pour [Cinnabar](https://github.com/cinnabar-mc/cinnabar) sous Windows x64. Le premier clic physique passe immédiatement. Les répétitions nécessitent de maintenir le bouton et de sélectionner une case autorisée de la barre rapide.

[**Télécharger la version 1.2.0**](https://github.com/fzijeiteiuuuu5U5U/CinnaClick/releases/tag/v1.2.0) · [Application Windows](https://github.com/fzijeiteiuuuu5U5U/CinnaClick/releases/download/v1.2.0/CinnaClick.exe) · [Module Cinnabar](https://github.com/fzijeiteiuuuu5U5U/CinnaClick/releases/download/v1.2.0/CinnaClickHand.wasm)

## Installation

1. Télécharger `CinnaClick.exe` et `CinnaClickHand.wasm` depuis la même version. Placer l’application dans un dossier accessible en écriture.
2. Dans les paramètres de Cinnabar, ouvrir **Mods**, importer `CinnaClickHand.wasm` et conserver ce nom. Accorder les autorisations `player_state`, `clock` et `settings`, puis activer le module. Si ce module en version 1.2 est déjà actif, cette étape est inutile.
3. Lancer `CinnaClick.exe`. En jeu, vérifier que le numéro de case s’affiche. Appuyer sur **F6** pour activer les répétitions puis maintenir le clic gauche. Le raccourci peut différer si un fichier de réglages existe déjà.
4. Relâcher le bouton pour arrêter les répétitions. Une nouvelle pression sur le raccourci ou le bouton **Tout arrêter** désactive les deux côtés.

## Réglages

| Option | Fonctionnement |
| --- | --- |
| Raccourci commun | Cliquer sur la touche affichée pour la modifier. Échap annule. Le raccourci fonctionne uniquement dans la fenêtre de jeu. |
| Cases 1 à 9 | Les cases en vert autorisent les répétitions. Chaque bouton possède sa propre liste. **Aucun** laisse le bouton entièrement manuel. |
| Clic droit | Cocher pour activer sa répétition indépendamment des cases du clic gauche. Désactivé au départ. |
| CPS min et max | Chaque bouton choisit une valeur entière dans sa plage avant chaque intervalle. Valeurs initiales de 13 à 17 CPS. Utiliser deux valeurs égales pour une cadence fixe. |
| Pioche | Le clic gauche reste manuel avec une pioche, même si la case est autorisée. |
| Inventaires et coffres | Les deux boutons restent manuels lorsque le curseur Windows est visible. Cette détection inclut les autres menus à curseur visible. |

Les réglages sont enregistrés dans `CinnaClick.ini` à côté de l’exécutable. L’application démarre désactivée. Après une perte de focus, un nouvel appui physique est nécessaire.

## Détection de la case

Le module WebAssembly lit l’équipement du joueur à travers l’interface de Cinnabar. Il enregistre uniquement la catégorie de l’objet et la case sélectionnée dans `%LOCALAPPDATA%\Cinnabar\mods\CinnaClickHand.settings.json`. La valeur `{"hand":2,"slot":4}` correspond à une pioche en quatrième case.

Le module actualise le fichier à chaque changement de catégorie ou de case, puis toutes les quatre secondes tant que la sélection reste connue. Un fil séparé surveille ce fichier. Une case inconnue suspend les répétitions. Un état antérieur au lancement du jeu ou vieux de plus de 9,5 secondes est ignoré. La prise en compte d’un changement dépend du prochain relevé de Cinnabar et de l’écriture locale.

## Compiler et tester

Prévoir Visual Studio 2022 ou Build Tools, MSVC v143, le SDK Windows et CMake 3.20 ou plus. Exécuter les commandes suivantes à la racine du dépôt.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

L’exécutable est produit dans `build/Release/CinnaClick.exe`. Pour vérifier l’arrivée de deux états successifs, lancer `build/Release/monitor_tests.exe --live` pendant une partie. Ce test ne produit aucun clic.

Le module est fourni compilé. Pour le reconstruire, utiliser [wasm-tools](https://github.com/bytecodealliance/wasm-tools) 1.264.0. Le paramètre facultatif `-Test` exécute les vérifications avec Node.js. Le dernier test utilise Python avec `wasmtime==51.0.0` et fournit des inventaires simulés au composant final.

```powershell
.\mod\build.ps1 -WasmTools wasm-tools -Test
py tests\component_test.py
```

## Références Cinnabar

- [Interface du joueur et de l’équipement](https://github.com/cinnabar-mc/cinnabar/blob/a42e057e1c47bd1e115bcf8883f6e514ce2cb3f7/crates/mod-api/wit/extension.wit)
- [Fichier de réglages du module](https://github.com/cinnabar-mc/cinnabar/blob/a42e057e1c47bd1e115bcf8883f6e514ce2cb3f7/docs/modding/src/guides/settings-and-storage.md)
- [Capture et visibilité du curseur](https://github.com/cinnabar-mc/cinnabar/blob/a42e057e1c47bd1e115bcf8883f6e514ce2cb3f7/crates/client-shell/src/physical_input.rs)
