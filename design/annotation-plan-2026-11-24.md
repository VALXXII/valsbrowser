# Mode annotation — inventaire des bugs, plan de correction et test général (24 novembre 2026)

État lu : `main` au commit `86697e0` (dernière version publiée : **0.3.769**). Aucun fichier du produit n'est modifié par ce
document. Rien n'a été lancé en vraie fenêtre ; seules des suites sans fenêtre ont tourné (résultats au §6).

## 0. En bref

- **Tous les bugs connus ont été recensés : 111 éléments.** 35 de la revue du 21 novembre, 49 retours de test (R1 à R48 +
  R39b), 18 retours plus anciens (annotations V2 et chat V1.2), 4 défauts du rapport de QA du 22 novembre, 3 bugs vus après
  la sortie, #129 et #130.
- **12 sujets sont encore ouverts** (§2.2). Les deux plus gênants sont #130 (boutons Refuser / Autoriser hors de la fenêtre)
  et #129 (menu des modèles vide), déjà en cours de correction ailleurs. Viennent ensuite : un clic qui n'ouvre pas de bulle
  dans certains enchaînements, la bulle qui suit mal au défilement, la bulle mal placée après un redimensionnement.
- **4 bugs sont revenus après avoir été corrigés** (§2.3). Point commun : le correctif a été validé par un test ciblé, pas
  par la série complète.
- **Pourquoi les bugs reviennent.** La série complète en vraie fenêtre n'a jamais tourné en entier sur la version publiée.
  Le 22 novembre, 7 des 11 anciennes suites échouaient : 6 ont été « adaptées » puis pas rejouées, la 7ᵉ échoue encore
  (défilement). Depuis, 4 mises à jour ont touché le chat (0.3.690, 0.3.710, 0.3.715, plus la fusion de sortie) avec des
  vérifications réduites.
- **9 des 35 bugs de la revue n'ont qu'une preuve faible** : ils ne sont prouvés que par un test qui relit le code (il
  vérifie que la ligne existe, pas que ça marche à l'écran).
- **Le plan** (§3) : d'abord un filet de sécurité (lot 0 : le test général, sans changer le produit), puis 5 lots de
  corrections. Chaque lot doit passer le test général en entier avant de sortir.
- **Le test général** (§4) : une partie sans fenêtre (≈ 15 min, faisable en journée) et une partie en vraie fenêtre pour la
  nuit (≈ 1 h 45 à 2 h 15). Il refuse de dire « vert » si une seule suite est sautée, filtrée ou relancée.
- **Décisions** (§5) : les 6 sont prises (24 novembre). #130 l'emporte sur R29, variante C. Annoter reste allumé sur les
  fichiers locaux et en fenêtre privée. Le « lot » est retiré en entier. Un essai réel par agent est autorisé. 150 ms et
  ± 2 px sont des objectifs, pas des conditions de sortie. Builder code l'extinction hors projet local.
- **Lot 0 fait** (§7) : documents de retours commités, diagnostics fusionnés, test général écrit dans
  `tests/annotation-general/`.
- **Lot R (§14), 24 novembre : l'ancien système d'annotation est retiré.** Il ne reste que deux modes, choisis avec
  l'interrupteur du bandeau : Commentaire (bulle) et Panneau (chat à droite). Le lanceur, l'historique des annotations
  (Ctrl+Maj+H), les cartes, l'ancienne note « Ajouter », « Garder en annotation » (Ctrl+Entrée) et le « lot » ont
  disparu. Le chat est maintenant allumé sur les fichiers locaux et en fenêtre privée, et s'ouvre dès le lancement du
  mode en Panneau. Les lignes de l'inventaire qui ne concernaient que l'ancien système sont marquées « retiré ».

## 1. Sources et versions

| Source | Où |
|---|---|
| Revue indépendante du 21/11 (les « 35 bugs » : C1–C3, E1–E5, M1–M16, F1–F11) | `design/chat-final-review.md` |
| Retours de test R1 à R48, décisions D1 à D8 | `design/annotation-feedback/chat-comment-v2-retours.md`, `chat-comment-mode-brief.md`, `chat-v12-model-picker.md` |
| Retours annotations V2 (11 points) et chat V1.2 (7 points) | `design/annotation-feedback/annotations-v2-retours.md` |
| Plan de la version finale et invariants | `design/annotation-feedback/chat-comment-final-plan.md` |
| Rapport de QA du 22/11 (build 0.3.611, commit `805f349`) | `design/annotation-feedback/qa-final-2026-11-22-report.md`, `qa-final-2026-11-22-defauts-passe1.md` ; les journaux (`journeys.json`, `runs/`) restent dans le worktree `annotations-chat`, non commités |
| Validations | `design/chat-v1-validation.md`, `design/annotations-v2-validation.md` |
| Tickets | #125, #128, #129, #130 ; PR #99, #100, #106, #111, #113 |
| Code | `src/chat-*.h`, `src/annotation-*.h`, `assets/chat-panel/`, `tests/chat*`, `tests/annotations*`, `tests/acp` |

Ces documents n'étaient dans aucun dépôt. Ils sont commités depuis le lot 0 dans `design/annotation-feedback/` (chemins
personnels remplacés par des chemins neutres, contenu inchangé).

Versions publiques qui comptent pour le mode annotation (dépôt `browser-releases`) :

| Version | Date | Contenu |
|---|---|---|
| 0.3.294 | 15/11 | Annotations V1 à V3 : note, historique, lanceur, pont MCP, connexion Claude / Codex (PR #70, #73, #75) |
| **0.3.630** | 22/11 | Chat intégré, mode Commentaire (bulle), les correctifs de la revue et de R1–R48 (PR #99, #100) |
| 0.3.690 | 23/11 | Correctifs de l'audit sécurité / performance, dont 7 commits dans le chat (PR #106) |
| 0.3.710 | 23/11 | Bouton modèle de la bulle (PR #111) |
| 0.3.715 | 23/11 | Dossier du projet, compteur de fichiers, bandeau « Préparation » (PR #113) |
| 0.3.769 | 23/11 | Dernière version ; rien de nouveau dans le mode annotation depuis 0.3.715 |

## 2. Inventaire

### 2.1 Synthèse

| Famille | Total | Corrigés et publiés | Revenus | Ouverts |
|---|---|---|---|---|
| Revue du 21/11 | 35 | 32 | 0 | 3 avec une variante ouverte (E4, M15, F11) |
| Retours R1–R48 (+ R39b) | 49 | 44 | 3 (R2, R13, R47) | 2 (R39, R39b) ; R29 remplacé par #130 (décision du 24/11) |
| Annotations V2 (11) et chat V1.2 (7) | 18 | 17 | 0 | 1 à prouver avec un vrai agent |
| QA du 22/11 | 4 | 0 | — | 4 |
| Vus après la sortie (dossier, compteur, bandeau) | 3 | 3 | 1 (dossier) | 0 |
| Tickets | 2 | 0 | — | 2 (#129, #130, en cours) |

Niveaux de preuve utilisés dans les tableaux :

- **Parcours** : rejoué en vraie fenêtre le 22/11 sur 0.3.611 (`tests/chat/final/journeys.py`, 37 parcours verts sur 39).
  Jamais rejoué en entier depuis, alors que le code a changé 4 fois.
- **Page** : test du panneau sans fenêtre (`tests/chat-panel/run.py`), **repassé aujourd'hui sur main : 802 / 802**.
- **Unité** : `tests/chat/chat_units_test.cpp`, **repassé aujourd'hui : 486 vérifications**.
- **Contrat** : `tests/chat/host_contract_test.py`, **110 / 110 aujourd'hui**. Il relit le code source. Il prouve que le
  correctif est écrit, pas que le comportement est bon.

### 2.2 Bugs ouverts

| # | Bug | Zone | Depuis | Preuve | État |
|---|---|---|---|---|---|
| O1 | **#130** — la bulle dépasse le bas de la fenêtre ; Refuser / Autoriser inaccessibles | bulle, autorisations | 0.3.630 | La hauteur donnée à la bulle n'est jamais limitée à la place sous son bord fixe (`src/chat-comment.h:261-263`, décision R29). Les deux seuls filets : faire défiler la page du site (`:716-727`), sans effet si la page ne peut pas défiler ; un décalage unique en fin de document (`:199-212`, `endAsked`), calculé avant l'arrivée de la carte | En cours sur `VALXXII/fix-129-bubble-model-menu` |
| O2 | **#129** — le menu des modèles ne montre rien dans la bulle | menu des modèles | 0.3.630 ; visible depuis 0.3.710 | Dans la bulle, les fournisseurs sans liste de modèles sont masqués (`assets/chat-panel/panel.js:903`, règle R13). Profil neuf ou agent pas encore démarré = aucune liste = menu vide. Avant 0.3.710 le bouton disait « Claude Code », on ne cherchait pas un modèle | En cours, même branche |
| O3 | **Clic sans bulle** (« H1 » du rapport de QA) : en Commentaire, un clic sur `section.hero` ou `a.btn-primary` n'ouvre rien, ou ouvre l'ancienne note | sélection, bulle | ≤ 0.3.611 ; sorti en connaissance de cause (PR #100) | Rapport QA 22/11, défaut 1 : monkey graine 1, pas #116, #144, #146, #159. Diagnostic `c419d92` écrit mais **jamais fusionné**. Trois pistes lues dans le code : le clic est refusé parce que la sélection est en pause (`src/chat-host-ui.h:156`), d'où la note ; 400 ms sans effet après une fermeture (`src/chat-comment.h:1025`, `:1107`) ; bulle retenue en attendant une mesure de la page (`:673`) | Ouvert, cause non prouvée |
| O4 | **R39 / R39b** — la bulle suit son élément en retard au défilement, et sa coupe est visible au bord de la zone de page | bulle | régression du 20/11 (correctif de R37), jamais fermée | QA 22/11, défaut 3 : molette 10 px, molette rapide 62 px, clavier 70 px, bords 9 et 16 px, pour ± 2 px visés. La fenêtre est déplacée « tout de suite », sans attendre l'image de la page (`src/chat-comment.h:351`, `FollowFrames` = 0) | Ouvert |
| O5 | **Bulle mal placée après un redimensionnement ou un menu** : la saisie sort de la bulle après une zone réduite à 1458 × 444 ; la bulle de `h2.section-title` bouge après un menu | bulle | ≤ 0.3.611 | QA 22/11, défaut 4 : monkey #110 (variante de M15) et #82 (variante de E4) | Ouvert |
| O6 | **Ouverture de la bulle en 151–216 ms** au lieu de 150 | bulle | ≤ 0.3.611 | QA 22/11, défaut 2 ; parcours `m5_bascule_puis_clic` : 178 ms | Ouvert, gêne faible. **Objectif, pas condition de sortie** (décision 5) |
| O7 | **Le « lot » (Traiter les annotations) à moitié retiré** : la suggestion a été supprimée (R24), le reste du code et ses tests sont toujours là ; des échecs du lot vus le 23/11 n'ont jamais été confirmés | chat | 20/11 (R24) | `src/chat-host-batch.h`, 44 mentions dans `panel.js`, `tests/chat/chat_qa_run.py:509-547` ; PR #113 : « batch-panel failures that look unrelated », vérification arrêtée | **Retiré au lot R** (§10) : hôte, page, tests, textes |
| O8 | **Chemin « profil neuf » jamais testé** : pas de cache des modèles, agent pas installé, pas connecté, Node.js à télécharger | menu des modèles, connexion | 0.3.630 | C'est la cause commune du bug « Claude Code » (PR #111) et de #129 : tous les tests partent d'un faux agent qui donne ses modèles | Trou de test |
| O9 | **Vrais agents jamais prouvés** : Claude lit une annotation mais ne la « prend » ni ne la « termine » ; Codex n'a jamais eu d'essai réel dans le chat | MCP, connexion | V2 (14/11) | `design/annotations-v2-validation.md` §6 : « Que Claude appelle désormais claim / resolve n'est pas démontré » ; `design/chat-v1-validation.md` : « Codex n'a pas eu d'essai réel » | À prouver |
| O10 | **Autorisations après 0.3.690** : la carte ne prend plus le focus sur « Autoriser » et attend 600 ms avant d'accepter une touche (SEC-23) ; jamais rejoué en vraie fenêtre en entier | autorisations | 0.3.690 (commit `c9e91cf`) | `assets/chat-panel/panel.js:1149-1195`, `:1512-1516` ; PR #106 : seuls 3 parcours rejoués (r02, r38, r47) | À revalider |
| O11 | **Diagnostic resté dans la version publiée** : tant qu'une bulle est ouverte, un fil envoie un message toutes les 10 ms à la fenêtre | bulle (performance) | 0.3.630 | `src/chat-comment.h:180-190` (`UiWatchStart`), lancé à chaque clic (`:1037`), sans condition de mode test | Ouvert, gêne faible |
| O12 | **Fichiers locaux (`file://`) et fenêtre privée** : le chat y est coupé et l'ancienne note s'ouvre à la place | local / en ligne | V1 du chat | `src/chat-host-ui.h:150-156` (`AskAvailable`, `CommentFirst`) | **Changé au lot R** (décision A du 24/11, §10) : le chat est allumé sur les fichiers locaux et en fenêtre privée ; l'ancienne note n'existe plus |

Aussi ouverts, côté tests et non côté produit :

- 7 anciennes suites en vraie fenêtre sur 11 échouaient le 22/11 à 13 h 44 (`chat_qa run`, `comment`, `v12`,
  `comment-v2`, `v3`, `v4b`, `v5` ; journal `runs/run_final-B.log`). Six ont été adaptées puis **pas rejouées** (rapport
  QA : « pas rejouées sur 0.3.611 faute de temps »). `comment-v5` a été rejouée : 20 / 25, en échec sur R39.
- Le correctif du test R7 (commit `49af0f5`) n'est pas fusionné : ce parcours échoue encore sur main pour une raison de test.
- Trois points « à vérifier » de la première passe n'ont pas de conclusion : image du haut de la bulle qui change à
  l'ouverture d'un menu (R19), F5 avant le premier clic (M16, outil de test douteux), « Arrêter » après une erreur de surcharge.
- Les suites en vraie fenêtre ne tournent pas dans un Job Object (`tests/chat/chat_qa.py`) : un arrêt brutal peut laisser
  un navigateur de test ouvert.
- Le test `sandbox` (page d'erreur DNS) échoue sur main depuis avant le chat. Il n'est pas du mode annotation.

### 2.3 Corrigés, puis revenus

| Bug | Corrigé | Revenu | Cause | État aujourd'hui |
|---|---|---|---|---|
| **R13** — le bas de la bulle montre « Claude Code » au lieu du modèle | 20/11, parcours `r42_modele` et `r20_r30_r01_bulle_forme` | 0.3.630, sur profil neuf | Le cache des listes de modèles n'était écrit et relu qu'en version d'essai, pas dans le dossier du profil (PR #111) | Corrigé en 0.3.710 (`c2d507e`). Son voisin #129 reste ouvert |
| **R47** — Refuser / Autoriser coupés en bas de la bulle | 21/11, parcours `r47_autorisation_defilement`, revu le 23/11 (PR #106) | 0.3.769, ticket #130 | Le correctif fait défiler la page du site. Élément bas dans une page qui ne défile pas : plus de filet | Ouvert (O1) |
| **R2** — cadre et icône « conversation » dès le clic | 18/11 | 20/11 (R32) | Régression pendant le développement | Corrigé en 0.3.630, parcours `r02_r32_marque_apres_envoi`, revu le 23/11 |
| **Dossier du projet trouvé tout seul** | chat V1 (18/11) | 0.3.690–0.3.710 : mauvais dossier | La détection faisait confiance au dossier de lancement du serveur | Corrigé en 0.3.715 (`fb45f8a`, `7f8d612`), 486 tests unitaires aujourd'hui ; grande suite arrêtée avant la fin |

Deux enchaînements du même genre, à surveiller : le correctif de R37 (inspecteur en retard) a créé R39 (bulle en retard,
toujours ouvert) ; les correctifs de R19 / R29 ont créé E4, dont il reste la variante O5.

### 2.4 Revue du 21/11 : les 35

Les 35 ont un correctif dans le code de main et sont sortis en **0.3.630**. Ce qui change, c'est la solidité de la preuve.

| # | Sujet | Correctif (main) | Preuve | Remarque |
|---|---|---|---|---|
| C1 | À l'ouverture, la bulle n'a ni fil ni état | `chat-host-ui.h:864-869` | Parcours ×2, contrat | |
| C2 | Message envoyé dans la mauvaise conversation | `chat-comment.h:921-929`, `chat-host-ui.h:742` | Parcours, contrat | |
| C3 | Élément introuvable = bulle fermée | `chat-comment.h:758-773`, `:1199` | Parcours ×2, contrat | |
| E1 | Clic dans un iframe ou un composant web | `annotation-script.h:393`, `chat-comment.h:1061-1068` | Parcours, unité | |
| E2 | Modèle choisi perdu au 2ᵉ élément | `chat-host-turn.h:179` | Parcours, unité | |
| E3 | Choix fait dans B appliqué à A | `chat-host-ui.h:490`, `:931`, `:954` | Parcours, unité | |
| E4 | La bulle saute après défilement puis menu | `chat-bubble.h:148-175`, `chat-comment.h:276-285` | Parcours, unité | **Variante ouverte : O5** |
| E5 | Conversation lue et ouverte deux fois | `chat-comment.h:829-871` | Contrat seul | Preuve faible |
| M1 | « Arrêter » sans réponse de l'agent | `chat-host-turn.h:845`, `chat-host-ui.h:566` | Parcours | |
| M2 | Ancien fil visible à l'ouverture suivante | `chat-comment.h:626-628`, `:706` | Parcours, page | |
| M3 | Marque « en cours » qui reste | `chat-host-ui.h:49-59`, `chat-transition.h:192` | Unité (`page_v4_test`), contrat | Pas de parcours |
| M4 | Clavier perdu après une autre application | `chat-comment.h:410-431`, `:474` | Parcours ×2 | |
| M5 | Clic pendant la sortie du panneau | `chat-comment.h:590`, `chat-host-ui.h:689` | Parcours (2 / 3) | 3ᵉ essai : ouverture en 178 ms (O6) |
| M6 | Clic sans envoi qui marque l'élément | `chat-comment.h:685-696`, `:1163` | Parcours | |
| M7 | Réessayer / diff pris dans l'autre conversation | `chat-host-turn.h:895-903`, `chat-host-ui.h:833` | Contrat seul | Preuve faible |
| M8 | Bouton du mode absent au premier clic | `chat-host-ui.h:604-627` | Contrat seul | Preuve faible ; lié à O8 |
| M9 | Mode remis à « Demander » à chaque élément | `chat-host-turn.h:145` | Parcours (`e2_…`), unité | Décision : le mode est gardé |
| M10 | Infobulle qui reste dans la bulle | `chat-host-ui.h:545-546` | Vraie fenêtre (`comment-v2`), pas rejouée | |
| M11 | « Travaille… » sans fin après fermeture | `chat-host-ui.h:1044` | Parcours, page | |
| M12 | Enregistrements simultanés | `chat-store.h:204` | Unité | |
| M13 | Tour qui ne démarre jamais | `chat-host-turn.h:287-288` | Contrat seul | Preuve faible |
| M14 | Message retenu jamais envoyé | `chat-comment.h:1133-1135`, `chat-host-ui.h:565` | Contrat seul | Preuve faible |
| M15 | Saisie coupée après un redimensionnement | `chat-comment.h:234-243`, `:257-263` | Parcours, unité | **Variante ouverte : O5 ; lié à O1** |
| M16 | F5 avant le premier clic quitte le mode | `chat-host-ui.h:723` | Parcours | Outil de test à revérifier |
| F1 | Titre Markdown qui fige la page | `markdown.js:8-10` | Page | |
| F2 | Lien `file:///` mort | `markdown.js:23` | Page | |
| F3 | « Nouveau chat » d'une carte d'erreur | `chat-host-ui.h:1014` | Contrat seul | Preuve faible |
| F4 | Bulle fermée lisible par un lecteur d'écran | `panel.js:3041-3044` | Page | |
| F5 | Mémoire jamais libérée | `chat-comment.h:685-691` | Page, contrat | |
| F6 | Texte tapé perdu à la fermeture | `panel.js:2944`, `chat-comment.h:153-155` | Page | |
| F7 | Bulle « ouverte » sans WebView | `chat-host-ui.h:635` | Contrat seul | Preuve faible |
| F8 | Bulle qui s'attache sur une autre page | `chat-comment.h:79-83` | Contrat seul | Preuve faible |
| F9 | « Voir » sans défiler jusqu'à l'élément | `chat-comment.h:951` | Contrat seul | Preuve faible |
| F10 | « Refuser » qui ne fait rien | `panel.js:1188`, `:1511` | Page | |
| F11 | Position de défilement appliquée trop tôt | `chat-comment.h:323-325`, `:791` | Unité (modèle) | **Remplacé par R39 : O4** |

### 2.5 Retours R1 à R48

Tous sortis en 0.3.630 sauf mention. « Parcours » = nom dans `tests/chat/final/journeys.py`.

| # | Sujet | État | Preuve |
|---|---|---|---|
| R1 | Coins de la bulle | Corrigé | Parcours `r20_r30_r01_bulle_forme` ; `comment-v2` (pas rejouée) |
| R2 | Marque seulement après un envoi | Corrigé, revenu une fois (R32) | Parcours `r02_r32_marque_apres_envoi` |
| R3 | Menus au-dessus de la bulle, non coupés | Corrigé | `comment-v2` (pas rejouée) ; page |
| R4 | Menu des 4 modes | Corrigé | Page |
| R5 | « + » sans dossier | Corrigé | Page |
| R6 | Clic sur un élément qui a une conversation | Corrigé | Parcours `r06_…`, `abab` |
| R7 | Pas de puce sous le message | Corrigé | Page ; parcours en échec pour une raison de test (`49af0f5` non fusionné) |
| R8 | Phrase d'annonce avant le travail | Corrigé | Page ; parcours `r43_r48_…` |
| R9 | Tour très lent puis bloqué | Corrigé | Parcours `r09_…`, `r47_…` |
| R10 | Masque du bandeau | Corrigé | `tests/annotations-ui` (fenêtre, pas rejoué aujourd'hui) |
| R11 | Double-clic sur le titre = renommer | Corrigé | Page |
| R12 | Logo du fournisseur | Corrigé | Page |
| R13 | Modèle au lieu de « Claude Code » | **Revenu**, corrigé en 0.3.710 | §2.3 ; voisin #129 ouvert |
| R14, R33, R45 | Étiquettes identiques au survol et à la sélection | Corrigé | Parcours `r14_r45_etiquettes` (100 / 125 / 150 %) |
| R15 | 2 px du bord de la fenêtre | Corrigé | Parcours `r07_r15_r19_r22_details` |
| R16, R27, R37 | Inspecteur padding / gap, un seul contour, collé au défilement | Corrigé | `tests/annotations-ui/page_v4.py`, `comment-v4b` (pas rejouées) |
| R17 | Une carte par message | Corrigé | Page |
| R18 | Pas d'image intermédiaire à l'ouverture | Corrigé ; cible passée de 100 à 150 ms | Chaque parcours ; reste O6 |
| R19 | Rien ne saute au clic dans la bulle | Corrigé | Parcours `r07_…` ; reste O5 et un point « à vérifier » |
| R20, R21, R22, R30 | 320 px, icône seule, « + » direct, entrée 250 ms | Corrigé | Page ; parcours `r20_…` |
| R23, R24 | Chat vide en bas, suggestion retirée | Corrigé | Page ; parcours `r11_r23_r24_panneau` ; reste O7 |
| R25 | Bandeau qui glisse | Corrigé | `comment-v4b` (pas rejouée) |
| R26 | Survol d'une puce = la page défile | Corrigé | Parcours `r26_survol_puce` |
| R28, R46 | Bas de la saisie stable, mode jamais sur « Auto » tout seul | Corrigé | Parcours `r46_coller_mode_stable` ; reste O8 |
| R29 | Position figée une fois posée | **Remplacé le 24/11** : #130 l'emporte, la bulle reste entière dans la fenêtre | Code actuel encore selon R29 (`src/chat-comment.h:261-263`) ; nouvelles attentes au §4.4 |
| R31 | Ctrl maintenu = site normal | Corrigé | Parcours `r31_ctrl_maintenu` |
| R32 | Régression de R2 | Corrigé | Parcours `r02_…` |
| R34, R35 | Bascule Commentaire / Chat, brouillons séparés | Corrigé | Parcours `r34_r35_bascules_mode` |
| R36, R38, R40 | Fondu après modification, diff en place, poignée | Corrigé | Parcours `r38_r40_diff_poignee` ; `comment-v5` |
| **R39, R39b** | Bulle en retard au défilement, coupe visible | **Ouvert** | O4 |
| R41 | Menus qui se transforment sans éclair | Corrigé | `comment-v5` (vert le 22/11) |
| R42 | Changer de modèle sans confirmation | Corrigé | Parcours `r42_modele` |
| R43, R48 | Lignes de suivi, langue de l'utilisateur, plus de bloc bleu | Corrigé | Parcours `r43_r48_…`, suite `r43` |
| R44 | Grand élément : bulle entière à l'ouverture | Corrigé à l'ouverture | Parcours `r44_…` ; la bulle peut dépasser ensuite : O1 |
| R47 | Autorisation coupée | **Revenu** | O1 |

### 2.6 Retours plus anciens et bugs vus après la sortie

D'après `design/annotations-v2-validation.md` et `design/chat-v1-validation.md`. Non revérifiés dans le code pour ce document.

| Retour | État | Preuve |
|---|---|---|
| V2-1 « Redémarrez Claude » après la connexion | Corrigé (0.3.294) | Validation V3-A, planche 5.6 |
| V2-2, V2-3 Flashs à la capture et dans l'interface | Corrigé | Validation V3-A §4 |
| V2-4 Curseur viseur | Corrigé | Validation V3-B |
| V2-5 L'historique ne dit pas que l'agent s'en occupe | **Retiré au lot R** : l'historique des annotations n'existe plus | — |
| V2-6 Lanceur seulement en mode annotation | **Retiré au lot R** : le lanceur n'existe plus | — |
| V2-7 Connexion en un clic pour Claude Code | Remplacé par le chat intégré | PR #99 |
| V2-8, V2-9, V2-10 Espacements, entrée animée, trame vivante | Corrigé | Validation V3-B, planches 5.1 à 5.3 |
| V2-11 Aperçu « Ce que l'agent verra » coupé | **Retiré au lot R** : l'ancienne note n'existe plus | — |
| V1.2-1 à V1.2-7 (texte de la note perdu, effort, puce dossier, jauge, cadre décalé, curseur, clic = chat) | Corrigés (0.3.630) ; les points qui passaient par la note (texte perdu, « Garder en annotation ») sont **retirés au lot R** | `tests/chat/chat_qa_v12.py`, adaptée au lot R, à rejouer la nuit |
| Mauvais dossier de projet | Corrigé en 0.3.715 | §2.3 |
| Compteur et « Tout annuler » comptaient les fichiers d'autres programmes | Corrigé en 0.3.715 | `fb45f8a`, `tests/snapshots` (vert aujourd'hui) |
| Bandeau gris « Préparation » vide | Corrigé en 0.3.715 | `b6d5dd3` ; essai en vraie fenêtre d'un seul cas |

### 2.7 Ce que #125 retire

Décision du propriétaire sur #125 : « Annoter sera éteint hors projets locaux ». Aujourd'hui le mode s'active partout ; hors site
local le chat est coupé et l'ancienne note native prend le relais (`src/chat-host-ui.h:150-164`).

**Aucun effort à dépenser sur** (ces chemins disparaissent avec #125) :

- la note native sur un site en ligne : placement, coins, pastille « Capture impossible », aperçu « Ce que l'agent
  verra » (V2-11) ;
- la capture d'un élément sur un site quelconque (iframes d'un autre site, pages très lourdes, sites qui bloquent le script) ;
- le lanceur et l'historique sur un site en ligne, le regroupement par site en ligne ;
- le panneau de chat en état « indisponible : site pas local » (`src/chat-host-ui.h:684-685`) et ses tests ;
- Ctrl maintenu (R31) et le curseur viseur face aux raccourcis de sites en ligne.

**Reste nécessaire après #125** : tout le parcours sur un projet local (bulle, chat, autorisations, menus) ; le pont MCP
pour un agent extérieur (une annotation gardée par Ctrl + Entrée part toujours dans le magasin) ; la connexion des agents ;
et le nouveau bouton éteint avec son explication.

Je n'ai trouvé dans les sources **aucun bug ouvert qui n'existe que sur un site en ligne**. #125 retire donc des chemins à
tester, pas des lignes de l'inventaire. Décision 2 : Annoter reste allumé sur les fichiers locaux et en fenêtre privée.

**Mise à jour du lot R (24/11).** La note native est retirée partout. Sur un fichier local et en fenêtre privée, c'est
le chat qui prend sa place (décision A, §14). Le pont MCP et « Connecter un agent » sont gardés tels quels (option a du
§14) ; « une annotation gardée par Ctrl + Entrée » n'existe plus.

## 3. Plan

### 3.1 Ordre de gravité

1. **O1** (#130) : on ne peut plus répondre à l'agent, le tour reste bloqué.
2. **O2** (#129) : impossible de choisir un modèle sur un profil neuf.
3. **O3** : un clic sans effet ; l'utilisateur croit que le mode est cassé.
4. **O5** : la saisie sort de la bulle après un redimensionnement.
5. **O10** : autorisations à revalider après le changement de sécurité.
6. **O8** : premier lancement d'un nouvel utilisateur, jamais testé.
7. **O4** : gêne visuelle à chaque défilement.
8. **O9** : vrais agents.
9. **O7** (retrait décidé), **O12** (reste allumé : tests à écrire).
10. **O6**, **O11** : finitions.

### 3.2 Par zone

| Zone | Bug | Correctif prévu | Test qui le prouve |
|---|---|---|---|
| Bulle | O1 | Suivre la branche en cours. Règle décidée le 24/11 : la bulle reste toujours entière dans la fenêtre (#130 remplace R29). **Variante C choisie** (planche « #130 Bulle sans place dessous · C remonte le long du côté (validée) », page Paper « MCP - Design UI UX »). Ses règles 1 à 4 partent sur la branche en cours ; la règle 5 (recalcul pendant le défilement) est au lot 4. Refaire le calcul à chaque nouvelle hauteur, pas une fois par ouverture | Attentes du §4.4. Nouveau parcours `o1_bulle_bas_de_fenetre` : élément en bas d'une page qui ne défile pas, autorisation, clic réel sur Autoriser et sur Refuser, à 100 / 125 / 150 % et 3 tailles de fenêtre. Test de propriété sans fenêtre sur `ChatBubble` : pour toute position et toute hauteur, la surface est dans la zone |
| Bulle | O5 | Rejouer monkey graine 1 jusqu'à #82 et #110, lire le journal, corriger le calcul de la place offerte après redimensionnement et le cadre gardé après un menu | Parcours `o5_redimensionnement_saisie` et `o5_menu_ne_bouge_pas` ; invariant « la saisie est dans la surface » après chaque action du monkey |
| Bulle | O4 + **règle 5 de #130** | Deux choses dans le même code de suivi. (a) Suivi : mesurer d'abord, image par image, les trois réglages déjà dans le code (tout de suite, une image plus tard, prédiction) ; si aucun ne tient ± 2 px, c'est une limite de la fenêtre séparée : proposer une alternative au propriétaire, sans l'appliquer. (b) Règle 5 de la variante C : la position de la bulle est recalculée **pendant** le défilement selon les règles 1 à 4, et la bulle rejoint sa nouvelle place par un glissement animé de 120 ms au plus, sans saut (mouvement réduit : question 6 du §5). Même chose quand la fenêtre change de taille | (a) `tests/chat/chat_qa_comment_v5.py` (`follow`, `edge_frames`), seuil inchangé tant que la bulle est à sa place normale. (b) Nouveau parcours `o1_regle5_defilement` : faire défiler jusqu'à ce que la place manque sous l'élément, puis revenir ; image par image : bulle entière à la fin de chaque glissement, glissement ≤ 120 ms, aucun saut, jamais sur l'élément ni à moins de 8 px du bandeau ; molette, barre et clavier |
| Bulle | O6 | Lire les temps par phase déjà écrits dans le journal (`src/chat-comment.h:681-683`), traiter la phase la plus lente | Mesure « ouverture < 150 ms » sur chaque parcours, **rapportée comme objectif** : elle ne fait pas échouer le test général (décision 5) |
| Bulle | O11 | Ne lancer le fil de surveillance qu'en mode test | Contrat + mesure du processeur au repos, bulle ouverte |
| Sélection | O3 | Fusionner le diagnostic `c419d92`, rejouer `monkey.py --seed 1 --until 116` (puis 144, 146, 159), lire la raison du refus, corriger. Règle visée : en Commentaire sur un projet local, un clic ouvre toujours une bulle, jamais l'ancienne note | 4 parcours `o3_…`, un par enchaînement ; invariant monkey « clic = bulle visible en 3 s » sur 3 graines |
| Menu des modèles | O2 | Suivre la branche en cours | Scénario de page « aucun modèle connu » ; parcours « profil neuf, clic sur le bouton modèle » |
| Menu des modèles, connexion | O8 | Pas de correctif connu : écrire les scénarios, corriger ce qu'ils trouvent | 4 parcours sur profil neuf : agent absent, agent pas connecté, Node.js à télécharger, cache vide puis liste reçue |
| Autorisations | O10 | Rien à corriger a priori | Parcours clavier : Tab, Entrée, Échap sur la carte, délai de 600 ms, touche maintenue, deux cartes de suite ; bulle et panneau |
| Chat | O7 | **Fait au lot R** : « Traiter les annotations ensemble » retiré en entier — hôte (`src/chat-host-batch.h`, `src/chat-batch.h`, appels), page (`panel.js`, `panel.css`, `dev-host.js`), tests (`chat_qa_run.py` étapes 6.15 à 6.18, unités, scénarios de page), textes | Contrat « lot R (O7 and the removal) » : plus aucune mention du lot dans l'hôte ni dans la page ; test de page « no batch in the input, no batch card » |
| Local / en ligne | #125, O12 | L'extinction d'Annoter hors projet local est codée par **Builder** sur `VALXXII/125-annotation-onboarding` (commit `a65f50b`, pas encore fusionné), dans `src/annotation-sites.h`, avec la même règle que le chat (`ChatLocal::Classify`). **Allumé** : `localhost`, `*.localhost`, `127.x`, `[::1]`, fichier local `file://`. **Éteint** : tout le reste, y compris une adresse du réseau local (192.168.x, nom de machine) et un partage réseau `file://serveur/…`. Une fenêtre privée suit la même règle (décision 2). Sur un site éteint : bouton Annoter en état indisponible, la note native ne s'ouvre plus. De notre côté : les tests, et O12. **Lot R** : le chat est allumé sur `file://` (son site est le dossier du fichier) et en fenêtre privée (ce qu'il garde est effacé avec la fenêtre) ; plus aucune note native | **Écrit au lot R** (`tests/chat/chat_qa_lot_r.py`, suite `lot-r`, à prouver la nuit) : parcours `local_en_ligne` : `localhost`, `127.0.0.1`, `*.localhost`, `[::1]` = allumé avec chat ; `file://` local = allumé **avec le chat** ; fenêtre privée = allumé avec le chat, tout effacé à la fermeture ; site en ligne, **adresse du réseau local**, faux localhost (`localhost.example.com`), partage réseau = éteint, aucune note. Deux tests en vraie fenêtre vont sur un site non local et attendent l'ancien état « site pas local » du chat : `tests/chat/chat_qa_run.py:600` et `tests/chat/chat_qa_v12.py:220` — à réécrire (le mode s'arrête). Unités de Builder : `tests/annotations/annotation_sites_test.cpp` |
| MCP, agents | O9 | Rien à corriger avant d'avoir vu | Sans fenêtre : annotation gardée, lue, prise, terminée par le client de test du pont (`tests/annotations`). En vrai (décision 4, accordée) : **un** essai avec Claude Code et **un** avec Codex, une petite demande chacun, sur une copie de test seulement, avec les comptes du propriétaire ; rien d'autre que cette copie n'est touché, empreintes des configurations vérifiées avant et après |

### 3.3 Lots

Les durées sont des **estimations**. Elles comptent le travail et une nuit de test par lot.

| Lot | Contenu | Estimation | Dépend de |
|---|---|---|---|
| **0 — Filet de sécurité** | **Fait le 24/11** (§7). Aucun changement de comportement du produit. Documents de retours commités, 2 commits de diagnostic fusionnés, test général écrit, option « sans console » du test ACP, tests de R29 mis à jour. Reste : la première nuit complète, qui donnera la vraie liste des échecs | 1 jour + 1 nuit | Fusion de `fix-129-bubble-model-menu` pour la nuit |
| **1 — Bulle et clic** | O1 (règles 1 à 4 de la variante C) et O2 revérifiés par le test général, O3, O5 | 1 à 1,5 jour + 1 nuit | Lot 0 ; règles 1 à 4 fusionnées depuis `fix-129-bubble-model-menu` |
| **2 — Premier lancement et autorisations** | O8, O10 | 1 jour + 1 nuit | Lot 0 |
| **3 — Projets locaux seulement** | **Rattaché au lot R le 24/11** (décision du propriétaire) : le parcours `local_en_ligne` et O12 sont dans le lot R | — | — |
| **4 — Défilement et vitesse** | O4, **règle 5 de #130** (recalcul pendant le défilement, glissement de 120 ms), O6 | 1,5 à 2,5 jours + 1 nuit. Incertain : O4 peut finir en décision de design | Lot 1 |
| **5 — Agents réels, nettoyage** | O9 : un essai réel Claude Code et un essai réel Codex sur une copie de test. O11 ; passage avec le Narrateur. (O7 est fait au lot R.) | 1,5 jour + 1 nuit | — |
| **R — Retrait de l'ancien système** | §14 : lanceur, historique, cartes, ancienne note, « Garder en annotation », lot (O7) retirés ; Réglages › Annotations allégés ; chat sur fichier local et en fenêtre privée (O12, décision A) ; chat ouvert au lancement en Panneau ; message « 10 éléments » ; parcours `local_en_ligne` (ancien lot 3) | 1 jour + la nuit commune | Lot 1 (fusionne après lui et après le Mode Focus) |

Total estimé : 6,5 à 8 jours de travail et 6 nuits. Règle de sortie : un lot ne part que si le test général est vert **en
entier** sur le commit exact qui sort.

## 4. Test général

Tout existe déjà par morceaux (`tests/chat/final/run_final.py`, `tests/chat/run_suites.py`). Ce qui manque : une seule
entrée, la liste complète, et l'interdiction des raccourcis. À écrire au lot 0, dans `tests/annotation-general/`.

### 4.1 Règles « pas de raccourci »

1. **Une seule liste** (`manifest.json`) de toutes les suites, avec leur commande. Le lanceur exécute tout, dans l'ordre.
2. **Vert = tout a tourné et tout a réussi.** Une suite absente, sautée, en dépassement de temps ou filtrée = rouge.
   `--only` existe pour chercher un bug, mais écrit « partiel, non valable » dans le rapport.
3. **Rien n'est relancé.** Un échec « qui passe la deuxième fois » reste un échec.
4. **Le rapport porte le commit, la version et l'état de l'arbre.** La sortie n'est permise que si ce commit est celui
   qui part.
5. **Table de couverture** (`coverage.json`) : chaque ligne de l'inventaire (C1 … F11, R1 … R48, O1 … O12, #129, #130)
   pointe vers au moins un test. Une ligne sans test, ou dont le test n'a pas tourné, = rouge.
6. **Les seuils sont dans la liste**, chacun avec la décision qui le fixe. Deux sortes. **Bloquant** : clic = bulle en
   3 s, bulle entière, boutons atteignables. **Objectif** (décision 5) : ouverture < 150 ms, suivi ± 2 px ; mesurés et
   écrits dans le rapport à chaque passage, ils ne font pas échouer le test. Changer un seuil ou sa sorte est une
   décision du propriétaire.
7. **Les attentes modifiées sont affichées** : le rapport liste les fichiers de test changés depuis le dernier vert.
8. **Sécurité** : copie du build et profil temporaire sous `build/`, jamais `%LOCALAPPDATA%\browser` ; pages locales
   sur 127.0.0.1 ; faux agent ; `BROWSER_ANNOTATIONS_TEST=1` ; configurations Claude / Codex redirigées et empreintes
   vérifiées avant / après ; tout l'arbre de processus dans un Job Object `KILL_ON_JOB_CLOSE` ; une seule suite en vraie
   fenêtre à la fois ; coffre de mots de passe, SmartScreen et bac à sable laissés tels quels.

### 4.2 Partie sans fenêtre (journée)

```
python tests/annotation-general/run.py --day
```

Durée mesurée le 24/11 : **13 min 10 s** (11 suites). Aucune fenêtre à l'écran. Lot R : mêmes 11 suites, mesure au §14.

| Suite (id du manifeste) | Commande | Couvre |
|---|---|---|
| `i18n` | `python tools/i18n/check_strings.py` | Textes |
| `chat-units` | `python -I tests/chat/run_tests.py` | Placement de la bulle (#130 C), sites locaux, dossier, consigne, magasin ; contrats de l'hôte |
| `model-switch-128` | `python -I tests/chat/model_switch_128_test.py` | Changement de modèle et de fournisseur (#128) |
| `annotation-units` | `python -I tests/annotation-general/units.py` | Où Annoter est allumé (#125), notes d'une fenêtre privée, tutoriel dessiné hors écran. Avant le lot 0, seul le lanceur de l'installateur les compilait |
| `chat-panel` | `python -I tests/chat-panel/run.py` | Page du chat : états Paper, clavier, accessibilité, menus, autorisations, brouillons |
| `page-v4` | `python tests/annotations-ui/page_v4.py` | Script de la page : cadres, étiquettes, inspecteur, Ctrl maintenu. N'était dans aucun ancien lanceur |
| `fake-agent` | `python -I tests/chat/final/fake_agent_scenarios.py` | Le faux agent se comporte comme un vrai (annonces, autorisation, erreurs) |
| `replay-opening` | `python -I tests/chat/final/replay_opening.py` | Ouverture d'une bulle rejouée sans fenêtre : la page n'annonce qu'une hauteur, la sienne ; saisie et boutons dans la surface (lot 1b) |
| `snapshots` | `python -I tests/snapshots/run_tests.py` | « Tout annuler », compteur de fichiers |
| `annotations` | `python -I tests/annotations/run_tests.py` | Magasin et pont MCP (gardés au lot R, option a) : annotation écrite, lue, prise, terminée ; connexion Claude / Codex sur dossiers redirigés |
| `annotations-ui` | `python tests/annotations-ui/run.py --no-window` | Bandeau, « Connecter un agent », cadre natif, voile d'entrée (lot R : plus de lanceur, d'historique ni de note). La nuit : avec ses fenêtres |
| `acp` | `python -I tests/acp/run_tests.py --quick --no-console` | Client ACP, runtime des agents. La nuit : avec la connexion en console et les vrais téléchargements |

### 4.3 Partie en vraie fenêtre (nuit)

```
python tests/annotation-general/run.py --night --build
```

À lancer depuis un dossier de travail préparé (`setup.ps1`), sur le commit exact à valider, arbre propre. Session Windows
ouverte, écran non verrouillé (le lanceur refuse de démarrer sinon), personne au clavier, aucune autre suite en vraie
fenêtre en même temps.

Durée estimée : **1 h 45, à prévoir 2 h 15**. Base : build neuf ≈ 15 min ; la partie sans fenêtre rejouée en entier
≈ 17 min (13 min mesurées, plus les téléchargements et la console du test ACP) ; suites du dépôt ≈ 13 min ; 12 suites du
chat en vraie fenêtre ≈ 14 min ; parcours ≈ 21 min ; monkey 3 graines ≈ 25 min (durées du 22/11).

Ordre (celui de `manifest.json`, 33 suites depuis le lot R) :

1. Build neuf du commit exact dans `build/annotation-general-app` (`tools/release/build.py … --channel dev --preview`).
   Si le build n'est pas celui du commit testé, les suites en vraie fenêtre ne sont pas lancées et le passage est rouge.
2. Les 11 suites de la partie sans fenêtre, dans leur version complète.
3. `smoke` (`test.ps1`), `shortcuts`, `annotation-settings`, `accessibility`, `uia-offscreen`.
4. Chat en vraie fenêtre : `chat-v1`, `v12`, `comment`, `comment-switch`, `comment-v2`, `v3`, `v4`, `v4b`, `v5`, `v5b`,
   `r43`, `comment-129-130`, `lot-r` (lot R : chat au lancement, 10 éléments, `local_en_ligne`, fichier local, fenêtre
   privée).
5. `journeys` : les 38 parcours (R1 à R48 et la revue ; `c3_historique_du_lanceur` est retiré avec le lanceur).
6. `monkey-1`, `monkey-2`, `monkey-3` : 320 actions chacun, invariants après chaque action.
7. Rapport : `build/annotation-general/night/report.md` ; pour chaque échec, la suite, son journal, ses lignes en échec.

Les nouveaux parcours des lots 1 à 5 (O3, O5, O8, O10, `local_en_ligne`, règle 5) s'ajoutent à ces suites ; tant qu'ils
ne sont pas écrits, `coverage.json` garde un trou pour chacun, avec son lot.

Ne sont **pas** dans ce test : `tests/update-integration/run_all.py` (installateur, fenêtres réelles, tournée de nuit à
part), `test-password-vault.ps1`, `tests/landing/`.

### 4.4 Comportement attendu de la bulle (décision 1 du 24/11)

**#130 l'emporte sur R29.** La règle du 20/11 (« position figée, jamais replacée pour tenir dans la fenêtre,
l'utilisateur défile ») n'est plus vérifiée. Le test général vérifie à la place :

1. **Bulle entière.** Tant qu'une bulle est affichée, toute sa surface est dans la zone de page de la fenêtre : jamais
   coupée par un bord, jamais sur les barres du navigateur. Vérifié à l'ouverture, après chaque changement de hauteur
   (nouvelle carte, autorisation, erreur, diff ouvert ou fermé, poignée), après un redimensionnement de la fenêtre et
   après un changement de zoom.
2. **Actions toujours atteignables.** Quand une carte attend une réponse, Refuser et Autoriser sont visibles en entier
   et répondent à un vrai clic. La saisie et son bouton d'envoi aussi. Y compris quand la page du site ne peut pas défiler.
3. **Rien de perdu.** Si le contenu est plus haut que la place, il défile à l'intérieur de la bulle ; aucun message
   n'est rogné sans moyen de le lire.
4. **Pas de saut.** Ce qui était déjà vrai reste vérifié : pas d'image intermédiaire, les cartes déjà affichées ne
   bougent pas quand une nouvelle arrive, un menu ne déplace pas la surface.

**Variante C, choisie le 24/11** (ticket #130 ; planche « #130 Bulle sans place dessous · C remonte le long du côté
(validée) », page Paper « MCP - Design UI UX », lue le 24/11). Ses cinq règles, telles qu'écrites sur la planche,
deviennent des vérifications :

| Règle | Vérification | Sort |
|---|---|---|
| 1. Côté : 12 px entre l'élément (cadre de sélection) et la bulle, « comme dans l'app aujourd'hui » (planche corrigée par Designer le 24/11 ; elle disait 8 px) | Rien ne change : la bulle est à 12 px de l'élément (`BubbleGapCss`, `src/chat-comment.h:25`). Les contrôles de distance actuels restent. Les 8 px ne valent que pour les marges aux bords de la page affichée (règles 2, 3, 9) | Déjà en place |
| 2. Plus de place dessous : la bulle remonte jusqu'à ce que son bas soit à 8 px du bas de la page affichée ; elle reste à côté de l'élément, sans le couvrir | Bas de la bulle ≤ bas de la zone − 8 px ; aucun pixel commun avec l'élément | Branche en cours |
| 3. Jamais plus haut que 8 px sous le bandeau du mode Annotation | Haut de la bulle ≥ bas du bandeau + 8 px | Branche en cours |
| 4. Même en remontant elle ne tient pas : hauteur = page affichée − 16 px, le début du fil défile dans la bulle avec le fondu du haut, le champ de saisie et le pied restent toujours visibles | Hauteur mesurée ; la saisie et le pied sont dans la zone et répondent au clic. Pour Refuser / Autoriser : question 3 du §5 | Branche en cours |
| 5. Si la page défile ou si la fenêtre change de taille, la position est recalculée, sans saut (glissement de 120 ms au plus) | Parcours `o1_regle5_defilement` (§3.2), plus le même contrôle pendant un redimensionnement | **Lot 4** |

Conséquences pour la lecture des règles du test :

- **Avant le lot 4**, « bulle entière » est vérifié à l'ouverture, à chaque changement de hauteur et après un
  redimensionnement, pas pendant un défilement. **À partir du lot 4**, aussi pendant et après un défilement, une fois le
  glissement fini.
- Le seuil de suivi ± 2 px (O4) ne vaut que lorsque la bulle est à sa place normale à côté de l'élément. Quand elle est
  retenue par un bord, elle ne suit plus l'élément au pixel : on mesure alors la durée du glissement et l'absence de saut.

- La bonne place après un redimensionnement (sans animation) est déjà dans le lot 1 (O5). Le lot 4 y ajoute le
  glissement de la règle 5.

Les six cas que la première planche ne montrait pas sont **validés par le propriétaire le 24/11** (planche « #130 Bulle
sans place dessous · C règles (validées) », à droite de la planche C, règles 6 à 11) :

| Règle | Vérification | Sort |
|---|---|---|
| 6. L'élément sort de l'écran au défilement : la bulle le suit et sort avec lui, elle revient avec lui | « Bulle entière » ne vaut que tant que l'élément est à l'écran. Élément sorti : aucune bulle retenue au bord, aucune bulle fermée ; au retour, même conversation, même brouillon | Lot 4 (avec la règle 5) |
| 7. Le navigateur ne fait jamais défiler la page pour montrer une carte (ancien R47 retiré) | Pendant un tour avec autorisation, la position de défilement de la page du site ne change pas sans action de l'utilisateur | Lot 1 |
| 8. Carte d'autorisation : Refuser / Autoriser restent dans le pied toujours visible | Les deux boutons sont dans la zone de page et répondent à un vrai clic, quelle que soit la longueur du fil | Lot 1 |
| 9. Élément sans côté libre : dessous, sinon dessus, à 12 px ; sinon dans l'élément, coin bas-droit, à 8 px du bord | `section.hero` et `div.plans` : position mesurée pour chacun des trois cas (12 px dessous ou dessus, 8 px dans l'élément). Remplace R44 (coin le plus proche du clic, 12 px) | Lot 1 |
| 10. Jamais par-dessus l'élément : la bulle bascule de l'autre côté (dessus ↔ dessous), sinon hauteur limitée + défilement (règle 4) | Aucun pixel commun avec l'élément tant qu'un côté a la place ; sinon règle 4 | Lot 1 |
| 11. « Réduire les animations » : placement direct. Défilement continu : la bulle colle à l'élément, elle ne glisse qu'au changement de côté | Mouvement réduit : aucune image intermédiaire. Défilement continu : le glissement de 120 ms n'apparaît qu'au changement de côté | Lot 4 |

« Lot 1 » veut dire : vérifié par le test général dès que la branche `VALXXII/fix-129-bubble-model-menu` est fusionnée ;
si un de ces points n'y est pas encore codé, il est corrigé au lot 1.

Tests écrits pour R29 dont l'attente change. Chaque changement sera listé dans le rapport (règle 7 du §4.1) avec la
référence « décision 1 du 24/11 » :

| Test | Attente actuelle (R29) | Devient |
|---|---|---|
| `tests/chat/chat_units_test.cpp:579` | « never moved to fit the window (the user scrolls) » : le bas peut dépasser la zone | **Fait** (branche du correctif) : « #130 wins over R29 », la bulle glisse vers le haut |
| `tests/chat/chat_units_test.cpp:587` | Une seule exception, en fin de document, un seul décalage | **Gardé** : la fonction de fin de document existe encore dans le produit ; son test reste vrai |
| `tests/chat/host_contract_test.py:286` | La hauteur n'est jamais limitée par la place sous le bord fixe | **Fait** : hauteur limitée à la page affichée − 16 px (règle 4) |
| `tests/chat/final/journeys.py:128` (`r44_…`) | Hauteur naturelle, jamais réduite pour tenir ; dans l'élément, au coin le plus proche du clic | **Fait** pour la hauteur (naturelle, ou page − 16 px) et « bulle entière ». La règle 9 (dessous, dessus, coin bas-droit à 8 px) attend son code : lot 1 |
| `tests/chat/final/journeys.py:150` (`r47_…`) | La page du site défile pour montrer la carte | **Écrit, éteint** (`C130_LOT1_RULES`) : la page ne défile jamais toute seule (règle 7). Le défilement automatique est encore dans le produit : lot 1 |
| `tests/chat/final/journeys.py:383` | Pendant le tour, la bulle ne bouge jamais | **Fait** : même côté (bord gauche fixe) et entière dans la zone |
| `tests/chat/chat_qa_comment_v4.py:173` | La surface garde son coin au pixel pendant le tour et le diff | **Fait** : coin gardé, sauf glissement vers le haut annoncé par le journal |
| `tests/chat/chat_qa_comment_v4b.py:280` (T4) | Fin de document : un décalage au plus | **Fait** : entière, et ne fait que monter |

Restent tels quels : « jamais sur les barres du navigateur » (`chat_units_test.cpp:589`), l'arrivée douce d'une nouvelle
carte (`tests/chat-panel/run.py:875-879`), la poignée et ses bornes (R40).

La branche `VALXXII/fix-129-bubble-model-menu` modifie déjà une partie de ces fichiers : les numéros de ligne sont ceux de
main `86697e0` et seront à relire après sa fusion.

## 5. Décisions et maquettes

| # | Décision | Pourquoi |
|---|---|---|
| 1 | ~~#130 remplace-t-il R29 ?~~ **Tranchée le 24/11 : oui.** La bulle reste toujours entièrement dans la fenêtre. **Variante C choisie** : elle remonte le long du côté de l'élément | Attentes du test au §4.4 ; règles 1 à 4 et 7 à 10 sur la branche en cours puis au lot 1, règles 5, 6 et 11 (défilement) au lot 4 |
| 2 | ~~Fichiers locaux (`file://`) et fenêtre privée après #125 ?~~ **Tranchée le 24/11 : Annoter reste allumé** sur les deux | Comportement d'aujourd'hui gardé (note native, pas de chat) ; à tester au lot 3 |
| 3 | ~~Le « lot » (Traiter les annotations ensemble) ?~~ **Tranchée le 24/11 : retiré en entier**, hôte, page et tests | Lot 5 |
| 4 | ~~Un essai réel avec Claude Code et un avec Codex ?~~ **Tranchée le 24/11 : oui**, une petite demande chacun, sur une copie de test seulement | Lot 5 ; comptes du propriétaire, rien d'autre que la copie |
| 5 | ~~150 ms et ± 2 px : obligatoires ou objectifs ?~~ **Tranchée le 24/11 : objectifs.** Rapportés, jamais bloquants | Marqués « objectif » dans `tests/annotation-general/manifest.json` |
| 6 | ~~Qui code l'extinction hors projet local ?~~ **Tranchée le 24/11 : Builder**, avec l'onboarding #125 | Même fichier (`src/annotation-mode.h`). Notre lot 3 ne garde que les tests et le reste de O12 |
| 7 | **Lot R, tranchées le 24/11** : l'ancien système est retiré ; chat allumé sur `file://` et en fenêtre privée (A) ; conversation orpheline retrouvée dans l'historique du chat en Panneau, sans nouvelle entrée (B) ; « Garder en annotation » retiré, pont MCP et « Connecter un agent » gardés tels quels (C / F, option a) ; Réglages › Annotations : lignes d'historique retirées, « Effacer toutes les annotations… » gardé (D) ; code du magasin sans appelant seulement listé (E) ; chat ouvert au lancement en Panneau ; message « 10 éléments au maximum… » | §10 |

Maquettes : je n'ai **pas ouvert Paper** pour ce document. Points à confirmer avec Designer avant de coder :

- O1 : planches validées « #130 Bulle sans place dessous · C remonte le long du côté (validée) » et « … · C règles
  (validées) », lues le 24/11 : 11 règles, plus aucune question ouverte.
- #125 : bouton Annoter éteint et son info-bulle (planche A2 de la v1 ; la v2 attend le choix du propriétaire).
- O4 : si le suivi parfait est impossible, une alternative est à dessiner (R39b le prévoit : « proposer sans appliquer »).
- C3 : bulle gardée à sa dernière place quand son élément a disparu pendant le travail : aucun état visuel connu.

### Questions pour Designer — #130, variante C : toutes réglées

Les 6 questions posées le 24/11 ont leur réponse sur la planche « C règles (validées) », règles 6 à 11 (§4.4) :

| Question | Réponse validée |
|---|---|
| 1. Élément sorti de l'écran | La bulle le suit et sort avec lui, elle revient avec lui (règle 6) |
| 2. Défilement automatique de la page du site | Retiré : le navigateur ne déplace jamais la page de l'utilisateur (règle 7) |
| 3. Carte d'autorisation | Refuser / Autoriser sont dans le pied toujours visible (règle 8) |
| 4. Élément sans côté libre | Dessous, sinon dessus, à 12 px ; sinon dans l'élément, coin bas-droit, à 8 px du bord (règle 9) |
| 5. Bulle sous ou sur l'élément | Jamais par-dessus : elle bascule de l'autre côté, sinon hauteur limitée et défilement intérieur (règle 10) |
| 6. Mouvement | Placement direct avec « Réduire les animations » ; en défilement continu elle colle à l'élément et ne glisse qu'au changement de côté (règle 11) |

## 6. Suites passées le 24/11 à 2 h, avant le lot 0 (sans fenêtre, main `86697e0`)

| Suite | Résultat |
|---|---|
| Barrière de traduction | 0 constat |
| Unités du chat | 486 vérifications, 0 échec ; contrats 110 / 110 |
| Page du chat (sans tête) | 802 / 802 |
| Instantanés (`--quick`) | Tout passe |
| Magasin et pont MCP (`--quick`) | Tout passe (199 s) ; configurations réelles de Claude / Codex inchangées |
| Client ACP | **Arrêté avant de tourner** : il ouvre une console visible, interdit hors tournée de nuit |
| Tout ce qui ouvre une fenêtre | Non lancé |

Ces résultats disent que le code de main est cohérent avec ses tests sans fenêtre. Ils ne disent rien des 12 sujets
ouverts : aucun n'est visible sans vraie fenêtre.

## 7. Lot 0 — ce qui est fait (24/11)

Aucun comportement du produit n'a changé. Une seule ligne du produit est touchée : un message de journal
(`src/chat-host-ui.h`, diagnostic `c419d92`).

| Élément | Où |
|---|---|
| Documents de retours commités (R1–R48, V2, plan final, QA du 22/11, deux briefs) | `design/annotation-feedback/` |
| Deux commits de diagnostic de `VALXXII/annotations-chat` fusionnés | `c419d92` (raison d'un clic refusé), `49af0f5` (test R7) |
| Test général | `tests/annotation-general/` : `run.py` (`--day`, `--night --build`, `--list`, `--check`, `--only`), `manifest.json` (32 suites), `coverage.json` (101 lignes), `units.py`, `README.md` |
| Job Object | Chaque suite dans le sien (`KILL_ON_JOB_CLOSE`), créée suspendue ; un processus resté ouvert = échec |
| Test ACP sans console | `tests/acp/run_tests.py --no-console` saute la seule connexion en console visible ; la nuit la rejoue |
| 150 ms et ± 2 px en objectifs | `chat_qa.objective()` dans `qa_final.py`, `monkey.py`, `chat_qa_comment_v3.py`, `v4b.py`, `v5.py` |
| Tests de R29 alignés sur #130 C | Tableau du §4.4 ; règles pas encore codées : assertions écrites, éteintes par `C130_LOT1_RULES` et `C130_SCROLL_RULES` (`tests/chat/final/qa_final.py`) |
| main fusionné | jusqu'à `b3480ba` (PR #133 et #134) |

### Premier passage de la partie sans fenêtre (24/11, 7 h 40, commit `3d95bb8`, arbre propre)

**Verdict : ROUGE.** 10 suites sur 11 réussies, 13 min 10 s. Aucune relance, comme le veut la règle 3.

| Suite | Résultat | Durée |
|---|---|---|
| `i18n` | réussi | 3 s |
| `chat-units` | réussi | 22 s |
| `model-switch-128` | réussi | < 1 s |
| `annotation-units` | réussi | 37 s |
| `chat-panel` | **échec : 1 vérification sur 873** | 215 s |
| `page-v4` | réussi | 45 s |
| `fake-agent` | réussi | 31 s |
| `snapshots` | réussi | 56 s |
| `annotations` | réussi | 270 s |
| `annotations-ui` (hors écran) | réussi | 35 s |
| `acp` (sans console, sans téléchargement) | réussi | 76 s |

La vérification en échec : « keyboard: Entrée = Autoriser (toujours, case cochée) » (`tests/chat-panel/run.py:1212`).
Les fichiers de `assets/chat-panel/` et de `tests/chat-panel/` sont identiques à main : l'échec n'est pas dû à cette branche.

Cause très probable, lue dans le code et pas encore prouvée par un essai : **le test dépend de la vitesse de la machine.**
Depuis le correctif de sécurité du 23/11 (`c9e91cf`), la carte d'autorisation n'accepte Entrée que 600 ms après son
apparition. Le test met l'heure d'apparition à 0, ce qui ne suffit que si la page est chargée depuis plus de 600 ms. Sur
une machine occupée c'est le cas (802 / 802 à 2 h du matin) ; sur une machine libre le test arrive avant et rien n'est
envoyé. Ce n'est donc pas un défaut du produit, mais c'est un test qui passe ou échoue selon la charge : exactement le
genre de preuve fragile que ce plan veut retirer. Correctif proposé, une ligne du test (`__shownAt = -1e6` au lieu de `0`),
**non appliqué** : `tests/chat-panel/` est réservé pendant le travail de Builder sur #128. Lié à O10.

Conséquence : 16 lignes de l'inventaire n'ont pas de preuve dans ce passage (celles que seule cette suite couvre : M2, F1,
F2, F10, R3, R4, R5, R7, R8, R11, R12, R13, R17, R21, R23, R30). 48 lignes sont prouvées, 27 ne se vérifient que la nuit.

Sécurité du passage : configurations réelles de Claude et de Codex inchangées, aucun processus resté ouvert, aucune fenêtre.

### Ce que le lot 0 n'a pas pu vérifier

- Les scripts en vraie fenêtre modifiés (`qa_final.py`, `journeys.py`, `monkey.py`, `chat_qa_comment_v3.py`, `v4.py`,
  `v4b.py`, `v5.py`) n'ont été que relus et analysés pour leur syntaxe. Leur premier vrai passage est la prochaine nuit.
- Le lanceur n'a jamais tourné en mode `--night`.
- Le garde-fou « processus resté ouvert = échec » peut se montrer trop strict avec les vraies fenêtres ; s'il l'est, la
  nuit le dira avec le nom du processus.

## 8. Lot 1 — bulle et clic (24/11, branche `VALXXII/annotation-lot1`)

État : **codé, vérifié sans fenêtre, pas prouvé vert en vraie fenêtre.** Deux défauts restent ouverts (plus bas). Le lot
ne passe plus seul : une passe complète commune sur le commit groupé décidera (§10).

### Ce qui est fait

| Sujet | Changement | Preuve |
|---|---|---|
| #130 C règle 9 — élément sans côté libre | Dessous, sinon dessus, à 12 px ; dans l'élément (coin bas-droit, 8 px) seulement quand l'élément remplit la page affichée. `src/chat-bubble.h`, `Place()` | Unités « #130 C rule 9 ». En vraie fenêtre : le journal montre ces placements sur les titres et sur `div.feature-grid` |
| #130 C règle 10 — jamais par-dessus l'élément | Hauteur limitée à la place du côté (le fil défile) ; bascule dessus / dessous quand l'autre côté a plus de place. `Place()`, `FlipSide()`, `PlaceBubble()` | Unités « #130 C rule 10 » ; contrats. Vu en vraie fenêtre (« its height limited to the room there ») |
| #130 C règle 7 — plus de défilement automatique | L'ancien correctif de R47 (`RevealCard`) est retiré de l'hôte | Contrat « #130 C rule 7 » |
| #130 C règle 8 — boutons dans le pied | Rien à coder : la carte d'autorisation est déjà dans le pied de la bulle | Page : « the request is in the bubble, in place of the input » |
| **Ancienne note ouverte sous la bulle** (trouvé en vraie fenêtre) | La note « Que faut-il changer ? », ouverte en « Chat à droite » au-delà de 10 puces, restait ouverte en passant en Commentaire. Elle gardait le clavier : ce qu'on tapait pour la bulle partait dans la note, rien n'était envoyé. Elle est maintenant fermée quand une bulle s'ouvre et quand la disposition change (`CloseStaleNote`, `src/chat-comment.h`) | Rejeu en vraie fenêtre : note fermée 8 fois, les échecs « message pas affiché » et « clavier après une autre application » ont disparu |
| **Bulle qui saute après la bascule** (trouvé en vraie fenêtre) | Un clic pendant que le panneau glisse encore : la bulle s'affichait à droite d'un élément mesuré trop étroit, puis sautait dessous. Elle attend maintenant la mesure de la page (`OpenEarly`, `areaMoving`) | Contrat « M5 ». **Pas encore revu en vraie fenêtre** |
| O3, un chemin fermé | En Commentaire, plus rien ne renvoie un clic vers l'ancienne note (le refus « 10 puces » du panneau ne s'applique plus à la bulle) ; les sorties silencieuses sont journalisées | Contrats « O3 » |
| Harnais : tutoriel #125 | Chaque profil de test démarre avec `annotation-onboarded=1` sous l'en-tête `browser-settings 1` ; le tutoriel qui s'ouvre quand même arrête la suite et la marque en échec | Le garde-fou a attrapé mon premier correctif (en-tête manquant) dès le premier passage |
| Harnais : test sensible à la vitesse | `tests/chat-panel/run.py` : la carte est armée à coup sûr avant « Entrée = Autoriser » | 10 passages sur 10 (873 / 873) ; c'était 2 échecs sur 12 sur main |
| Harnais : lecture d'accessibilité instable | `uia-offscreen` relit 0,5 s plus tard quand le chat n'est pas dans un parcours, comme il le fait déjà pour un parcours court | 3 passages propres, 141 / 141 ; 3 lectures manquées, toutes retrouvées 0,5 s plus tard |
| Harnais : pause | `build/annotation-general/PAUSE` met le lanceur en pause entre deux suites ; la suite en cours à ce moment-là est rejouée après | Pas encore exercé en vraie passe |
| Journal à ~68 h | Une page créée à l'avance n'a pas d'ouverture à chronométrer : la ligne comptait depuis le démarrage | Contrats |

Partie sans fenêtre sur le commit final du code : **VERT, 11 suites sur 11, 17 min 41 s, commit `34d8736`, arbre propre**. Produit entier compilé sans avertissement.

### Ce que le monkey en vraie fenêtre a montré (graine 1, 320 actions, deux passages)

Mesures (objectifs, non bloquants) : ouverture en moins de 150 ms 51 fois sur 61 ; suivi au défilement dans la tolérance
4 fois sur 10.

Défauts du produit **encore ouverts** :

1. **La saisie sort de la bulle (O5, #110) — cause trouvée.** Les messages en attente s'empilent dans le pied de la bulle
   sans limite de hauteur : 4 blocs faisaient 532 px pour 428 px offerts, la saisie était poussée 176 px sous la surface.
   Ce n'est pas le redimensionnement, il ne fait que réduire la place. À corriger dans `assets/chat-panel/` (lot R), après
   une décision de design : combien de messages en attente montrer.
2. **Un clic traverse la bulle (O5, #82, #185, #219) — pas expliqué.** Un clic sur le bouton du mode ou du modèle, en bas
   d'une bulle, arrive sur la page et ouvre la bulle d'un autre élément. Les trois fois, la bulle venait d'être replacée
   à son ouverture (à droite puis dessous ; dessous puis dessus), et sa hauteur avait changé deux fois de suite
   (460 → 250 → 460 px) juste avant. Piste : la page dessine un instant son pied plus bas que la zone cliquable de la
   fenêtre. À reproduire sans fenêtre avec la suite exacte des messages `layout` / `bubble.size`.
3. **Premier clic sans effet (O3) — vu une fois sur environ 30.** Juste après l'entrée dans le mode, un clic arrivé sur
   la page n'a rien déclenché (aucun message de la page, aucun cadre de survol). Pas revu au second passage.

Ce qui était le test, pas le produit (corrigé dans le harnais) : clic sur un élément caché sous la bulle ; envoi alors
qu'une carte d'autorisation remplace la saisie ; distance mesurée contre l'élément parent au lieu de l'enfant cliqué ;
bulle qui a basculé de côté prise pour une bulle décrochée ; reste de bulle de moins de 30 px pris pour une bulle visible.

Encore rouges au second passage et pas triés un par un : 8 ouvertures sur `div.plans` / `div.plan-featured` / `div.hero-visual`
où la bulle montre aussi le message d'une autre conversation (`othersShown`). À regarder : ce peut être le modèle du
test (deux éléments qui partagent une conversation) ou un vrai mélange de conversations.

### Ce qui reste avant de sortir

1. Passe complète commune sur le commit groupé (§10) : c'est elle qui donnera la liste complète, les 39 parcours et les
   11 suites en vraie fenêtre n'ayant pas tourné sur ce lot.
2. Points 1 à 3 ci-dessus et les 8 ouvertures à trier.
3. Les suites écrites pour l'ancienne place de la bulle sur les éléments larges peuvent demander une mise à jour
   d'attente (règles 9 et 10) : chacune sera listée dans le rapport.

## 8 bis. Lot 1b — tri des deux points laissés par le monkey (24/11, branche `VALXXII/annotation-lot1b`)

Fait sans fenêtre, à partir du journal du monkey (graine 1) et d'un rejeu de la page dans un navigateur invisible
(`tests/chat/final/replay_opening.py`, ajouté à la partie sans fenêtre du test général).

### a) Les 8 ouvertures « message d'une autre conversation » : erreur du test

Le monkey numérote ses messages (`jt1x1`, `jt1x2`…) et cherchait ces jetons comme de simples morceaux de texte : à partir du
10ᵉ message, `jt1x1` se retrouve dans `jt1x13`, `jt1x14`… Les 8 échecs portent tous sur des messages 11 à 17, et la capture
montre bien les seuls messages de l'élément cliqué. **Aucun mélange de conversations dans le produit**, donc rien à chercher
dans 0.3.833. Corrigé dans le harnais (`qa_final.holds()` : jeton entier).

### b) Le clic qui traverse la bulle (#185, #219) : même cause que la saisie qui sort (#110)

Le rejeu reproduit le journal au pixel près. Deux défauts distincts, tous deux **déjà présents dans 0.3.833** :

1. **Le pied de la bulle est dessiné hors de la bulle quand des messages attendent.** Les messages en attente s'empilent
   au-dessus de la saisie sans limite de hauteur : avec 4 messages, la saisie et les boutons du mode et du modèle sont
   dessinés 340 à 370 px sous la surface, donc invisibles et hors de la zone cliquable. Le test cliquait à l'endroit où la
   page situe le bouton : le clic arrivait sur le site et ouvrait la bulle d'un autre élément. Pour l'utilisateur : une
   bulle sans saisie. **Pas corrigé ici** — c'est dans `assets/chat-panel/` (lot R) et il faut la décision de design
   (combien de messages en attente montrer). **Corrigé depuis par le lot R** (`358676e`, `d9dbf03` : 2 messages au plus,
   « +N en attente », saisie toujours entière). Le rejeu regarde si la page testée contient ce correctif : sans lui il
   dit « DÉFAUT CONNU, corrigé par le lot R » sans faire échouer ; avec lui — donc dès la fusion du lot R, sans rien
   changer — le contrôle est bloquant, à 269, 150, 120 et 104 px offerts (vérifié sur la branche du lot R : 7 / 7).
2. **La bulle s'ouvre à une mauvaise hauteur, puis se corrige** (vu : 460 → 250 → 460 px en un instant). Quand un autre
   élément travaille ou attend une autorisation, l'hôte envoyait la conversation à la page *avant* le message d'ouverture,
   puis les nouvelles limites, puis l'ouverture. La page répondait aussitôt avec une hauteur calculée pour la bulle
   d'avant ; l'hôte la prenait pour la réponse à l'ouverture, choisissait le côté avec (dessus au lieu de dessous) et
   affichait la bulle, corrigée deux fois ensuite. **Corrigé** dans `src/chat-comment.h` : l'ouverture est le seul message
   envoyé, la conversation part avec elle (`ShowAside(…, forBubble)`, `AsideForBubbleShown`, `bubble.opening`). Trois
   contrats ; le rejeu montre une seule hauteur annoncée et une bulle affichée une fois.

### À vérifier en vraie fenêtre

- Ouvrir une bulle sur un élément pendant qu'un autre attend une autorisation : elle apparaît une fois, à sa hauteur, sans
  rétrécir ni regrandir (journal : plus de lignes « bubble frame … (carried) » juste après « shown at its place »).
- Le délai d'ouverture (objectif 150 ms) ne s'allonge pas : la bulle attend maintenant la vraie réponse de la page.
- La bande « Commencera après le travail en cours sur … » s'affiche toujours dans une bulle ouverte pendant qu'un autre
  élément travaille.
- Monkey graine 1 : les 8 échecs « autre conversation » ont disparu ; #185 / #219 restent tant que le point 1 est ouvert.
- Le correctif du lot 1 pour la bulle qui saute après la bascule (#82) n'a toujours pas été revu en vraie fenêtre.

## 9. À prévoir — les trois dispositions des onglets (#127)

Pas encore fait : à ajouter au test général quand la branche `VALXXII/127-sidebar` de Builder sera fusionnée dans main.

Le navigateur aura trois dispositions : onglets en haut, panneau latéral, panneau compact. La zone de page n'a pas la même
taille ni la même position dans chacune ; or tout le placement de la bulle en dépend. Les parcours du mode annotation
doivent donc tourner dans les trois.

Ce que Builder doit fournir (demandé par le coordinateur) :

- une option de lancement par disposition, non enregistrée dans le profil (par exemple `--tab-layout=top|side|compact`) ;
- une ligne de journal au démarrage qui dit la disposition active ;
- des noms d'accessibilité identiques dans les trois dispositions.

Ce que le test général fera (partie en vraie fenêtre seulement ; la partie sans fenêtre ne dépend pas de la disposition) :

| Élément | Prévu |
|---|---|
| `manifest.json` | Une liste `layouts` (`top`, `side`, `compact`) ; chaque suite dit dans quelles dispositions elle tourne |
| Lanceur | Lance la suite une fois par disposition, avec l'option de lancement ; échec si la ligne de journal ne confirme pas la disposition demandée |
| Rapport | Une ligne par suite et par disposition ; une disposition non lancée = rouge, comme toute suite sautée |
| Couverture | La bulle entière dans la zone de page (#130) et « clic = bulle » sont vérifiés dans les trois |

Durée (ce sont des **estimations**). **Décidé le 24/11 : le choix « retenu » ci-dessous.** Tout rejouer trois fois n'est pas nécessaire.

| Choix | Contenu | Durée de nuit |
|---|---|---|
| Aujourd'hui | Une seule disposition (en haut) | 1 h 45, prévoir 2 h 15 |
| **Retenu** | Tout en haut ; les parcours et `comment-129-130` rejoués en latéral et en compact (≈ 23 min chacun) ; le monkey garde 3 graines, une par disposition | ≈ 2 h 30, prévoir 3 h |
| Écarté | Toutes les suites en vraie fenêtre dans les trois dispositions (≈ 1 h de plus par disposition) | ≈ 3 h 45, prévoir 4 h 30 |

Le choix retenu tient dans une tournée de nuit de 3 h, sans marge.

## 10. Calendrier et lots, version du 24/11 après-midi

Décision du propriétaire : aller plus vite, avec la même exigence. Ce tableau remplace l'ordre du §3.3.

| Lot | Contenu | Qui | État |
|---|---|---|---|
| 0 | Test général, harnais | ce worker | Fait |
| 1 | Bulle et clic : #130 C règles 7 à 10, note sous la bulle, bulle qui saute après la bascule | ce worker | Codé ; pas prouvé vert en vraie fenêtre (§8) |
| Mode Focus | Mode Focus avec le mode Annotation | worker Focus | Fusionne juste après le lot 1 |
| R | Retrait de l'ancien système (lanceur et cartes, historique et Ctrl+Maj+H, ancienne note « Ajouter », lot « Traiter ensemble », Ctrl+Entrée « garder en annotation », lignes d'historique des Réglages sauf « Effacer toutes les annotations… ») ; chat allumé sur `file://` et en fenêtre privée (O12) ; chat ouvert dès l'entrée en Panneau ; parcours local / en ligne (ancien lot 3). Le pont MCP reste | worker R | En cours |
| 2 | Premier lancement et autorisations (O8, O10) | worker 2 | En cours |
| 5 | Agents réels (O9), nettoyage (O11) | worker 5 | En cours |
| #127 | Panneau latéral, 3 dispositions (§9) | Builder | Après R |
| 4 | Suivi au défilement et vitesse d'ouverture (O4, O6, règles 5, 6, 11 de #130) | worker 4 (30/11) | Codé et vérifié hors écran (§15) ; la vérification à l'écran attend la levée de la pause |

Ordre de fusion dans main, fixe : lot 1 → Mode Focus → lot R → lot 2 → lot 5, puis #127.

Règles communes :

- **Un propriétaire par fichier sensible.** Lot 1 : `src/chat-comment.h`, `src/chat-bubble.h`, `tests/chat/final/*`,
  `tests/annotation-general/*`, `tests/chat-panel/run.py`, `tests/chat/chat_qa*.py`. Lot R : `src/annotation-mode.h`,
  `src/chat-host.h`, `src/chat-host-ui.h`, `src/chat-host-turn.h`, `src/chat-panel-view.h`, `assets/chat-panel/*`, les
  réglages et les textes des annotations. Dans les tests du lot 1, le lot R ne touche que ce qui concerne les fonctions
  retirées. Les lots 2 et 5 ne possèdent que leurs nouveaux fichiers.
- **Se remettre sur main** au moins deux fois par jour et après chaque fusion.
- **Une seule passe complète** (`run.py --night --build`) sur le commit groupé final : c'est elle qui autorise la sortie.
  Objectif : deux passes complètes par jour, annoncées, en journée aussi.
- **Arrêter un processus** seulement par son numéro, jamais par son nom ou sa ligne de commande.
- **Pause** : le fichier `build/annotation-general/PAUSE` quand le propriétaire a besoin de l'écran.

## 11. Lot 1c — cadre de la bulle pour un élément dans un iframe (24/11 soir, branche `VALXXII/annotation-lot1c`)

Défaut vu par le propriétaire sur la page bac à sable : un clic sur « Standard · 3 à 5 jours », dans le bloc « iframe même
origine », ouvrait la bulle près du clic, mais le cadre de sélection (« div.opt 254x35 ») était dessiné **en haut à gauche de
la page**, par-dessus le champ e-mail.

### Cause et correction

Le cadre de la bulle est dessiné par le script de page (`src/annotation-script.h`, `bxPlace`). Il utilisait la position de
l'élément **dans son iframe**, sans ajouter la place de l'iframe dans la page. La position envoyée au navigateur pour placer
la bulle, elle, ajoutait bien ce décalage — mais celui du moment du clic, jamais relu : la bulle ne suivait donc pas un
défilement de la page (second défaut, trouvé en écrivant le test).

Corrigé : la place des iframes de l'élément est relue à chaque vérification et à chaque défilement (`frameChain`, `chainAt`) —
iframes imbriqués, bordure et marge intérieure de l'iframe, page défilée, iframe défilé (son propre défilement est écouté).
Un élément en partie caché par son iframe n'est encadré que pour sa partie visible ; entièrement caché, aucun cadre n'est
dessiné par-dessus la page ; un iframe retiré de la page = élément disparu (règle des 500 ms déjà en place).

### Autre origine et canvas : ce que fait le produit

- **Iframe d'une autre origine** : le navigateur ne peut pas lire son contenu (sécurité). Le produit le traite comme **une
  seule boîte** (règle déjà écrite dans le script : « a cross-origin iframe is annotated as a box ») : survol, sélection et
  cadre de la bulle entourent l'iframe entier. Vérifié, correct.
- **Canvas** : une seule boîte aussi, le canvas lui-même (il n'a pas d'éléments à l'intérieur). Vérifié, correct.

### Questions pour Designer (aucune règle validée, rien n'a été inventé)

1. Élément dans un iframe, **sorti de la zone visible de son iframe** (l'iframe a défilé) : le cadre disparaît (fait, c'est
   la seule chose exacte), mais la bulle reste accrochée à la position de l'élément, donc à côté d'un endroit vide. Doit-elle
   se comporter comme pour un élément sorti de l'écran (règle 6 de #130 : elle part avec lui) ?
2. Iframe d'une autre origine : faut-il dire à l'utilisateur pourquoi il ne peut viser que le bloc entier ?
3. Après un rechargement de la page (modification de l'agent), le cadre d'un élément situé dans un iframe n'est pas redessiné
   (le navigateur ne retrouve par son nom que les éléments de la page elle-même) ; de même la marque de conversation
   (« En attente »…) n'est pas dessinée sur ces éléments. Limites d'avant, à décider.

### Tests

- Sans fenêtre : `tests/chat/final/page_frames.py` (suite `page-frames`, partie jour) — 46 contrôles à 100 % et 125 % ; la
  vérité des positions est celle du moteur (DevTools), pas le calcul du script. Sur l'ancien script : 20 échecs, dont le cadre
  en haut à gauche ; sur le nouveau : 0.
- Nuit (vraie fenêtre) : parcours `e1b_cadre_dans_iframe` dans `tests/chat/final/journeys.py` — clic dans l'iframe du site
  d'essai, cadre autour de l'élément, encore après un défilement de la page ; les invariants habituels vérifient que la
  bulle suit.

## 12. Lot 1d — la bulle dans les iframes : décisions du propriétaire (24/11 soir, branche `VALXXII/annotation-lot1d`)

Réponses aux questions du §11, planches Paper validées (page « #127 — Panneau latéral », tout en bas).

### Cas 1 = A — l'élément sort de son iframe : la bulle reste collée au bord

Planche « Iframes · cas 1 · l'élément sort de l'iframe · A (maquette prête) ». Quand on fait défiler **l'intérieur** d'un
iframe et que l'élément choisi en sort, sa bulle ne disparaît pas : elle reste collée au bord de l'iframe, du côté par où
l'élément est sorti, et ce qu'on est en train d'écrire n'est jamais perdu. Quand l'élément revient, tout redevient normal.
Dans la page elle-même, rien ne change (un élément sorti de l'écran emporte sa bulle).

Fait dans le script de page (`src/annotation-script.h`, `stick`) : la position donnée au navigateur pour placer la bulle
est celle de l'élément **tant que l'iframe le montre** — la partie encore visible, puis un point du bord par lequel il est
sorti. Valeur Paper reprise : le haut de la bulle se trouve 4 px au-dessus du bord haut de l'iframe (c'est le « −4 » habituel
de la bulle à côté de son élément). Le cadre de sélection, lui, n'est plus dessiné quand l'élément n'est plus visible (§11).

**Un point de la planche n'est pas codé** : la petite flèche « ↑ » dessinée sur le bord de la bulle. La planche ne dit pas
si c'est un vrai repère à afficher dans le produit ni ses mesures dans la vraie bulle (elle se dessinerait dans la page du
chat, fichiers du lot R). À confirmer avec Designer avant de la coder.

### Cas 3 — l'iframe se recharge

Planche « Iframes · cas 3 · l'iframe se recharge (maquette prête) ». Avant : l'élément a son cadre et sa marque
« En attente ». Pendant le rechargement : ils disparaissent un instant. Après : si l'élément est retrouvé, ils reviennent,
comme après le rechargement de la page ; sinon rien n'est redessiné et la conversation garde sa puce.

Fait :
- le script de page retrouve un élément d'iframe par son nom **dans** l'iframe, cherché dans tous les iframes de même
  origine de la page (`deepFind`, `keyFind`) : un seul élément dans un seul iframe, sinon rien ;
- la marque de conversation (« En attente »…) est maintenant dessinée aussi pour un élément d'iframe (elle ne l'était
  pas du tout) : le navigateur la demande par la clé de l'élément (`SyncMarks`, `src/chat-comment.h`) ;
- après le rechargement de la page, le navigateur redonne l'élément de la bulle par cette même clé (`FollowBubbleElement`).

Limites dites clairement : deux iframes qui contiennent le même élément au même nom = élément non retrouvé (rien n'est
dessiné) ; un élément dans un composant web (shadow DOM) reste sans marque, comme avant ; si le rechargement de l'iframe
dure plus d'une demi-seconde et que rien n'est en cours dans la bulle, la bulle se ferme comme pour un élément disparu de
la page (règle déjà en place), sa conversation reste dans l'historique.

### Cas 2 — iframe d'un autre site

Pas codé ici : carte d'explication + « En savoir plus », par Builder, d'après la planche v2.

### Tests

- Sans fenêtre : `tests/chat/final/page_frames.py`, 70 contrôles (cas 1 : sortie par le haut, par le bas, iframe imbriqué,
  page défilée pendant que la bulle est collée, retour ; cas 3 : cadre et marque retrouvés, élément absent, retour, clé
  après rechargement de la page, clés refusées). Contrats du navigateur : 4 de plus ; une unité (`FrameKey`).
- Nuit (vraie fenêtre) : le parcours `e1b_cadre_dans_iframe` a trois étapes de plus — bulle collée au bord haut de
  l'iframe sans cadre, retour, iframe rechargé.

## 13. Lot 1e — inspecteur d'espacements : la marge d'un enfant à part du gap (branche `VALXXII/annotation-lot1e`)

Question du propriétaire (24/11) : au survol de `form.checkout`, toutes les bandes entre les champs étaient hachurées mais
une seule portait une valeur, « 6 », alors que la première faisait 26 px de haut. Ce n'était pas un défaut du code : la
règle validée était « une valeur par valeur distincte », et le code hachurait tout l'espace réel entre deux enfants, marges
des enfants comprises.

Choix du propriétaire : **B**, planche « 5.3 · Espacements au survol — padding, gap et marges (maquette prête) », page
« MCP - Design UI UX ». Quand un enfant a sa propre marge, l'espace réel = la marge + le gap, chacun avec sa bande et sa
valeur :

- **marge de l'enfant** : aplat clair `#FBE3EF`, sans hachures, collé à l'enfant ; valeur dans une pastille de 14 px de
  haut, fond `#FBE3EF`, contour 1 px `#D63E92`, texte `#B0307A` ;
- **gap** : les hachures roses habituelles, dans ce qui reste entre les marges, avec sa pastille pleine `#D63E92` ;
- une valeur par valeur distincte et par axe, pour les marges comme pour le gap ; rien sous 4 px ;
- la pastille d'une marge se place 12 px après celle du gap quand elles se toucheraient (valeurs de la planche : 192 = 160
  + 20 + 12).

Sur `form.checkout` : « 20 » en aplat sous le titre, puis « 6 » hachuré, puis « 10 » en aplat au-dessus du libellé.

Fait dans le script de page seulement (`src/annotation-script.h` : `spaceGeometry`, `drawSpace`, `labelPlace`).

Décidé (24/11, 22 h 40) :
- **Police des valeurs** : on garde Inter Display (décision D8), comme les pastilles voisines ; la planche, qui écrit
  JetBrains Mono, sera alignée par Designer.
- La pastille d'une marge ne se déplace que si elle recouvrirait vraiment une autre pastille (elle se met alors 12 px après,
  valeur de la planche) ; les pastilles de padding et de gap gardent leur règle d'avant.
- Les marges ne sont montrées qu'entre deux enfants, là où il y a un gap (pas la marge du premier enfant vers le haut du
  conteneur, ni les conteneurs sans gap) : la planche ne montre que ce cas.

**Suite à prévoir, après la fusion du lot R dans main** : la copie native du cadre au moment du clic. Pendant la capture, le
cadre et les hachures sont redessinés par le navigateur lui-même (`src/annotation-frame.h`, `src/annotation-host.h`, et
`src/annotation-mode.h` qui appartient au lot R). Cette copie ne connaît pas encore les marges : elle montre le padding et
le gap (réduit à sa vraie part), sans l'aplat. Elle devra dessiner l'aplat et sa pastille aussi ; le message de sélection
garde pour l'instant sa forme (padding, gaps, deux sortes de pastilles), vérifié par le test.

Test sans fenêtre : `tests/chat/final/page_frames.py`, partie « margins » — la carte de la planche au pixel, un formulaire
comme celui du bac à sable, une rangée, une grille, un conteneur sans marges, et le message de sélection inchangé :
104 contrôles sur 104 (dont 34 pour cette partie), à 100 % et 125 %.

## 14. Lot R — retrait de l'ancien système (24/11, branche `VALXXII/annotation-lotR`)

État : **codé, partie sans fenêtre verte (11 suites sur 11, commit `88ac0bd`) ; pas encore prouvé en vraie fenêtre.** Le lot ne sort qu'après la nuit commune
(lots 1, 2, R et 5 ensemble) verte sur le commit final. Le lot R contient le lot 1 et fusionne après lui et après le Mode
Focus.

### Ce qui est retiré

| Élément | Où | Preuve sans fenêtre |
|---|---|---|
| Lanceur (bouton en bas à droite de la page, pastille, anneau) et ses cartes (« Annotation ajoutée », « Lue par… », « … n'a pas pu la traiter », « … s'en occupe », « … a terminé ») | `src/annotation-launcher.h` supprimé ; état et suivi du magasin retirés de `src/annotation-mode.h` | Contrat « lot R » ; `annotations-ui` |
| Historique des annotations et Ctrl+Maj+H (filtres, détail, « Rouvrir », « Copier en Markdown », suppression et son annulation) | `src/annotation-history.h` supprimé ; commande retirée de `src/main.cpp` | Contrat « Ctrl+Maj+H is no longer a shortcut » |
| Ancienne note (« Ajouter », « Ce que l'agent verra », « Demander à l'agent » de la note, « Capture impossible ») | `src/annotation-note.h` supprimé ; `OnSubmit`, la capture « en retard » et le panneau différé retirés | Contrat « a selection goes to the chat or nowhere » |
| « Garder en annotation » (Ctrl+Entrée dans le chat) et sa ligne « Gardé en annotation » | hôte (`KeepAnnotation`) et page (`panel.js`, `panel.css`) | Page : « lot R: Ctrl+Entrée keeps no annotation » |
| Le « lot » « Traiter les annotations » (O7) | `src/chat-batch.h`, `src/chat-host-batch.h` supprimés ; page, scénarios de démonstration, tests | Contrat et page « no batch » |
| Clic droit « Copier la dernière annotation en Markdown » | `src/annotation-mode.h` | Contrat |
| Réglages › Annotations : « Conserver les terminées », « Ouvrir le dossier des annotations », « Ctrl+Maj+H ouvre l'historique » | `src/settings-panel.h`, `src/annotation-settings.h` | `tests/annotation_settings_test.cpp` (nuit), `settings_test` |
| 156 textes français / anglais sans usage, les aides d'affichage et `src/annotation-problem.h` | `src/i18n-catalog.inc`, `src/annotation-host.h`, `src/annotation-kit.h`, `src/annotation-capture.h` | Barrière de traduction : 0 constat |
| 7 scripts de promenade de l'ancienne note et de l'ancien historique (hors test général) | `tests/annotations/sandbox_qa_v2.py`, `…_v3b.py`, `capture_timing.py`, `flash_only.py`, `global_store_walk.py`, `settings_walk.py`, `idle_measure.py` | — |

Gardés : le bandeau, l'interrupteur Commentaire / Panneau, la bulle, le chat et son historique de conversations, la
capture et le cadre natif, « Connecter un agent », le tutoriel #125, le magasin et le pont MCP avec ses 5 outils. Dans
Réglages › Annotations : les agents, « Proposer de connecter un agent », « Ctrl+Maj+A lance le mode Annotation. » et
« Effacer toutes les annotations… » (avec sa confirmation).

### Ce qui change (décisions du propriétaire, 24/11)

| Sujet | Comportement | Preuve sans fenêtre |
|---|---|---|
| **A — Fichier local (`file://`)** | Le chat y est allumé, en Commentaire comme en Panneau. Le « site » d'un fichier est le **dossier qui le contient** : ses conversations, ses choix et son dossier de projet sont ceux de ce dossier, pas ceux de tous les fichiers du disque | Unités « file site », « SiteOf » ; contrats « decision A » |
| **A — Fenêtre privée** | Le chat y est allumé. Ce qu'il garde (conversations, mémoire site → dossier, copies des fichiers prises avant un tour) va dans un dossier propre à la fenêtre, à côté de son registre : `annotations-private\<aléa>.data`. Tout est effacé à la fermeture, et au démarrage suivant si la fenêtre a été tuée. Les éléments envoyés sont inscrits au registre avant d'être écrits au magasin | `annotation_private_test` : 3 cas ajoutés (fermeture, arrêt brutal, écriture tardive ; un lien dans le dossier n'est jamais suivi) |
| **B — Conversation dont l'élément a disparu** | Plus d'entrée dans Commentaire : on la retrouve dans l'historique du chat, en Panneau | — |
| **C / F — Pont MCP** | Option (a) : le pont et ses 5 outils sont gardés tels quels, « Connecter un agent » aussi. Fait vérifié dans le code : les 5 outils ne font que lire et traiter des annotations stockées ; **aucun n'agit dans le navigateur** | — |
| **D — Réglages** | « Effacer toutes les annotations… » est gardé, dernière ligne du groupe « Mode Annotation ». Le nettoyage automatique reste, à la durée déjà enregistrée (30 jours par défaut), sans réglage | `settings_test` |
| **Chat ouvert au lancement** | En Panneau, le chat s'ouvre dès que le mode démarre (vue vide et suggestions), sans prendre le clavier. La page ne bouge donc plus au premier élément choisi. Commentaire : inchangé | Contrats « opens with the mode », « takes no keyboard focus » |
| **Ctrl+Maj+D** | Sur le chat ouvert par le lancement : le premier appui met le curseur dans la saisie, le suivant le ferme | Contrat |
| **Messages en attente dans la bulle (O5)** | La bulle montre au plus les 2 messages en attente les plus récents, chacun coupé à 2 lignes sous un fondu (jamais « … »). Au-delà de 2, une ligne « +N en attente » (13 px, gris #A6A6A6, chevron) au-dessus d'eux ouvre toute la liste (160 px au plus, défilement propre, fondu en haut) et la referme. La saisie reste toujours entière : c'est la file qui rétrécit. C'est la cause de O5 #110 (4 messages = 532 px pour 428) | Page : 8 vérifications « bubble (queue, lot R) » ; contrat |
| **10 éléments** | Un 11ᵉ clic en Panneau n'ajoute rien, ne dessine ni cadre ni capture, et le bandeau neutre au-dessus de la saisie dit « 10 éléments au maximum. Envoyez la demande ou retirez-en un. » pendant 4 s, à chaque clic en trop | Contrats « 11th element » ; test de langue |

### Sécurité d'un fichier local

- Le dossier donné à l'agent est **celui du fichier ouvert, jamais un dossier au-dessus**. L'utilisateur peut en choisir un
  autre lui-même, avec l'écran existant.
- Un dossier large (Bureau, Documents, Téléchargements, racine OneDrive) n'est que **proposé** : l'écran existant « Où est
  le code de ce site ? » demande. Un dossier refusé (racine d'un disque, dossier du profil, Windows, Program Files)
  n'est même pas proposé. Ce sont les règles déjà appliquées aux projets locaux.
- Un partage réseau (`file://serveur/…`) reste éteint (règle de #125).
- Le pont des annotations **n'est pas donné** à la session d'un fichier local : le magasin n'a pas de « site » pour un
  fichier, le pont n'aurait pas pu être limité à ce dossier.
- Les autorisations (Demander / Auto / Planifier), les cartes Refuser / Autoriser et « Tout annuler » sont les mêmes
  que sur un projet local. Rien de nouveau n'est accordé.
- Comme sur un projet local, le texte d'un élément de la page part dans la demande à l'agent : un fichier HTML reçu
  d'ailleurs peut contenir un texte piégé. Rien de nouveau, mais un fichier téléchargé est un cas plus courant.

### Limites à connaître en fenêtre privée

- L'agent lui-même (Claude Code, Codex) garde ses propres traces de session sur le PC, comme pour tout usage hors du
  navigateur. Le navigateur ne les écrit pas et ne peut pas les effacer.
- La liste des modèles des agents (`annotations-chat\agent-options.json`) reste commune : ce n'est pas une trace de
  navigation. La préférence Commentaire / Panneau est lue depuis les fenêtres normales.
- Si l'effacement ne peut pas finir à la fermeture (un fichier encore ouvert), le registre reste et le démarrage suivant
  finit le travail.

### Conséquences visibles, sans nouveau design

1. En Panneau, le rappel du bandeau « Aucun agent connecté · Connecter » ne se montre plus : il se cachait déjà quand le
   chat est ouvert, et le chat est ouvert dès le lancement. Il se montre toujours en Commentaire, et quand le panneau est
   fermé. La fenêtre « Connecter un agent » au lancement et le tutoriel s'ouvrent comme avant.
2. En Panneau, le mode survit à un rechargement de la page (comme en Commentaire).
3. Ctrl+Entrée dans le chat envoie comme Entrée.
4. L'infobulle du bouton d'envoi n'a plus qu'une ligne (« Demander à l'agent ») ; la rangée de touches sous la saisie n'a
   plus « Ctrl ↵ Annotation ».
5. Une conversation enregistrée qui contenait une ligne « Gardé en annotation » la perd à la réouverture.

### À montrer à Designer

- Réglages › Annotations : la place de « Effacer toutes les annotations… » (dernière ligne de « Mode Annotation », sous
  l'interrupteur, au-dessus du rappel du raccourci).
- L'infobulle d'envoi sur une ligne et la rangée de touches à deux entrées.
- Textes qui parlent encore de « notes » lues par un agent extérieur : « Vos notes et captures… » (fenêtre « Connecter
  un agent » et tutoriel), « Connecté · a lu vos annotations … » (Réglages).
- Le message « 10 éléments » réutilise le bandeau neutre existant, sans valeur nouvelle ; Paper n'a pas été ouvert.

### Laissé tel quel et listé, sans deviner

- Le chat écrit toujours chaque élément envoyé dans le magasin (pris puis terminé par son agent) et donne toujours le pont
  à sa session sur un projet local. Plus rien dans le navigateur ne lit ces entrées ; seul un agent extérieur connecté le
  peut. À décider dans un lot à part (option b du pont).
- Fonctions du magasin sans appelant dans le navigateur ni dans le pont, gardées avec leurs tests : mise à la corbeille
  et restauration, réouverture, comptage des annotations prises, libération forcée, chemin d'une capture.
- Un fichier dans un dossier large (Bureau, Téléchargements) : la question « Où est le code de ce site ? » est prouvée
  par contrat seulement, pas par un essai (il faudrait écrire dans le vrai Bureau de l'utilisateur).

### Fichiers du lot 1 touchés (accord du coordinateur)

`src/chat-comment.h` (code du lanceur et de son historique, drapeau « annotate » de l'envoi retenu, tests « fenêtre
privée » et « fichier » remplacés par la règle commune, drapeau `noFollow`), `src/chat-bubble.h` (une ligne),
`tests/chat-panel/run.py`, `tests/chat/final/journeys.py` (parcours `c3_historique_du_lanceur` retiré),
`tests/annotation-general/manifest.json` et `coverage.json` (une suite et 5 lignes de plus, O7 et O12 prouvés). La
fonction `CloseStaleNote` du lot 1 (elle fermait l'ancienne note) est retirée à la fusion : il n'y a plus de note.

### Vérifications sans fenêtre

Trois passages complets de la partie sans fenêtre (`python tests/annotation-general/run.py --day`) le 24/11, arbre
propre, chacun sur un nouveau commit, aucune relance d'une suite dans un passage :

| Passage | Commit | Verdict |
|---|---|---|
| 1 | `ea7f36e` | ROUGE, 10 sur 11 (`chat-panel` : la mesure de vitesse à 16,3 ms) |
| 2 | `3d36be2` | ROUGE, 10 sur 11 (`chat-panel` : une autre vérification liée à la vitesse) |
| 3 | `88ac0bd` (code final du lot) | **VERT, 11 sur 11**, 16 min 20 s ; objectif `accuse-ouverture-16ms` manqué et rapporté |

Tableau du premier passage :

| Suite | Résultat |
|---|---|
| `i18n` | réussi (0 constat) |
| `chat-units` | réussi (unités + 129 contrats sur 129) |
| `model-switch-128` | réussi |
| `annotation-units` | réussi (dont `annotation_private_test` : 68 vérifications) |
| `chat-panel` | **échec : 1 vérification sur 830** |
| `page-v4`, `fake-agent`, `snapshots` | réussi |
| `annotations` | réussi (magasin, pont, connexion Claude / Codex sur dossiers redirigés) |
| `annotations-ui` (hors écran) | réussi (985 vérifications) |
| `acp` (sans console) | réussi |

- **Premier passage** : une **mesure de vitesse** (la page doit accuser l'ouverture d'une bulle en moins de 16 ms) :
  16,3 ms, puis 16,4 ms sur la suite relancée seule, 12,6 ms sur un passage antérieur du même code. Sur le commit du
  lot 1 seul, la même suite donne 15,0 ms : la mesure est à sa limite avec ou sans le lot R. Décision du coordinateur
  (24/11, dans l'esprit de la décision 5) : c'est maintenant l'**objectif** `accuse-ouverture-16ms`, mesuré et écrit à
  chaque passage, plus jamais bloquant.
- **Second passage** : l'objectif est rapporté (« manque », 19,3 ms) et ne bloque plus ; c'est une autre vérification
  qui échoue, « bubble: the next `layout` shows it again, opening from the element's side (180 ms) », qui lit une
  animation de 180 ms et dépend elle aussi de la vitesse de la machine. Elle avait réussi aux trois passages
  précédents du même code. Les 10 autres suites sont vertes aux deux passages.
- **Troisième passage** (commit `88ac0bd`, avec les corrections pour le lecteur d'écran) : vert, les 11 suites. La
  vérification du second passage réussit ; l'objectif de vitesse est manqué et écrit dans le rapport.
- Pendant ces passages, plusieurs autres agents compilaient et jouaient leurs tests sur la même machine. À retenir :
  la suite `chat-panel` contient des vérifications qui dépendent de la vitesse de la machine et peuvent échouer une
  fois sur trois quand elle est chargée. La nuit, rien d'autre ne doit tourner.

Aussi vérifié : le produit entier compile sans avertissement (vérification de syntaxe de `src/main.cpp` avec le mode
annotation et le chat) ; `settings_test`, `i18n_test` (78 vérifications) ; la page du chat seule : 843 sur 844 (les 9
vérifications de la file d'attente de la bulle réussies, la même mesure de vitesse en échec). Deux défauts du passage
« Narrateur » du lot 5 sont corrigés dans la page : l'infobulle du bouton d'envoi n'est plus lue quand elle est cachée,
et les boutons (suggestions, fichiers modifiés, conversations) ne sont plus annoncés « élément de liste ».

### Ce qui n'est pas prouvé (nuit)

- Tout ce qui demande une vraie fenêtre : `tests/chat/chat_qa_lot_r.py` (suite `lot-r`, jamais lancée), et les scripts
  adaptés sans pouvoir être rejoués : `chat_qa_run.py` (étapes du lot et de « Garder en annotation » remplacées, chat
  ouvert au lancement), `chat_qa_v12.py`, `chat_qa_comment.py`, `chat_qa_comment_v4b.py`, `journeys.py`,
  `tests/annotation_settings_test.cpp` (il affiche le tiroir des Réglages).
- Le chat ouvert au lancement change le début de presque tous les scripts qui démarrent en Panneau : des attentes
  « le chat s'ouvre au premier clic » peuvent rester dans des scripts que je n'ai pas le droit de réécrire en entier
  (`tests/chat/final/`). La première nuit le dira, script par script.
- En fenêtre privée le navigateur n'écrit pas de journal : le script de nuit lit les fichiers sur le disque et la page
  du chat, pas le journal.
- L'adresse du réseau local et les sites en ligne du parcours `local_en_ligne` sont des noms renvoyés vers 127.0.0.1
  par une règle du moteur ; si le moteur n'applique pas cette règle à une adresse IP, l'étape « la page se charge »
  échouera et il faudra un autre moyen.
- Les trois dispositions des onglets (#127) : le script du lot R ne joue que la disposition par défaut. À étendre
  (`--tab-layout`) quand #127 sera fusionné.

### Ajouts du 24/11 après-midi (page du chat)

- **Deux corrections du lot 2 reprises** (O10, O8) : Échap maintenu ne fait qu'une chose ; la carte d'autorisation en
  cours de réponse n'est plus redessinée ; « Se connecter » lance la connexion de l'outil dès le premier clic. Ajouté
  par le lot R : quand le navigateur redonne le clavier au chat, il va sur la carte, jamais sur « Autoriser ».
- **Le symbole Entrée dit vrai** (décision du propriétaire) : « ↵ » sur « Autoriser » et l'annonce « Autoriser avec
  Entrée » n'apparaissent que lorsque la carte a le clavier. Après un message de l'utilisateur, le bouton dit seulement
  « Autoriser » ; la règle de sécurité (SEC-23) ne change pas.
- **« Claude Code n'est pas connecté. »** (décision du propriétaire) pour quelqu'un qui ne s'est jamais connecté ;
  « Vous n'êtes plus connecté à … » seulement si Browser l'a vu connecté depuis son lancement. D'un lancement à l'autre,
  Browser ne le retient pas : la phrase par défaut est alors « n'est pas connecté », toujours vraie.
- **La saisie ne sort plus de la bulle** (#110, et le clic qui traverse la bulle #185 / #219, trouvés par le rejeu du
  lot 1b) : quand la bulle a peu de hauteur, la liste des messages en attente prend ce qui reste (coupée en haut sous
  le fondu, défilable) ; sans place pour une ligne, il ne reste que « +N en attente » ; la saisie et ses boutons restent
  entiers dans la bulle. Avec de la place, rien ne change par rapport au dessin validé.

## 15. Lot 4 — la bulle pendant le défilement et quand la page se réorganise (30/11, branche `VALXXII/annotation-lot4`)

État : **codé, vérifié hors écran** (les tests à l'écran sont en pause, demande du propriétaire). Rien n'a été cliqué ni
tapé à l'écran : tests sans fenêtre, navigateur sans tête, et un vrai navigateur sur un bureau Windows jamais affiché.

### Ce qui est corrigé

| Sujet | Cause trouvée | Correction | Preuve hors écran |
|---|---|---|---|
| **« Bascule puis clic » : bulle à 37,6 px d'une carte** (monkey graine 3 #117 #125, graine 1 #252, dans les trois dispositions) | La place de la bulle était gardée par rapport au bord **gauche** de l'élément, même quand la bulle est à sa **droite** (et par rapport à son haut quand elle est dessous). Le journal du monkey le montre : la carte `div.plan-featured` mesurait 491 px de large à l'ouverture, 428 px après la réorganisation de la page ; la bulle restait à l'endroit de l'ancien bord droit | La bulle suit le bord de l'élément **de son côté** : bord droit pour une bulle à droite, bas pour une bulle dessous, coin bas-droit pour une bulle dans l'élément (`src/chat-bubble.h`, `AnchorOf`, `Anchored`). Et le script de page prévient le navigateur dès que l'élément change de taille ou de place sans défilement (avant : au contrôle suivant, jusqu'à 250 ms plus tard) | Unités : sur le code de main l'écart est de 75 px (bulle à droite) et la bulle dessous est 50 px **sur** l'élément ; sur la branche : 12 px. Page sans tête (`page_frames.py`, « reflow ») : sur main l'hôte garde l'ancienne taille (491 px) 5 fois sur 5 ; sur la branche, la nouvelle place arrive en deux images au plus, 5 / 5, à 100 % et 125 % |
| **Compact #75 : « bulle 62 px trop haut »** | Pas un défaut du produit : la bulle avait grandi près du bas de la page et avait remonté le long de son élément (règle 2 de #130 C : son bas à 8 px du bas). Le test ne connaissait pas la ligne du journal « slid up along its element » | Corrigé dans le test (`tests/chat/final/qa_final.py`, contrôle « distance Paper ») | Relu sur le journal du 25/11 : bas de la bulle exactement 8 px (10 px écran à 125 %) au-dessus du bas de la page |
| **#98 #173 : « R39 : un pas de défilement a changé le cadre de la bulle »** | Un mouvement de l'élément pendant l'ouverture (bulle pas encore montrée, elle attend sa page) était traité comme un pas de défilement : la fenêtre de la bulle était recadrée sans que la page le sache | Pendant l'ouverture, ou sans fenêtre, c'est un placement complet : la page reçoit son nouveau cadre (`PlaceBubble`) | Contrat ; bureau caché : la ligne n'apparaît plus |
| **E4 : hauteur (et sous-menu Effort) recalculée seulement au clic suivant** | Après un défilement, la place offerte à la bulle (sa hauteur sous un élément, la place de ses menus) n'était remesurée qu'à la prochaine nouvelle taille ou au prochain clic : la bulle grandissait d'un coup à ce clic, le sous-menu était calculé pour la place d'avant | 150 ms après le dernier mouvement de l'élément, la place est remesurée et dite à la page (`SettleBubble`) ; jamais à chaque pas du défilement (R39) | Unités, contrats ; bureau caché : la place dite à la page est celle où est la bulle après le défilement |
| **Règle 5 de #130 C** (et 6, 10, 11) | Pendant un défilement la bulle suivait seulement son élément : coupée par le bas ou le haut de la page alors que l'élément était entièrement visible | Pendant le défilement et quand la page se réorganise : à côté de son élément, la bulle reste **entière** (8 px des bords) tant que l'élément est à l'écran, et **sort avec lui** quand il sort, sans saut (règles 5, 6). Dessous / dessus : si elle est coupée et que l'autre côté la tient, elle change de côté (règle 10). Un changement de côté, ou une nouvelle place après un redimensionnement, est un **glissement de 120 ms** ; « Réduire les animations » : placement direct (règle 11) | Unités : à chaque position de défilement où l'élément est entier, la bulle est entière (3 hauteurs de bulle) ; le mouvement est continu (1 px de défilement = 1 px au plus) ; le glissement finit à 120 ms sans dépasser sa cible. Bureau caché : carte près du bas, bulle entière ; carte sortie, bulle partie avec elle ; retour, bulle à sa place |

Décisions prises sans planche nouvelle (à montrer à Designer, rien d'inventé côté dessin) :
- Un **petit** élément qui sort par le haut emmène sa bulle tout de suite (son haut 8 px sous celui de l'élément) ; un
  **grand** élément la garde à côté de ce qui reste de lui jusqu'à ce que son bas la pousse dehors. Même chose vers le bas.
- Une bulle **plus haute que son élément** qui sort avec lui reste visible un court instant après lui : elle le suit, elle
  n'est ni retenue au bord ni effacée d'un coup.
- Une bulle remontée par sa **propre croissance** (règle 2) garde ce décalage ; ce qu'un défilement lui a fait faire est
  repris quand le défilement rend la place.

### Pas changé dans ce lot

- **O4, suivi au pixel (± 2 px)** : il ne se mesure qu'image par image à l'écran (`comment-v5`). Rien n'a été changé au
  réglage du suivi. Le contrôle « suivi » du monkey ne compte plus les images où la bulle est tenue par un bord (règle 5 :
  elle ne suit plus l'élément au pixel là, c'est voulu).
- **O6, ouverture en moins de 150 ms** : objectif (décision 5), pas touché.

### Vérifié hors écran (30/11)

- `chat-units` : 570 vérifications (dont `TestLot4`), contrats de l'hôte 182 / 182.
- `page-frames` : 135 / 135 (dont « reflow », 100 % et 125 %) ; sur le script de main : 2 échecs, ceux du lot 4.
- `page-v4` 110 / 110, `replay-opening` 7 / 7, traduction 0 constat, `run.py --check` sans erreur, navigateur entier
  compilé sans avertissement.
- Bureau caché, vrai navigateur (`tests/chat/final/lot4_hidden_desktop.py`, faux agent, maison scellée, garde des agents ;
  ajouté à la partie nuit du test général, suite `lot4-hidden-desktop`) : **build de la branche 10 / 10** — carte rétrécie
  (491 → 428 px) puis poussée vers le bas : bulle à 12 px de son bord droit, haut à −4 ; place dite à la page après le
  défilement (E4) ; carte entière près du bas : bulle entière à 8 px du bas ; carte sortie : bulle partie avec elle ; retour :
  bulle à sa place ; aucune ligne « R39 ». **Même rejeu sur un build fait avec les fichiers de main : 5 / 10** — bulle à
  75 px de la carte rétrécie (au lieu de 12), toujours à 75 px après le retour, aucune place redite à la page après le
  défilement, bulle coupée par le bas (56 px visibles sur 84) alors que la carte est entière. La ligne « R39 » (#98 #173)
  n'apparaît pas non plus sur main dans ce scénario : pour elle la preuve est le contrat, et le monkey de la nuit.

### À vérifier à l'écran quand la pause sera levée (tournée de nuit)

1. La passe complète `python tests/annotation-general/run.py --night --build` sur le commit final de la branche.
2. Parcours (`tests/chat/final/journeys.py --only …`) : **`o1_regle5_defilement`** (nouveau, jamais lancé),
   `e4_defilement_puis_menu`, `m5_bascule_puis_clic`, `r44_grand_element_taille_utilisateur`, `r47_autorisation_defilement`,
   `e1b_cadre_dans_iframe`, `r07_r15_r19_r22_details`.
3. Monkey graines 1, 2 et 3, en haut **et** en latéral et compact (`CHAT_QA_TAB_LAYOUT`) : #117 #125 #252 (bascule puis
   clic), #75 (compact), #98 #173 (ligne R39) doivent avoir disparu ; l'invariant « bulle entière » vaut maintenant aussi
   après un défilement (`C130_SCROLL_RULES` allumé).
4. Suites : `comment-v5` (R39 molette, barre, clavier, bords haut et bas — objectifs ; aux bords la bulle est maintenant
   tenue entière, la mesure « bord » change), `comment-v5b`, `comment-v4` et `comment-v4b` (coin gardé pendant le tour),
   `comment-v3`, `comment-129-130`.
5. À regarder à l'œil : le glissement de 120 ms quand la bulle passe de dessous à dessus pendant un défilement, et après
   un redimensionnement de la fenêtre ; avec « Réduire les animations » allumé, aucun glissement.
6. Le rejeu sur bureau caché, sur le build de la nuit : `python -X utf8 -I tests/chat/final/lot4_hidden_desktop.py <build> nuit`.
