# CinnaClick 1.9.1

## Interface

La page **Tous les modules** regroupe les réglages. Le menu latéral permet de filtrer par **Clics**, **Combat** ou **Filtres**. Utilise **Ctrl + F** pour chercher un module sur toutes les pages. **Échap** efface la recherche.

- Clique sur le nom ou l’interrupteur pour activer le module et ouvrir ses réglages. Un second clic le désactive et les replie. Le changement s’applique dès le clic, même si tu inverses le mouvement de l’interrupteur avant la fin de son animation.
- Le chevron et le clic droit ouvrent ou replient les réglages indépendamment de l’activation. Survole le nom pour lire la description.
- Clique sur une valeur pour la modifier. **Entrée** valide, **Échap** annule et **Tab** passe au champ suivant. Un curseur enregistre sa valeur au relâchement.
- Le journal reste accessible dans **Outils**. Les statistiques de clics sont disponibles dans **Comparer**.

## CPS Limiter

Le module **CPS Limiter** propose un plafond de 1 à 40 CPS, désactivé par défaut et préréglé à 15 CPS. L’interrupteur et le curseur se sauvegardent dans la section `[CpsLimiter]` de `CinnaClick.ini`. Changer de mode conserve cette limite et les deux profils gardent leurs propres valeurs.

Le même plafond s’applique séparément au clic gauche et au clic droit. Le premier appui physique est immédiat et compte dans la limite. Les clics manuels restent libres, même si plusieurs appuis manuels dépassent le plafond. Relâcher le bouton ne remet pas la seconde à zéro.

Le limiteur intervient après Smart Clicking. Il supprime les répétitions excédentaires sans les reporter. Les pointes courtes de Drag Click restent possibles dans la limite du nombre de clics sur une seconde. Avec Perfect Hit, il garde de la marge pour l’ouverture et, si l’anticipation est active, pour la reprise à 460 ms. En Drag Click avec anticipation et un plafond de 5 CPS ou plus, le limiteur peut réserver deux places pendant les rafales dans le vide ou un flash sans horaire connu. Il privilégie la reprise et le premier clic disponible après le flash. Le plafond reste prioritaire si la marge est insuffisante. Une valeur très basse peut faire manquer des frappes.

Dans **Comparer**, chaque plafond actif apparaît avec le profil du clic gauche. Pour mesurer l’effet, alterne des duels de 30 secondes avec le limiteur désactivé puis activé en gardant les autres réglages identiques. Compare les dégâts et les ouvertures côté serveur en plus des fenêtres à 450–470 ms dans le journal.

## Drag Click

Active **DragClick** pour régler les rafales. Trois curseurs actualisent un aperçu sur une seconde. Désactive **DragClick** pour retrouver la plage de CPS classique du clic gauche. Le clic droit, la touche de bascule et les listes de cases conservent leurs réglages.

| Curseur | Plage | Défaut |
|---|---|---|
| Pic de la rafale | 25 à 40 CPS | 36 CPS |
| Clics par rafale | 3 à 10 | 6 |
| Pause entre le dernier clic et le suivant | 70 à 450 ms | 250 ms |

Hors combat, chaque intervalle de la rafale utilise une cadence tirée entre le pic moins quatre et le pic. Le premier appui physique compte comme premier clic. Relâcher le bouton annule immédiatement la suite de la rafale.

En combat, **Perfect Hit** peut écourter la pause dès l’arrivée d’un joueur sous le viseur. Avec **Anticipation** et un flash daté, il recale la rafale sur la reprise en prévoyant jusqu’à deux clics préparatoires. Un réveil tardif du minuteur peut faire sauter une préparation. Smart Clicking et le plafond restent actifs. Un nouveau dégât recale la prévision. Un changement de cible annule la prévision précédente. Seul un essai en jeu permet de mesurer les dégâts obtenus.

Dans **Comparer**, sélectionne le profil Drag Click. La ligne **Reprises à 450–470 ms** compte les intervalles entre deux signaux de dégâts où au moins un clic a été envoyé de 450 à 470 ms après le premier signal, pauses incluses. Elle ne permet pas de déduire quel clic a causé le dégât. Pour comparer avec Classique, garde Perfect Hit, son anticipation, Smart Clicking et la case identiques sur le banc de 30 secondes.

## Options de combat

**Smart Clicking** filtre les répétitions automatiques du clic gauche pendant le flash de dégâts de la cible visée. L’option est désactivée par défaut. Le clic physique, le clic droit et les règles de case, d’inventaire et de pioche conservent leur fonctionnement.

**Perfect Hit** inclut automatiquement l’avance du premier coup. Quand un joueur entre sous le viseur pendant un maintien commencé dans le vide, le prochain clic gauche peut partir dès 25 ms après la dernière frappe dans le vide. L’option **Anticipation** ne concerne que les reprises après un dégât. Le serveur détermine qui a infligé le premier dégât.

La version 1.7.1 conserve la valeur de Perfect Hit et retire l’ancienne clé `FirstHit` du fichier INI. Les anciens journaux gardent les deux réglages tels qu’ils étaient pendant le duel.

Le banc Bedrock local mesure aussi ces manches. Voir [le banc First Hit](bench/README.md).

AutoClicker pour [Cinnabar](https://github.com/cinnabar-mc/cinnabar) sous Windows x64. Le premier clic physique passe immédiatement. Les répétitions nécessitent de maintenir le bouton et de sélectionner une case autorisée de la barre rapide.

## Installation

1. Placer `CinnaClick.exe` dans un dossier accessible en écriture. Pour une mise à jour, fermer l’application et conserver le fichier `CinnaClick.ini` à côté de la nouvelle version.
2. Dans les paramètres de Cinnabar, ouvrir **Mods**, importer `CinnaClickHand.wasm` et conserver ce nom. Accorder les autorisations `player_state`, `clock` et `settings`, puis activer le module. Si ce module en version 1.2 est déjà actif, cette étape est inutile.
3. Pour utiliser le journal de combat, **Smart Clicking** ou **Perfect Hit**, importer `CinnaClickHit.wasm` **version 1.8** sous ce nom. Activer les autorisations `players`, `entities`, `player_state`, `controls`, `clock` et `settings`. Le module lit le mouvement avec `player_state` et ne demande aucune commande de déplacement.
4. Lancer `CinnaClick.exe`, cocher **Perfect Hit** si souhaité et vérifier le numéro de case en jeu. Activer les répétitions avec la touche affichée (**F6** sur une nouvelle installation) et maintenir le clic gauche.
5. Relâcher le bouton pour arrêter les répétitions. Une nouvelle pression sur le raccourci ou le bouton **Tout arrêter** désactive les deux côtés.

## Smart Clicking

Active **Smart Clicking** ou déplie sa carte pour régler le filtre. **Par défaut** restaure les valeurs initiales. Les réglages sont enregistrés dans la section [SmartClicking] du fichier INI.

| Réglage | Défaut | Effet |
|---|---|---|
| Seuil bas | 2 à 3 | Le temps restant doit être strictement supérieur à ce seuil. |
| Seuil haut | 9 à 10 | Le temps restant peut être égal à ce seuil. |
| Probabilité | 100 % | Un tirage par flash observé, indépendant des tirages de CPS. |
| Durée max. | 10 à 10 | À 10, aucun raccourcissement. En dessous, la prochaine répétition prévue peut passer après la limite de ticks vides. |
| Smart HurtTime | Désactivé | Étend la fenêtre après une reprise sur la même cible, avec une estimation du temps de récupération. |

Le module estime le temps restant de 10 à 0 ticks de 50 ms depuis le début du flash. Il compare deux positions projetées sur un tick, avec la vitesse horizontale observée puis avec la réduction de Skid à 60 %. Le filtre peut intervenir quand la seconde position est aussi loin ou plus loin des boîtes de la cible. La physique des collisions, le sprint et le compteur interne de récupération de Java ne sont pas directement disponibles dans cet adaptateur. Une cible déjà en plein flash lors de son acquisition, des données périmées, un mouvement inconnu ou une restriction du serveur suspendent le filtrage.

Le filtre passe après Perfect Hit. Il écarte des répétitions prévues sans les rejouer en rafale, sans créer de clic supplémentaire et sans déplacer l’échéance de 460 ms. Des seuils personnalisés qui couvrent le dernier tick peuvent filtrer cette anticipation. Cette adaptation ne reproduit pas les attaques fictives, la conversion du rayon en tir manqué, le mode de ratio ni les interactions avec les autres modules Java.

Pour mesurer l’effet, conserver les mêmes CPS, la même case, les mêmes réglages de Perfect Hit et de son anticipation. Alterner Smart Clicking activé et désactivé sur le banc. Comparer les coups et les reprises à 10 ticks avec les répétitions envoyées et filtrées. Le menu **Comparer** sépare les profils Smart Clicking. Les pauses intentionnelles peuvent dépasser 100 ms et réduire le nombre d’intervalles classés en continu.

## Tester l’anticipation à 460 ms

Laisser **Perfect Hit** et **Journal local** cochés pendant tout l’essai. Jouer une série avec **Anticipation**, puis une série en décochant uniquement cette option. Conserver la même plage de CPS, la même case et des conditions proches. Pour limiter l’effet de l’ordre des essais, refaire deux séries en inversant cet ordre.

Dans **Comparer**, choisir **Anticipation seule**. Ce mode conserve les essais où Perfect Hit est actif. Regarder la ligne **Médiane en continu**. Chaque intervalle retenu relie deux signaux de dégâts sur la même cible, avec au plus 100 ms entre deux tentatives successives, début et fin compris. La couverture 450–480 ms indique combien de ces intervalles contiennent un clic entre 450 ms incluses et 480 ms exclues après le premier signal. Cette mesure décrit le placement des clics. L’effet sur les dégâts reste à vérifier en jeu.

## Comparer Perfect Hit activé et désactivé

1. Laisser **Journal local** coché. Le journal est activé par défaut. Utiliser une même case autorisée et garder les mêmes CPS, la même cible et si possible des conditions de jeu comparables.
2. Décocher **Perfect Hit**, activer l’auto dans Cinnabar avec le raccourci affiché puis jouer une série. Relâcher le bouton avant de changer de mode.
3. Cocher **Perfect Hit** et rejouer une série. Alterner les modes plusieurs fois. L’option **Anticipation** est enregistrée séparément.
4. Appuyer sur **Comparer**. Le rapport s’ouvre localement dans le navigateur. Le filtre de CPS retient la dernière plage utilisée par défaut. Un second filtre permet d’isoler les séries avec ou sans anticipation. Rouvrir **Comparer** pour actualiser les résultats.
5. Pour comparer des lancements différents, utiliser **Dossier CSV** puis **Charger des CSV** dans le rapport. Sélectionner en une seule fois les fichiers à comparer.

### Lecture du rapport

La mesure principale est la médiane des délais entre deux signaux de dégâts observés sur la même cible. Le calcul exclut les intervalles nuls et ceux de plus de deux secondes. Les changements de cible, de case ou de réglage, les interruptions et les morts séparent les séries. Une comparaison demande au moins un intervalle mesurable par mode. Le rapport signale les petits échantillons.

Les clics physiques, les répétitions normales, les clics avancés et les anticipations sont comptés séparément. Le rapport retient une attaque admise par le client dans les 500 ms suivant un clic gauche enregistré et un signal de dégâts sur la même cible dans les deux secondes qui suivent une attaque retenue. Ces durées sont des critères de rapprochement. Cinnabar ne fournit ni l’auteur des dégâts ni leur montant. Plusieurs joueurs peuvent toucher la même cible. Les dégâts reçus incluent toutes les causes pendant la période active.

### Stockage et horodatage

Un CSV par lancement est créé dans `%LOCALAPPDATA%\CinnaClick\Combats`. Le bouton **Comparer** crée un instantané HTML à côté du CSV. Les fichiers restent locaux et sont conservés jusqu’à leur suppression manuelle. Le CSV utilise des points-virgules comme séparateurs.

Le journal enregistre pendant que l’auto est activé, Cinnabar au premier plan et le curseur masqué. Les appuis et répétitions sont limités aux boutons actifs et cases autorisées, avec le filtre de pioche. Les clics droits figurent dans le CSV et sont exclus du comparatif de combat. Décocher **Journal local** arrête l’ajout au CSV. Le composant Cinnabar conserve son tampon temporaire de transmission tant qu’il est chargé, y compris si l’application est fermée.

| Champ CSV | Sens |
| --- | --- |
| `utc_ms` | Millisecondes Unix du clic ou du premier relevé de l’événement. Le rapport affiche l’heure locale. |
| `run` | Période continue pour une configuration et une case données. |
| `event` | Début et fin, appui, répétition, avance, anticipation, attaque, dégât, mort ou interruption de mesure. |
| `perfect_hit`, `anticipate` | Réglages actifs à l’instant du relevé. |
| `first_hit`, `smart_clicking` | État de l’aide à l’ouverture et du filtre de répétitions. À partir de la version 1.7.1, `first_hit` suit `perfect_hit`. L’événement `left_first` signale une avance effective à l’ouverture. |
| `smart_chance`, `smart_start_*`, `smart_end_*`, `smart_duration_*`, `smart_hurttime` | Paramètres du filtre. Une ligne `smart_filtered` correspond à une répétition écartée, exclue du total de clics envoyés. |
| `slot`, `cps_min`, `cps_max` | Case et plage classique enregistrée pour le bouton concerné. |
| `cps_limit` | Plafond par bouton, ou 0 si le limiteur est désactivé. Les événements `cps_limited` et `right_limited` correspondent à des répétitions écartées. `hold_release` marque le relâchement du clic gauche en mode Classique limité. |
| `drag_click`, `drag_peak`, `drag_length`, `drag_pause_ms` | État, pic, nombre de clics et pause du mode Drag Click gauche. L’événement `drag_release` marque la fin du maintien. |
| `target`, `distance_cm` | Numéro temporaire de la cible et distance d’attaque en centièmes de bloc. Zéro si indisponible. |
| `advance_us` | Avance de la répétition par rapport à l’échéance prévue, en microsecondes. |
| `sequence` | Ordre des événements de combat fourni par Cinnabar. |
| `phase` | Pour un clic, 0 sans cible, 1 flash, 2 disponible, 3 anticipation, 4 restreint, 5 indisponible. |

Le module date le premier relevé côté client. Les images du jeu, le réseau et les lots de quatre événements limitent la précision. Les lignes peuvent arriver dans le désordre du fait de l’écriture asynchrone. Trier par `utc_ms` pour reconstruire la chronologie. L’historique antérieur au chargement du module est écarté et les interruptions détectées sont marquées `gap`. Les clics initiaux restent immédiats, un fil séparé écrit le journal.

## Perfect Hit

L’option est désactivée par défaut. Elle concerne uniquement le clic gauche maintenu sur une case autorisée. Quand une cible vivante est sous le viseur et disponible, le prochain clic peut être avancé à 50 ms du précédent. En mode Classique, avec une plage de 13 à 17 CPS, la cadence peut donc atteindre 20 CPS sur cette cible. Les clics déjà prévus à 20 CPS ou plus gardent leur rythme. Le compteur **clics avancés** mesure les répétitions déplacées dans le temps. Seul le serveur décide des dégâts.

Avec **Anticipation**, le module horodate le début du flash sur la cible suivie. Si un dégât a été observé au relevé précédent sur la même cible et la même vie, le module conserve cet horodatage. Un nouveau signal de dégât sur la même vie recale la prévision si le flash est toujours visible. En mode Classique, pour une plage allant jusqu’à 20 CPS, l’application examine les prochaines répétitions de la cadence déjà tirée. Elle conserve un clic prévu entre 450 et 470 ms. Si nécessaire elle avance des répétitions préparatoires, puis vise 460 ms. Chaque répétition avancée pour préparer une reprise reste espacée d’au moins 50 ms de l’appui précédent. Le premier clic physique reste immédiat.

Le journal distingue les clics préparatoires (`left_prepare`), les clics anticipés (`left_lead`) et les autres avances (`left_advanced`). Le rapport 1.5 lit aussi les CSV 1.4. Les deux versions peuvent être comparées séparément en chargeant leurs CSV respectifs.

En cas de perte récente de la cible, le module vérifie son retour à chaque image disponible entre 450 et 470 ms, au maximum une fois par milliseconde. Cette vérification exige une reprise connue.

Décocher l’anticipation pour attendre la fin observée du flash. La prévision est annulée si la cible change, si le jeu perd le focus ou si les observations sont espacées de plus de 50 ms. Si le viseur quitte la cible pendant 300 ms au maximum, le module peut retrouver le début du flash à son retour. Il vérifie la session, la dimension, la cible et sa vie. Il faut que le flash soit toujours présent et daté de moins de 500 ms. Une visée ambiguë ou un menu annule le suivi. En l’absence de cible, le logiciel peut retarder un clic dans le vide pour garder la place de la reprise, sans déclencher de frappe anticipée. Un flash déjà en cours sans horaire vérifié ne lance aucune prévision. La valeur de 460 ms est une hypothèse de test. Le délai réel dépend de la partie, du serveur et du réseau.

Le module utilise la cible désignée par Cinnabar parmi les 16 entités proches observées. Il exclut les cibles mortes, les entités hors du rayon de visée et les créatures sans donnée de vie. Si le signal manque, le clic gauche reprend sa cadence ordinaire. Le premier appui physique reste immédiat. Les répétitions s’arrêtent au relâchement. Viser un bloc ou utiliser le clic droit ne déclenche aucune accélération.

Le fichier local `CinnaClickHit.settings.json` transmet la phase, un compteur de changement de cible, l’heure de l’observation et un tampon de 64 événements de combat au maximum. Aucun nom, identifiant de joueur ou emplacement n’y figure. Les changements de phase sont transmis dès le relevé suivant, avec une écriture asynchrone. Les fenêtres anticipées expirent après 50 ms et les fenêtres normales après 180 ms. La latence et les règles du monde peuvent décaler la fenêtre réelle. Tester dans un monde qui autorise ces réglages.

## Réglages

| Option | Fonctionnement |
| --- | --- |
| Raccourci | Cliquer sur la touche affichée pour la modifier. Échap annule. Le raccourci fonctionne uniquement dans la fenêtre de jeu. |
| Cases 1 à 9 | Les cases en bleu autorisent les répétitions. Chaque bouton possède sa propre liste. **Aucun** laisse le bouton entièrement manuel. |
| Clic gauche et clic droit | Activer chaque bouton séparément. Le clic gauche est activé dans les configurations existantes qui ne possèdent pas encore le réglage LeftEnabled. |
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

L’exécutable est produit dans `build/Release/CinnaClick.exe`. Pendant une partie, `build/Release/monitor_tests.exe --live` vérifie la barre rapide et `build/Release/monitor_tests.exe --live-hit` vérifie la réception des signaux du module. Ces tests ne produisent aucun clic.

Pour reconstruire les modules, utiliser [wasm-tools](https://github.com/bytecodealliance/wasm-tools) 1.264.0 et Rust stable avec la cible `wasm32-unknown-unknown`. Le paramètre facultatif `-Test` utilise Node.js. Les tests Python utilisent `wasmtime==51.0.0` et fournissent des données simulées aux composants compilés.

```powershell
.\mod\build.ps1 -WasmTools wasm-tools -Test
.\mod\hit\build.ps1 -WasmTools wasm-tools
py tests\component_test.py
py tests\hit_component_test.py
node tests\report_tests.cjs
build\Release\journal_tests.exe --live
```

## Références Cinnabar

- [Interface du joueur et de l’équipement](https://github.com/cinnabar-mc/cinnabar/blob/a42e057e1c47bd1e115bcf8883f6e514ce2cb3f7/crates/mod-api/wit/extension.wit)
- [Calcul de la cible visée](https://github.com/cinnabar-mc/cinnabar/blob/a42e057e1c47bd1e115bcf8883f6e514ce2cb3f7/app/src/modding/module_observations.rs)
- [Durée de référence du flash](https://github.com/cinnabar-mc/cinnabar/blob/a42e057e1c47bd1e115bcf8883f6e514ce2cb3f7/crates/render-api/src/legacy_combat.rs)
- [Fichier de réglages du module](https://github.com/cinnabar-mc/cinnabar/blob/a42e057e1c47bd1e115bcf8883f6e514ce2cb3f7/docs/modding/src/guides/settings-and-storage.md)
- [Capture et visibilité du curseur](https://github.com/cinnabar-mc/cinnabar/blob/a42e057e1c47bd1e115bcf8883f6e514ce2cb3f7/crates/client-shell/src/physical_input.rs)
