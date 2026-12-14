# Chat compact · B — values read in Paper

Source: Paper « Browser Design » (`01M6Q7YT14ZKMGET54ASPNGQEC`), page « 28 · Chat · actions regroupées », artboard
« Proposition — Chat compact · B », three scenes: « En cours », « Terminé · replié », « Terminé · déplié ». Read with
`get_tree_summary`, `get_jsx` and `get_node_info` (never from a screenshot), 14 Dec 2026. Panel exports at 1x:
`design/chat-compact-b-evidence/paper/{en-cours,replie,deplie}.png` (380 × 497 / 415 / 656).

Code: `assets/chat-panel/panel.js` (« compact turn »), `assets/chat-panel/panel.css` (`cb-*`), words in
`src/i18n-catalog.inc` (`chat_cb_*`, sent in `hello.strings`). Tests: `tests/chat-panel/compact_b.py`.

## What B is (board header)

« Pendant le travail, les étapes défilent dans un fil court : les 4 dernières, le reste replié en « 8 étapes plus tôt ».
Quand l'agent a fini, le fil disparaît : il reste la réponse et une rangée de pastilles par type (modifiés avec +/−, puis
lus, commandes, recherches avec une info-bulle). Chaque pastille ouvre sa liste. La barre « 7 fichiers modifiés » devient
la première pastille. » Height notes: running thread 358 px « plafonné à 6 lignes »; done 276 px; done unfolded 518 px
« une liste à la fois ».

## Turn

| Node | Value |
| --- | --- |
| Tour de l'agent | column, gap 10 |
| Modèle · effort (running) | « Sonnet 5.5 · Élevé », Inter Display 11/14, #FFFFFF66 |
| Modèle · effort (done) | « Sonnet 5.5 · Élevé · 1 min 12 s » (the model keeps its version) |
| Texte — réponse | 14/20, #FFFFFFE6 |
| Travaille | « Travaille… 41 s », 14/16 500, text gradient `in oklab 91deg, #FFFFFF66 1.45 %, #FFFFFFCC 11.48 %, #FFFFFF66 20.33 %` (the panel's existing shimmer) |
| Pastilles (done) | sibling of the turn in the thread (gap 12): 12 px under the answer |

## Live thread « Fil des étapes — en direct »

| Node | Value |
| --- | --- |
| Thread | column, gap 6, position relative |
| Rail | absolute, left 5, top 9, bottom 9, width 1, #FFFFFF1F |
| Row | flex, gap 8, align center (announcement: align start), position relative |
| Marker cell | 12 × 18, background #171717, content centred |
| Dot (« plus tôt », announcement) | 5 × 5, radius 3, #FFFFFF4D |
| « 8 étapes plus tôt » | 13/18, #FFFFFF66, no wrap; chevron 11 × 11 (Phosphor caret-down), white, opacity 0.45, rotate 180° |
| Announcement « Les espacements sont écrits en dur… » | 13/18, #FFFFFFB3, grows (wraps: 2 lines, 36 px) |
| Step done « A modifié tokens.css  +6 » | 13/18, #FFFFFF80, no wrap; check 12 × 12 white at 0.5; two spaces then « +6 » #7FD39A, a space, « −11 » #FF8A80 |
| Step running « Modifie Checkout.tsx… » | 13/18, #FFFFFFCC; ring 12 × 12 (viewBox 16: circle r 6 stroke #FFFFFF26 2, arc white 2 round) |
| Content | 8 earlier steps (folded), announcement, 3 edits done, 1 running |

Window: the last 4 tool steps, with the agent's words between them and the words that announce the oldest one; « N étapes
plus tôt » counts the tool steps folded (8 on the board = 6 files read + 2 searches).

## Chips « Pastilles par type »

| Node | Value |
| --- | --- |
| Pastilles + liste ouverte | column, gap 4 |
| Row | flex, align center, gap 4 |
| Chip | height 28, padding 0 8, gap 6, radius 6, #1F1F1F; open: #333333 |
| Icon | 12 × 12, white, opacity 0.5 — pencil-simple (modified), file-text (read), terminal-window (commands), magnifying-glass (searches), Phosphor Bold |
| « 7 fichiers modifiés » | 12/16 500 #FFFFFF; « +48 » 12/16 #7FD39A; « −31 » 12/16 #FF8A80 (Inter Display, not mono) |
| Count « 6 », « 2 », « 2 » | 12/16 500 #FFFFFFCC |
| Widths on the board | 184, 42, 41, 41 (Paper rounds each text box up to a whole pixel) |

## List « Liste — fichiers modifiés »

| Node | Value |
| --- | --- |
| List | #1F1F1F, radius 8, padding 4, column |
| File row | height 28, padding 0 8, gap 8 |
| Name | basename, 13/18 #FFFFFFCC, grows, no wrap |
| « +6 » / « −11 » | 28 px wide each, right-aligned, 12/16, #7FD39A / #FF8A80; a 0 leaves its 28 px column empty |
| Rule « Filet » | 1 px, #FFFFFF0F |
| « Voir les changements » | height 32, padding 0 8, gap 6; 13/16 500 #BFBFBF, grows; chevron 11 px at 0.45, rotate 270° |
| Height | 237 = 7 × 28 + 1 + 32 + 8 |

Files on the board: tokens.css +6, Form.module.css +14 −11, Field.tsx +5 −4, Checkout.tsx +3 −3, Address.module.css +8 −6,
Button.module.css +4 −3, breakpoints.css +8 −4 (total +48 −31).

## Not drawn on the board (built from the closest existing behaviour, provisional)

- the lists of files read, commands and searches (rows of the modified list: 28 px, 13/18 #FFFFFFCC; the words the thread used);
- the chips' hover bubble (the context gauge's: canvas, 1 px #FFFFFF1A, radius 8, 6/8, 12/16 #FFFFFF99), above the chip,
  also on keyboard focus;
- « N étapes plus tôt » unfolded (every older row, same style; chevron back to 0°);
- hover of the chips (#292929), of the rows and of « Voir les changements » (#FFFFFF0F), of « plus tôt » (#FFFFFFCC);
- a thought (« Réfléchit… » ring / « A réfléchi 6 s » check), a step waiting for agreement (clock, #A6A6A6), a failed step
  (red ×, « (échec) »), a refused step (not shown, not counted);
- an error or a stopped turn (the thread goes as for a finished turn; the existing error card and « Arrêté. » line stay);
- a very long file name or step (cut with « … »), a long announcement (wraps, whole), more chips than fit (they wrap);
- one modified file (its short diff under the row, as the old bar did), 0 modified files (no « modifiés » chip);
- after « Tout annuler » (the chip reads « Modifications annulées », no list), a conflict (the existing red line under the row);
- « Tout annuler » itself: no longer next to the bar; it stays in the « Changements » view's header;
- steps of other kinds (pages fetched, moves, MCP tools…): rows of the live thread, no chip after the turn.
