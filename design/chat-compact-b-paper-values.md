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

## Round 2 — the 11 cases Designer drew (artboards « Proposition — Chat compact · B · cas 1a » to « … cas 11 »)

Read with get_tree_summary / get_jsx / get_computed_styles / get_node_info on 14 Dec 2026. Paper exports of the turn zones:
`design/chat-compact-b-evidence/paper/cas/*.png`.

| Case | Values |
| --- | --- |
| 1a files read | rows of the modified list (28 px, padding 8, gap 8); name 13/18 #FFFFFFCC (no shrink), folder 12/16 #FFFFFF66 cut at the end; no right column, no hover; annotations under a rule: one 32 px row « N annotations » 13/18 #FFFFFF99 + « sur <page> » 12/16 #FFFFFF66; not in the count; bubble « 6 fichiers lus · 2 annotations », only annotations: chip « 2 », « 2 annotations lues » |
| 1b commands | command JetBrains Mono 11/16 #FFFFFFCC, ligatures off, cut at the end; 40 px state column right-aligned: check 12 px at 0.5 or « échec » Inter 12/16 #FF8A80; chip « 2 · 1 échec » (« · » #FFFFFF66 400, « 1 échec » #FF8A80); bubble « 2 commandes · 1 échec »; a refused command is not listed |
| 1c searches | text JetBrains Mono 11/16 #FFFFFFCC, « dans <folder> » 12/16 #FFFFFF66 (cut first), count 12/16 #FFFFFF80 in a 72 px right column (« aucun », « 4 résultats », « 9 fichiers ») |
| 2 bubble | Browser's tooltip C5: #171717, 28 px, padding 8, radius 6, 14/20 #FFFFFFE6, border 1 px #FFFFFF14, no shadow; 4 px under the chip, centred; above when no room; 8 px from the sides; 600 ms hover, at once on keyboard focus; fade 120 ms; goes on leave / blur / click / Échap; none on « modifiés » nor on an open chip; chip focus: inner ring 1 px #FFFFFF80 |
| 3 unfolded | same rows; chevron 0°; rows appear at once (150 ms fade, no slide); the clicked line stays under the pointer; stays unfolded while working; the thread still goes at the end |
| 4 hovers | chip #1F1F1F → #292929, open #333333 → #3E3E3E; clickable list rows: veil #FFFFFF0F radius 4, name white; « Voir les changements »: veil, #BFBFBF → #FFFFFF, chevron 0.45 → 0.8; « N étapes plus tôt »: no background, #FFFFFF66 → #FFFFFFCC, chevron 0.8; 80 ms in, 120 ms out |
| 5 step states | thought: ring / « Réfléchit… » #FFFFFFCC, done: check / « A réfléchi 6 s » #FFFFFF80, never counted; waiting: still clock + words #A6A6A6 with the card's +/−, « Attend votre accord… » 14/16 500 #A6A6A6 in the place of « Travaille… » (no shimmer, no timer); failed: × #FF7B6E, words #FFFFFF80, « (échec) » #FF7B6E; refused: « interdit » at 0.4, « Modification refusée · Checkout.tsx » #FFFFFF66 (« Commande refusée · npm run deploy »), counted in the thread, never in a chip; commands chip counts a failure only while the command's last run failed |
| 6 stopped / error | the thread goes, last words and chips stay; « Arrêté. Checkout.tsx n'a pas été modifié. » 13/18 #FFFFFF80 last, under the chips; the error card (#FF7B6E14, border #FF7B6E59, radius 12, padding 12) last, its message ends « Les 3 fichiers déjà modifiés sont gardés. » |
| 7 long texts | a file name cut in the middle (start + extension, +/− never cut); a search / command / tool cut at the end, whole in the bubble; an announcement 3 lines at most; two files of the same name keep their folder « index.tsx  forms/ » (#FFFFFF66); a cut row's bubble shows the whole path; chips wrap (4 px), never shrink; « +1 248 » with a non-breaking space |
| 8 one / no file | one file: a preview under its row, 2 px above / 4 px under, #0E0E0E radius 4, JetBrains Mono 12/18, « ligne 42 · .pay { » #FFFFFF66, removed #FFB3AB on #FF7B6E1A, added #A6E3B8 on #6FD0871A, padding 0 10, 186 px max (scrolls); no file: no « modifiés » chip, the others write « 4 fichiers lus », « 1 commande », « 2 recherches » when they hold on one row, else icons and numbers |
| 9 undo / conflict | « Modifications annulées »: undo icon at 0.5, 12/16 500 #FFFFFF80, no list, no hover, no click; conflict: 12/16 #FF7B6E, no background, 4 px under the chips, read at once |
| 10 pages, moves, tools | option B: one chip per type, only when there are some — globe (pages web), plugs-connected (outils externes); a page row: title + domain #FFFFFF66, arrow-square-out 11 px at 0.45, opens a new tab; a tool row: name · server; a move is one of the modified files: « Address.tsx  address/ → forms/ » (#FFFFFF66) + tag « déplacé » (#FFFFFF14, radius 4, 16 px, 10/12 500 #FFFFFFB3), +/− empty; thread: « A consulté developer.mozilla.org », « A déplacé Address.tsx vers forms/ », a finished tool « A utilisé Capturer la page » |
| 11 text without action | under the thread 14/20 #FFFFFFE6 as an answer; becomes an announcement row (dot, 13/18 #FFFFFFB3) when an action starts |

Differences between artboards, and which one the code follows: case 5's « commands » list draws « A lancé npm test (échec) »
(the thread's words) where case 1b (the list's own board) draws the command in mono with a state column — case 1b
followed. Case 7 draws the path bubble in the gauge's style (12/16 #FFFFFF99, padding 6/8, radius 8, shadow) where case
2 (the bubble's own board) gives Browser's C5 — case 2 followed, the path on two lines (folder, then name). Case 7's
hovered row has radius 6, case 4 (the hovers' board) radius 4 — case 4 followed.

Missing from the protocol (nothing invented, the place stays empty): a search's number of results (case 1c), a web
page's title (case 10: the address is shown instead), the page an annotation was read on (case 1a: the site's address is
shown, without its path). Wired from what the agent sends (contract B 1.11 `args`): a command line, a text and folder
searched, a page's address; a move from the change snapshots (`from` / `to`).

## Still not drawn (round 1 list, updated after the 11 cases)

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
