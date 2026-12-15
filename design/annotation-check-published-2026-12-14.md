# Mode annotation — contrôle complet de la version publiée (14 décembre 2026)

Version contrôlée : **0.3.1261**, `origin/main` = `b4c7316b`, build `tools/release/build.py --out build/annotation-general-app
--channel dev --preview` (faux agent dans `build/annotation-general-app-test`). Contrôle, pas correction : aucun code du produit
n'est changé. Seule modification : un harnais de test (`tests/chat/final/c1_hidden_desktop.py`, voir § 3).

## 1. Ce qui a tourné (hors écran)

| Passage | Commande | Résultat |
|---|---|---|
| Partie sans fenêtre du test général | `python tests/annotation-general/run.py --day` | **VERT** (14 suites réussies, 19 min 34 s) ; 3 suites en attente de fusion, pas lancées : `permission-keys-page`, `first-launch-page` (lot 2), `real-trial-records` (lot 5). 87 lignes de l'inventaire prouvées, 0 échec, 29 seulement la nuit |
| Clic sur la bulle, vrai navigateur, bureau caché (C1) | `python -X utf8 -I tests/chat/final/c1_hidden_desktop.py build/annotation-general-app <label> --delays 0.3,1.5` | 1 rouge sur 4 passages → défaut du test, corrigé (§ 3) ; après correction 2 / 2 et 2 / 2 |
| Même chose, page du chat retardée | `… c1_hidden_desktop.py build/annotation-general-app <label> --warm 4000` | 1 / 1, deux fois |
| Carte d'un iframe d'un autre site, bureau caché | `python -X utf8 -I tests/annotations/iframe-demo/card_hidden_desktop.py build/annotation-general-app [--layout side]` | vert en haut et sur le côté |
| Bulle au défilement et à la remise en page, bureau caché (harnais de la PR #179, joué sur la version publiée) | `python -X utf8 -I tests/chat/final/lot4_hidden_desktop.py build/annotation-general-app pub` (fichier pris sur `VALXXII/annotation-lot4`) | **5 / 10** — défauts du produit, voir § 2 (D1 à D4) |
| Circuit des autorisations, bulle et panneau, bureau caché | `python -I tests/chat/permission_circuit.py --journey bulle` puis `panneau` (avec `tests/chat/lot2_desktop.py` pris sur `VALXXII/annotation-lot2`) | vert, vert |
| Carte d'autorisation au clavier (O10), bulle et panneau, bureau caché | `python -I tests/chat/permission_keys_o10.py --journey bulle` puis `panneau` (fichiers de `VALXXII/annotation-lot2`) | bulle 26 / 32, panneau 17 / 33 → **défauts du test** (§ 3) ; bulle avec le harnais corrigé : 31 / 32 (le 32ᵉ : l'empreinte de la vraie configuration de Claude, changée par l'application Claude Desktop du propriétaire, pas par le test, § 3) |

Garde-fou : chaque navigateur de test avec `BROWSER_ANNOTATIONS_TEST=1`, faux agent existant, dossier personnel scellé. Aucune
ligne « AGENTS … ready <version> » venant d'un navigateur de test : les seules lignes de ce type sont celles des faux CLI des
tests unitaires (`real_agents_test`, autotest du garde-fou).

## 2. Les sept zones

| Zone | Couvert hors écran par | Résultat | Défauts | Pas couvert hors écran (nuit) |
|---|---|---|---|---|
| Bulle | `chat-units` (placement #130 C, contrats C1–C3, E1–E5, M1–M16), `chat-panel`, `replay-opening`, `page-v4`, `page-frames`, `c1_hidden_desktop`, `lot4_hidden_desktop` | vert, sauf `lot4_hidden_desktop` 5 / 10 | **D1** remise en page, **D2** place pas redite après un défilement, **D4** pas revenue à sa place | ouverture < 150 ms, suivi ± 2 px (objectifs), coins DWM, entrée sans image intermédiaire : `comment-v2`…`v5b`, `journeys`, `monkey` |
| Bords de la fenêtre | `chat-units` (#130 C : bulle entière, glisse le long de son côté), `replay-opening`, `lot4_hidden_desktop` (règles 5 et 6) | **rouge** sur la règle 5 | **D3** bulle coupée par le bas pendant un défilement | `comment-129-130` (bas de fenêtre, vrai clic sur Autoriser), `r44_…`, `r47_autorisation_defilement`, `comment-v5` (bords, R39b) |
| Petites fenêtres | `chat-units` (« #130 C: a small window — slid along its side ») seulement, modèle de placement | vert | aucun vu | **rien en vrai navigateur hors écran** : `m15_defilement_puis_redimensionnement`, monkey (zone réduite à 1458 × 444, O5) |
| Menu des modèles | `chat-panel` (menus, #129 page), `model-switch-128`, `chat-units`, `c1_hidden_desktop` (modèles lus du faux agent) | vert | aucun | menu dans la bulle au-dessus de tout, non coupé : `comment-129-130`, `panel-model-click`, `r42_modele`, `e2_…`, `e3_…` |
| Autorisations (carte) | `chat-panel` (bloc « perm »), `fake-agent`, `permission_circuit` bulle + panneau, `permission_keys_o10` bulle (harnais corrigé) | vert | aucun défaut du produit (les rouges O10 sont du test, § 3) | clavier dans le panneau (harnais à réparer, § 3), vrai clic sur Autoriser : `comment-129-130`, `perm_clic_de_retour`, `r47_…` |
| Projet local / site en ligne | `annotation-units` (`annotation_sites_test` : local allumé, en ligne et réseau local éteints, fenêtre privée), `chat-units` (`chat-local.h`, dossier du projet, port), `c1_hidden_desktop` (dossier trouvé par le port) | vert | aucun | `lot-r` (`local_en_ligne`, fichier local, fenêtre privée) |
| Chat | `chat-units`, `chat-panel`, `fake-agent`, `snapshots` (« Tout annuler »), `annotations` (magasin, pont MCP), `acp --quick --no-console`, `agent-guard` | vert | aucun | `chat-v1`, `v12`, `r43`, connexion en console et vrais téléchargements (`acp` complet), essais réels (lot 5) |

### Défauts du produit (version publiée 0.3.1261)

Tous reproduits par `tests/chat/final/lot4_hidden_desktop.py` (page de test : une carte dans le flux, la bulle à sa droite),
5 fois sur 5 identiques à la mesure de la PR #179 sur main. **La PR #179 (`VALXXII/annotation-lot4`, ouverte, pas fusionnée) les
corrige tous les quatre** ; rien d'autre à dispatcher pour eux.

| # | Reproduction | Attendu | Obtenu | Code soupçonné |
|---|---|---|---|---|
| D1 | Bulle ouverte à droite de la carte ; la carte passe de 491 à 428 px de large, puis descend de 50 px | bulle à 12 px du bord droit de la carte, haut à −4 | 75,3 px du bord (le bord d'avant), haut −4 | `src/chat-bubble.h` `AnchorOf` / `Anchored` : décalage pris depuis le bord **gauche** de l'élément ; la page ne signale la remise en page qu'à la vérification suivante (250 ms) — `src/annotation-script.h` |
| D2 (E4) | Bulle ouverte, la page défile puis s'arrête | la place autour de la bulle (`layout.room`) redite à la page après l'arrêt | rien dit avant le clic suivant | `src/chat-comment.h` : place offerte mesurée seulement à un nouveau clic ou une nouvelle taille (PR #179 : `SettleBubble`) |
| D3 (#130 C règle 5) | La page défile jusqu'à ce que la carte soit tout en bas de la zone de page (carte entière à l'écran) | bulle entière, 8 px au-dessus du bas | bulle coupée : 83 px visibles sur 126 | `src/chat-comment.h` / `src/chat-bubble.h` : pendant un défilement la bulle suit seulement son élément (PR #179 : `ChatBubble::Stay`) |
| D4 (règle 6) | La carte sort de l'écran puis revient | bulle à sa place (+12, −4) | encore à 75,3 px (suite de D1) | idem D1 |

## 3. Les rouges du test (pas du produit)

1. **C1, « turn never ended »** (1 fois sur 4). Le harnais appuyait sur Entrée 1 s après l'ouverture de la bulle. Ce jour-là
   la page n'avait pas encore le dossier du projet (trouvé 2 s plus tard, machine chargée) : « Envoyer » ne fait rien sans
   dossier (`assets/chat-panel/panel.js`, `canSend`), c'est voulu. **Corrigé sur cette branche** :
   `tests/chat/final/c1_hidden_desktop.py` attend « CHAT session start: ready » avant d'écrire. Après : 2 / 2, 2 / 2, 1 / 1.
2. **O10 bulle, « Entrée maintenue »** (reproduit à chaque fois). Le harnais relâchait la première Entrée puis commençait
   l'appui maintenu par un **nouvel** appui ; sur cette machine il arrivait 637 ms après l'apparition de la carte, donc après
   les 600 ms : il autorise, à raison (SEC-23 : un appui neuf après 600 ms autorise, une répétition jamais). Les répétitions
   suivantes ont bien été ignorées. Correction du harnais (à porter sur `VALXXII/annotation-lot2`, fichier pas sur main) :
   la première Entrée reste enfoncée et l'appui maintenu la prolonge (`key(VK_RETURN, up=False)`, `hold(…, first=False)`).
   Avec : 31 / 32.
3. **O10 panneau** (17 / 33). Écrit avant le lot R : il ouvrait le panneau par le bouton du bandeau, ce qui lui donnait le
   clavier. Depuis le lot R le panneau est ouvert au démarrage du mode **sans prendre le clavier** (décision du lot R, plan
   § 14) : le bouton n'est plus pressé, le clavier reste dans la fenêtre principale, aucune touche n'atteint la carte. À
   réparer sur `VALXXII/annotation-lot2` : ne presser le bouton que si le panneau est fermé (comme
   `permission_circuit.py`) **et** donner le clavier au panneau comme le fait l'utilisateur (un clic dans la saisie) avant
   les touches. Pas fait ici : pas de façon hors écran prête dans ce harnais.
4. **Empreinte de la vraie configuration de Claude** (1 fois). `%APPDATA%\Claude\claude_desktop_config.json` a été réécrit
   pendant le passage par l'application Claude Desktop du propriétaire (ouverte). Le navigateur de test tourne avec un
   dossier personnel scellé et n'a lancé que le faux agent. La nuit, fermer Claude Desktop avant la tournée, sinon ce
   contrôle peut rougir sans cause dans le produit.

## 4. Programme de nuit (partie à l'écran)

Une seule suite en vraie fenêtre à la fois ; session ouverte, écran non verrouillé, personne au clavier ; **Claude Desktop
fermé** (§ 3, point 4). Dossier de travail préparé (`setup.ps1`, `python build-lottie.py`).

### A. Version publiée (main `b4c7316b`, 0.3.1261) — ≈ 2 h 15

1. `git checkout --detach b4c7316b` (arbre propre), puis
   `python tests/annotation-general/run.py --night --build` — ≈ 2 h 15 (build ≈ 15 min, partie sans fenêtre ≈ 20 min,
   suites du dépôt ≈ 13 min, 13 suites du chat ≈ 15 min, `journeys` ≈ 21 min, `monkey-1..3` ≈ 25 min ; mesures du 22/11 et
   d'aujourd'hui). Suites « en attente de fusion » (lot 2, lot 5, Mode Focus 2) : marquées, pas lancées.
2. Rapport : `build/annotation-general/night/report.md`. Regarder :
   - **bulle et bords** : `comment-129-130` (bulle du bouton bas : glisse le long de son côté, bas à 8 px, Refuser /
     Autoriser à l'écran, vrai clic), `journeys` `r44_grand_element_taille_utilisateur`, `r47_autorisation_defilement`,
     `e4_defilement_puis_menu`, `m15_defilement_puis_redimensionnement` (**petite fenêtre**) ;
   - **défilement** : `comment-v5` (R39 molette / barre / clavier / bords) ; objectif « suivi ± 2 px » attendu manqué (O4) ;
   - **menu des modèles** : `comment-129-130` (#129, menu avec lignes au-dessus de tout), `panel-model-click`, `r42_modele` ;
   - **autorisations** : `perm_clic_de_retour`, `r47_…`, `comment-129-130` ;
   - **local / en ligne** : `lot-r` (`local_en_ligne`, fichier local, fenêtre privée) ;
   - **chat** : `chat-v1`, `v12`, `r43`, `acp` complet (connexion en console, vrais téléchargements de Node.js).
3. Rouges **attendus** sur cette version (déjà connus, corrigés par la PR #179) : monkey « bascule puis clic » (graine 3
   #117 #125, graine 1 #252 : bulle à ≈ 37 px de `div.plan-featured`) ; #98 #173 « R39: a scroll step changed the bubble's
   frame » ; toute coupure de la bulle au bas pendant un défilement (D3). Tout autre rouge est nouveau : à trier.
4. Hors écran mais à rejouer sur le build de nuit (≈ 5 min, aucune fenêtre) :
   `python -X utf8 -I tests/chat/final/c1_hidden_desktop.py build/annotation-general-app nuit --delays 0.3,1.5` et
   `python -X utf8 -I tests/annotations/iframe-demo/card_hidden_desktop.py build/annotation-general-app --layout compact`
   (la disposition « compact » n'a pas été jouée aujourd'hui).

### B. En plus pour la PR #179 (`VALXXII/annotation-lot4`) — ≈ 3 h 10

La branche a 7 commits de retard sur main (fusionnable). Sur son dernier commit, fusionné avec main dans un dossier de travail
à part :

1. `python tests/annotation-general/run.py --night --build` — ≈ 2 h 15. Attendu : plus de « bascule puis clic », plus de
   #98 #173 ; l'invariant « bulle entière » tourne aussi après les défilements (`C130_SCROLL_RULES = True`).
2. Parcours ciblés (≈ 10 min) :
   `CHAT_QA_BUILD=annotation-general-app python tests/chat/final/journeys.py --only o1_regle5_defilement,e4_defilement_puis_menu,m5_bascule_puis_clic,r44_grand_element_taille_utilisateur,r47_autorisation_defilement,e1b_cadre_dans_iframe,r07_r15_r19_r22_details`
   (`o1_regle5_defilement` n'a jamais tourné).
3. Monkey dans les deux autres dispositions (≈ 50 min) : pour `side` puis `compact`,
   `CHAT_QA_TAB_LAYOUT=<side|compact> CHAT_QA_BUILD=annotation-general-app python tests/chat/final/monkey.py --seed <1|2|3>`.
   Attendu : #117 #125 #252, #75 (compact), #98 #173 absents.
4. Hors écran sur le même build (≈ 1 min) :
   `python -X utf8 -I tests/chat/final/lot4_hidden_desktop.py build/annotation-general-app nuit` → 10 / 10 attendu
   (5 / 10 sur la version publiée aujourd'hui).
5. À l'œil : glissement de 120 ms quand la bulle passe dessous ↔ dessus pendant un défilement et après un redimensionnement ;
   avec « Réduire les animations », aucun glissement.

A + B ≈ 5 h 25, plus que la tournée de 3 h. Si une seule nuit : B entier (il rejoue tout le test général sur main + lot 4),
puis A.4 ; A seul la nuit suivante si B montre un rouge dont on veut savoir s'il existait déjà.
