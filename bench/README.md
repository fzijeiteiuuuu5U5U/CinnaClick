# Banc First Hit pour Bedrock

Rejoins `127.0.0.1:19546` avec Cinnabar sur le PC du serveur. Laisse CinnaClickHit et la journalisation actifs. Active l’auto, sélectionne une case autorisée à main nue et accroupis-toi une seconde. Relâche la touche, reste en place et maintiens le clic gauche pendant le décompte de trois secondes puis pendant les **30 secondes** de combat. Le buddy apparaît à 2,5 blocs. Les deux joueurs résistent au recul et récupèrent de la vie.

## Départ synchronisé

La v5 vérifie deux répétitions gauches automatiques dans le vide, sur la même case et pendant la même période de jeu. Le journal de combat doit être actif. Si tu commences à cliquer tard, le buddy attend jusqu’à cinq secondes supplémentaires. Le chat affiche tes réglages dès que le départ est confirmé.

Le pack contacte le contrôleur Python sur `127.0.0.1` avec un port local attribué au lancement. Seule l’initialisation passe par la console. L’instant où CinnaClickHit voit le joueur sous le viseur arrive directement dans le script Bedrock. Si la visée n’est pas confirmée dans les 2,5 secondes après l’apparition, le départ est annulé. Une frappe très précoce peut empêcher le relevé de la visée. Cet essai ne compte pas comme une victoire ni une défaite.

Le chronomètre part de la détection. La tentative du buddy vise le premier tick à partir de **33 ms** après cette détection, soit la moitié d’une période à 15 CPS. Il tente ensuite un coup trois ticks sur quatre. Les deux horloges utilisent le même PC. Si un tick admissible a déjà été manqué, si la première tentative dépasse 93 ms ou si des dégâts précèdent la détection, le duel s’arrête dès que le script constate l’écart. Le rapport détaille le maintien, la lecture du signal, la transmission et le premier coup. Les duels v4 sont séparés des duels v5.

Depuis CinnaClick 1.7.1, **Perfect Hit** gère aussi l’ouverture. Le chat indique « Ouverture assistée » quand cette aide est active. Une égalité au même tick reste une égalité même si les horodatages des clics diffèrent.

## Lire les résultats

- **Premier contact** indique qui a infligé le premier dégât de mêlée. Deux coups au même tick donnent une égalité, quel que soit l’ordre des événements. Chaque duel fournit une seule ouverture. Le taux de victoire inclut les égalités dans le total.
- **Avancés** compte les clics avancés à l’ouverture. La colonne **Clic** mesure le délai entre la détection et le premier clic enregistré ensuite. Un clic peut ne causer aucun dégât.
- **Reprises à 10 ticks** compte, pour chaque joueur, les intervalles entre deux dégâts infligés au même adversaire. Dix ticks est la référence observée à main nue sur cette arène. Cette estimation ne révèle ni le compteur interne d’invulnérabilité ni le nombre de clics refusés. Le chat affiche les coups et les intervalles par tick.
- **Comparaison des ouvertures** regroupe les duels complets selon les CPS, la case, Perfect Hit, son anticipation et le délai du buddy. Le journal doit confirmer le maintien du clic avant la cible, la détection et les réglages. Les anciens départs et simulations restent hors comparaison.

Le rapport `resultats.html` recalcule les statistiques depuis `trades.jsonl`, les vérifie avec le score enregistré et conserve les anciens duels. Pour comparer les ouvertures, alterne Perfect Hit activé et désactivé sans changer Smart Clicking, les CPS ni la case. Cette comparaison mesure aussi l’effet de Perfect Hit sur les reprises pendant le duel.
La définition du joueur dans le pack reprend [celle de Bedrock 1.26.70.3](https://github.com/Mojang/bedrock-samples/blob/v1.26.70.3/behavior_pack/entities/player.json) et ajoute le groupe de composants du duel.

## Réinstallation dans un dossier de serveur dédié neuf

1. Extrais Bedrock Dedicated Server 1.26.70.3 pour Windows. Copie `server.properties` dans ce dossier puis démarre et arrête le serveur une première fois pour générer le monde FirstHitBench.
2. Serveur arrêté, copie `pack` dans `behavior_packs/firsthit`. Pour une installation neuve, utilise Python avec `nbtlib` et exécute `py prepare_world.py DOSSIER_SERVEUR` pour activer GameTest, le pack et ses permissions. Pour une mise à jour depuis la v4, après avoir remplacé le pack, copie `permissions.json` dans `config/ce238698-72b3-4f4d-95f7-bdba13e52cf2/`. Le fichier de permissions par défaut reste inchangé.
3. Lance `py server.py DOSSIER_SERVEUR`. Le serveur lit les commandes locales `stop`, `list` et `scriptevent cc:smoke` dans `bench-command.txt`. La dernière lance un contrôle de 30 secondes avec deux joueurs simulés quand le serveur est vide.
4. `py compare.py DOSSIER_SERVEUR --open` régénère et ouvre le rapport à partir de `trades.jsonl`, des anciennes manches dans `rounds.jsonl` et des journaux CinnaClick du même PC.
