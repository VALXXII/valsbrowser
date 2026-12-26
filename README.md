# Browser - Windows natif

Navigateur pour Windows, écrit en C++ (Win32, Direct2D) sur WebView2. Code sous licence MIT. Projet indépendant : les marques, logos et sites tiers qui y apparaissent ne servent que d'exemples, sans affiliation ni approbation de leur part. Voir [Licence, marques et contenus tiers](#licence-marques-et-contenus-tiers).

Auteur et mainteneur : Valentin Salvador (GitHub VALXXII)

Author and maintainer: Valentin Salvador (GitHub VALXXII)

## Télécharger (Windows 10/11 x64)

Dernière version publique : https://github.com/VALXXII/browser-releases/releases/latest — télécharger **`browser-<version>-win-x64-setup.exe`** et l'ouvrir : installation pour votre compte Windows dans `%LOCALAPPDATA%\browser`, sans droits administrateur, raccourci dans le menu Démarrer (Bureau en option), ouverture à la fin (case à cocher). Le même fichier met à jour ou répare une installation existante sans toucher aux données ; désinstallation depuis Paramètres > Applications (données conservées sauf case cochée). Le navigateur se met ensuite à jour tout seul. Browser est déclaré à Windows comme navigateur web (pour votre compte seulement) : il apparaît dans Paramètres > Applications > Applications par défaut, et Réglages › « Navigateur par défaut » ouvre cette page ; liens et fichiers donnés à `browser.exe` s'ouvrent dans un nouvel onglet de la fenêtre déjà ouverte. WebView2 requis (proposé au premier démarrage s'il manque). Conception, contrat et vérifications : [design/windows-setup-plan.md](design/windows-setup-plan.md), [design/windows-setup-report.md](design/windows-setup-report.md).

Version portable (sans installation) : `browser-<version>-win-x64.zip` — clic droit > **Extraire tout…**, lancer **browser.exe** en gardant tout le dossier ; profil dans ce dossier ; une mise à jour installée passe ensuite dans `%LOCALAPPDATA%\browser` et y copie le profil une fois. Les fichiers `.lsrupd` et `update-manifest` servent seulement aux mises à jour automatiques. Construction et vérifications du ZIP : [design/public-download-report.md](design/public-download-report.md).

Page de téléchargement : https://valsbrowser.com (site statique, sans build). Le bouton pointe vers le dernier installateur via l'API GitHub, avec repli sur la page « latest » ; fenêtre interactive reproduite depuis Paper. Les sources du site (dossier `web/landing`, valeurs de design dans son `DESIGN-VALUES.md`, tests dans `tests/landing`) restent dans le dépôt privé et ne font pas partie de la copie publique du code. Le dossier est autonome (polices comprises) : il est hébergé sur Vercel avec `web/landing` comme dossier racine, et une modification limitée à `web/` ou `tests/landing/` ne publie pas de nouvelle version du navigateur.

## Preview « Éléments & popups » (sandbox des composants)

Build portable : `build/design-elements-preview/browser.exe` (ZIP `build/browser-design-elements-preview.zip`). Profil, session et journal restent dans ce dossier ; aucune mise à jour automatique, jamais de renvoi vers la version installée (`build.py --preview`). Ouvrir la sandbox : `Ouvrir la sandbox.cmd`, `browser.exe --debug-sandbox`, `browser://debug` dans la barre d'adresse ou Ctrl+Maj+F12.

Composants des maquettes Paper p-D-0 (A1–A9, B01–B09, C0–C9) : modales natives pour alert/confirm/prompt/beforeunload, effacer les données, fermer la fenêtre, À propos, navigation privée ; popovers d'autorisation, authentification HTTP, application externe ; Ctrl+F natif ; pages d'erreur réseau ; plein écran (F11, Échap) ; toasts ; info-bulles et panneau Ctrl+/. Aucune popup de l'app ne porte d'ombre portée. Inventaire réel / démonstration / natif conservé : [design/missing-elements-mapping.md](design/missing-elements-mapping.md). Tests : `test-elements-integration.ps1`, `test-sandbox.ps1`, `test-popups.ps1`.

## Preview favoris

Build portable : `build/bookmarks-preview/browser.exe`. Le profil, les réglages et les favoris de cette preview restent dans ce dossier, séparés du navigateur installé. Le ZIP `build/browser-bookmarks-preview.zip` contient le programme, ses ressources et les instructions ; extraire le dossier entier avant de lancer `browser.exe`.

Ctrl+D ou l'étoile enregistrent la page et ouvrent le popover de modification. Ctrl+Maj+B affiche/masque la barre ; Ctrl+Maj+O ouvre le tiroir Favoris avec recherche. Les dossiers, sous-dossiers, déplacements, duplication et suppressions se gèrent aussi au clic droit. Ctrl+Z ou le toast annulent la dernière opération. La barre se réordonne par glisser ou Ctrl+Maj+Gauche/Droite ; Alt+Haut/Bas réordonne les lignes du tiroir.

Les adresses invalides restent rouges jusqu'à correction ; le curseur utilise l'accent centralisé. Le futur choix de couleur dispose déjà du réglage persistant `accent=#RRGGBB` (pas encore de sélecteur dans les réglages). La visibilité persistante utilise `bookmarks-bar=auto|always|never`.

Vérifications : `test-bookmarks.ps1`, `test-bookmarks-ui.ps1`, `test.ps1`, `test-ui.ps1`, `test-design-system.ps1`, `test-accessibility.ps1`. Captures natives dans `build/bookmarks-ui-qa` ; compte rendu dans `design/bookmarks-preview-validation.md`.

Version int?gr?e sur `main`, issue de `feat/design-system-polish`. La branche historique `master` est conserv?e.

## Version Lottie + polish

La recherche Windows **browser** utilise d?sormais **`build/v2/browser-display-paced.exe`**, avec le profil existant `build/v2/profile`. Fermer puis rouvrir le navigateur pour charger cette version. Le paquet autonome **`build/display-pacing/browser.exe`** est ?galement disponible ; son profil serait distinct dans `build/lottie-alignment/profile`. Les deux dossiers contiennent la DLL officielle, les fontes, les ic?nes, les animations et les licences.

- Onglets : gap visible de 6 DIP, comme les boutons ; largeur 128, pas 134.
- Croix d'onglet : cible 24 x 24, inset egal de 4 DIP, glyphe Phosphor Bold 16.
- Focus : bordure blanche de 1 DIP ; opacite 10 % apres un clic souris (choix utilisateur), 50 % en navigation clavier (Tab, fleches, raccourcis) pour un contraste >= 3:1.
- Fleur vectorielle 16 DIP ? 32 % d?opacit?, centr?e en (22,22), align?e sur le bouton pr?c?dent et le favicon. Le premier onglet commence ? x44 (un écart de 6 DIP après Précédent ; Suivant est à x45 depuis la paire Paper). La fleur ouvre toujours la liste des onglets.
- Actualiser et copier : vraies animations Lottie vectorielles, moteur natif ThorVG 1.1.3 statique. Aucun moteur JavaScript ni WebView d'interface ajoute.
- Copier : morph lien ? coche en 300 ms apr?s r?ussite du presse-papiers, maintien 1500 ms, retour en 300 ms. Actualiser : un seul tour antihoraire en 500 ms, sans modification de la longueur du trac?, sans boucle ni red?marrage pendant le tour. La dur?e du chargement ne change pas cette animation.
- Actualiser ↔ Arrêter : après le tour d'Actualiser, si l'onglet charge toujours, la flèche continue d'un quart de tour antihoraire en s'effaçant pendant que la croix entre en tournant dans le même sens (240 ms) ; à la fin réelle du chargement (terminé, échoué ou arrêté), la croix redevient Actualiser par le chemin inverse. Un chargement fini pendant le tour n'affiche jamais la croix ; une navigation qui ne vient pas d'Actualiser (lien, adresse) passe directement à la croix. Aucun délai simulé, aucune image au repos ; mouvement réduit : simple échange immédiat. Détails : [design/nav-motion.md](design/nav-motion.md).
- Précédent / Suivant (Paper, « Bouton avant arrière retouché ») : un seul segment, coins extérieurs 6 / intérieurs 3, filet 1 × 10 blanc 10 % entre les deux moitiés (3 DIP de chaque côté). Puis, à 6 DIP, un bouton Actualiser autonome 32 × 32 (#FFFFFF14, rayon 6) ; le champ d'adresse commence à x121 et ne contient plus que Copier et l'étoile (l'ancien Actualiser du champ a été retiré). Ce bouton est l'unique Actualiser / Arrêter de l'onglet ou du panneau actif (Ctrl+R, F5).
- Labo d'animation (revue uniquement) : `browser.exe --motion-lab` ouvre une fenêtre native de réglages par icône (Précédent, Suivant, Actualiser / Arrêter, Copier, Téléchargements) avec « Rejouer » sans effet de bord, Réinitialiser / Enregistrer (`motion-tuning.ini` à côté de l'exécutable, jamais dans le profil) / Recharger / Exporter ; Ctrl+Alt+Maj+M l'affiche ou la masque. Sans ce drapeau, rien ne change. Détails : [design/nav-motion.md](design/nav-motion.md). Après un retour ou une avance réussis, la flèche glisse d'environ 3 DIP dans sa direction puis revient sur un ressort critique (réponse 0,4 s), interruptible et sans blocage de saisie.
- Viewport web (Paper « Lisière — prototype actuel V3 ») : contour de 2 DIP couleur canevas à gauche, à droite et en bas, collé sous le chrome (81 DIP, 121 avec la barre de favoris) ; coins inférieurs de 8 DIP concentriques au coin de fenêtre de 10 DIP, carrés en fenêtre agrandie. Vaut pour la page seule et pour les panneaux extérieurs de la vue partagée. Coins anticrénelés par les masques d'angle superposés aux pages (fenêtres enfants en couches), sans toucher au DOM des sites ; la fenêtre garde l'arrondi natif de DWM. (Le prototype en hébergement visuel DirectComposition, `viewport-composition.h`, reste dans le dépôt mais n'est pas branché : la vue partagée, ses rails, poignées, aperçus de redimensionnement et cibles de dépôt reposent sur des pages fenêtrées.)
- Scrollbar minimale (Paper « Browser Design » V3, A défilement / B repos / C survol-glisser) : poignée overlay seule dessinée par l'hôte au-dessus de chaque page affichée (vue partagée comprise), sans piste ni flèches. Bord droit à 2 DIP, 6 DIP rayon 3 #171717 à 56 % + anneau extérieur blanc 1 DIP à 16 % ; survol/glisser 8 DIP rayon 4, 80 % / 24 %, élargie vers la gauche. Longueur et position calculées depuis les vraies métriques de défilement de la page ; insets ≥ 4 DIP, coins de 8 DIP préservés. Apparition 100 ms ease-out, maintien 800 ms, disparition 200 ms ease-out, largeur 120 ms ; mouvement réduit : largeur sans animation, fondus conservés. WebView2 n'offre que ScrollBarStyle DEFAULT/FLUENT_OVERLAY : un script de document (document principal seulement) masque uniquement la scrollbar racine (`:root{scrollbar-width:none!important}` via feuille adoptée), transmet les métriques et signale le pointeur près du bord (révélation) ; zones imbriquées et iframes gardent leurs scrollbars natives. La poignée est une petite fenêtre enfant en couches (comme les poignées de la vue partagée) : survol et glisser déplacent la page.
- Mode mouvement reduit : repli statique/fondu ; aucun timer d'animation permanent au repos.

## Compiler et verifier

Preparation initiale des outils locaux : `setup.ps1` (w64devkit et SDK WebView2). Puis :

```powershell
python build-lottie.py
.\build.ps1 -OutputDirectory build\lottie-alignment
python test-lottie.py
```

ThorVG et ses outils de build sont telecharges depuis leurs sources officielles, versions et SHA-256 figes. Aucun installateur systeme, changement du PATH global ou politique Windows. Si la politique locale interdit les scripts PowerShell, le build isole fourni est deja pret ; les scripts Python de tests invoquent directement le compilateur local.

Le moteur configure charge les animations locales autonomes du projet (shapes/paths) ; expressions et ressources externes image/font ne sont pas actives. Les deux assets sont certifies ici, sans promesse de compatibilite avec tous les effets Lottie.

## Agents de cet ordinateur (Claude Code, Codex) dans les builds de développement

Seule la version publique (`build.py --channel release`) cherche et lance Claude Code / Codex installés sur l'ordinateur. Un build de développement ou de preview (canal `dev`, `--preview`, builds des tests) ne les cherche pas, ne leur demande rien et n'installe rien : le chat et « Ton agent » affichent « Pas installé », et le journal le dit une fois (`AGENTS real agents off in this build (not the public release): …`). Pour essayer un tel build avec vos agents, lancez-le avec l'accord explicite `BROWSER_CHAT_REAL_AGENT=1` :

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\dev\launch-with-real-agents.ps1 <dossier du build ou browser.exe>
# -CreateShortcut : crée en plus « Browser (mes agents) » sur le Bureau, qui relance ce build avec vos agents
```

Seul l'environnement du processus compte (ni une page web, ni un fichier du profil ne peuvent l'activer) ; les fenêtres de ce build déjà ouvertes sans l'accord le restent (et une adresse passée au lancement leur serait confiée) : fermez-les d'abord. Les tests n'utilisent jamais cet accord : ils gardent `BROWSER_ANNOTATIONS_TEST=1` et le faux agent (`tests/agent-guard/agent_guard.py`). Règle : `src/real-agents.h`.

## Validation et limites

Compilation isolee et cinq fixtures natives reussies : rendu de vrais frames JSON, alpha, DPI, cache borne, lifecycle, arret au repos, declenchement de copie apres succes, geometrie et regressions UI/favicon. Aucun lancement du navigateur ou chargement WebView2 durant ces verifications. Voir [validation finale](design/release-validation.md), [rapport natif initial](design/lottie-integration-validation.md) et [contrat des assets](design/lottie-spec.md).

L'ancien echec `Smoke download dialog did not open : 0x80004005` disparait avec le panneau natif ci-dessous : `test.ps1` passe de bout en bout (dont un vrai telechargement hors ligne). Le pacing du timer et la navigation complete restent a verifier.

## Paper

[Design system](https://app.paper.design/file/01M6Q7YT14ZKMGET54ASPNGQEC/p-2-0) : synchronisé le 9 novembre 2026 avec `main` 58b782e / 0.3.113 (tokens, focus, onglets et fleur, étapes Lottie copier/actualiser, toasts opaques, accent et curseur). Le fichier a été rangé : une référence par composant ou flow, pistes abandonnées supprimées. Inventaire : [design/paper-sync-pending.md](design/paper-sync-pending.md).

[Vue partagée — flow](https://app.paper.design/file/01M6Q7YT14ZKMGET54ASPNGQEC/p-3-0) : flow validé de la split view. Décisions, implémentation et preuves : [design/split-view.md](design/split-view.md).

## Progression dans la barre URL

Fill blanc additionnel ?8%, sur toute la hauteur de la barre. Progression indicative par ?tapes de navigation, arriv?e ? pleine largeur puis fondu. Aucun timer pendant l?attente r?seau ou au repos. Voir [d?tails et validation](design/url-loading.md). Les six fixtures natives passent ; navigation r?elle non test?e sous le maintien de l?arr?t WebView2.

## Cadencement final valide

La preview native a ete approuvee. Le build installe utilise le compositor clock a la demande, avec cache de texte et invalidation limitee a la barre URL quand elle seule bouge. Zero reveil de frame au repos/minimise dans les tests. Cadence verifiee dans le harness natif a120Hz;240Hz et navigation WebView2 non mesures. Les anciennes estimations CPU sont retirees. Details: [display-pacing.md](design/display-pacing.md). Le raccourci browser ouvre build/v2/browser-display-paced.exe avec le profil existant.

## Son des sites (volume par site)

Dès qu'un site émet un son, un bouton apparaît à gauche de l'Historique. Musique ou vidéo (élément long ou en direct, titre Media Session, ou 5 s de son continu) : les deux barres du haut-parleur bougent (Lottie). Sons courts (clics, notifications) : icône statique atténuée, jamais animée, qui reste disponible ensuite. Le panneau liste les sites (titre, artiste, pochette) avec un curseur de volume propre à chaque site, indépendant du curseur du site (gain appliqué dans la page : éléments audio/vidéo et Web Audio, cadres compris ; 0–100 %, mémorisé dans `site-volumes`). Clavier, lecteurs d'écran (curseur UIA), mouvement réduit. Détails et limites : [design/audio-mixer.md](design/audio-mixer.md). Tests : `test-audio.ps1` (`-Live` : vrai WebView2).

## Restauration des onglets

Ctrl+Maj+T rouvre le dernier onglet fermé à sa position initiale (25 entrées, hors accueil). L’action figure aussi dans le menu principal et le menu contextuel des onglets.

À la fermeture de la fenêtre, les URL, les onglets vides et l’index actif sont sauvegardés dans `session`, à côté de `profile/`, puis restaurés au lancement. Un fichier absent ou invalide ouvre un nouvel onglet. Le smoke test utilise une session vierge sans toucher à ce fichier. `tests/session_test.cpp` couvre le format et les fichiers invalides ; `test.ps1` l’exécute avant le smoke test.

## Lecteurs d'écran

La barre du haut est dessinée en Direct2D ; `src/accessibility.h` la décrit aux lecteurs d'écran (Narrateur, NVDA, JAWS) via UI Automation. Chaque contrôle a un nom parlé, son raccourci à part (AcceleratorKey) et son état :

- « Liste des onglets », puis la liste « Onglets » : un élément par onglet (titre, « sélectionné », « 2 sur 3 », « Chargement en cours »), avec son bouton « Fermer l'onglet … ». Les onglets masqués par le défilement restent listés et sélectionnables.
- « Nouvel onglet », « Réduire », « Agrandir » / « Restaurer », « Fermer la fenêtre ».
- Barre d'outils « Navigation » : « Précédent » et « Suivant » (désactivés sans historique), « Adresse ou recherche » (valeur = URL ; une fois ouverte, c'est l'EDIT natif, nommé pareil), « Actualiser » / « Arrêter le chargement », « Copier le lien », « Historique » (Ctrl+H), « Téléchargements », « Navigation privée », « Réglages ».
- Tab, flèches et F6 annoncent l'élément focalisé ; changer d'onglet annonce la sélection ; une copie réussie dit « Lien copié ». Les lecteurs peuvent aussi activer, sélectionner et fermer directement.

`uiautomationcore.dll` est chargé à l'exécution : aucune dépendance de lien en plus, et le navigateur démarre aussi sur les Windows sans notifications UIA (avant Windows 10 1709). Vérification : `test-accessibility.ps1` (vrai client UI Automation, également dans `run_all.py`) ; à la main, Narrateur (Ctrl+Win+Entrée) puis Tab dans la barre du haut, ou Accessibility Insights for Windows.

## WebView2 absent au démarrage

Le navigateur dépend de Microsoft Edge WebView2 Runtime (Evergreen, mis à jour par Microsoft). Au démarrage, il le détecte (`GetAvailableCoreWebView2BrowserVersionStringWithOptions`, mêmes options que l'environnement) avant de créer l'environnement. S'il manque, un dialogue natif (sans WebView2) l'explique et propose **Installer WebView2** (bootstrapper officiel téléchargé en HTTPS depuis Microsoft, signature Authenticode Microsoft vérifiée, `/silent /install` sans élévation), **Réessayer** et **Quitter** ; la session n'est restaurée qu'une fois l'environnement réellement créé. Une erreur de loader, de profil ou d'options n'ouvre jamais l'installation. Détails, sources et limites : [design/webview2-startup-recovery.md](design/webview2-startup-recovery.md). Tests : `python -I tests/webview2-runtime/run_tests.py` (aussi dans `run_all.py`).

## Historique des téléchargements

Le bouton Téléchargements ouvre un popover natif « Download history » sous la barre d'outils, d'après la frame Paper : 268 DIP de large, en-tête 24, lignes de 48 (tuile 32 avec l'icône Windows du fichier, nom 16 medium, détail 14). Une image (png, jpg, gif, webp, avif, bmp, ico, tiff, heic) montre sa vignette une fois téléchargée (décodée par son contenu hors du fil de l'interface, 64 Mo / 100 Mpx au plus, mise en cache), sinon le glyphe Jiggicons « image » ; un SVG montre le glyphe « vector-path » et n'est jamais rendu (`src/download-file-kind.h`, `src/download-thumbnails.h`). Le flyout WebView2 par défaut est remplacé (`DownloadStarting` marqué `Handled`) et le popover s'ouvre au début de chaque téléchargement.

- En cours : `↓ 50.4/200MB ⏱ 00:14` ; au survol, pause et annuler. En pause : reprendre / annuler. Terminé : `✓ In …/Downloads` ; au survol, afficher dans l'Explorateur (fichier sélectionné) et ouvrir. Échec, annulé ou fichier supprimé : statut explicite, réessayer si le moteur le permet, retirer de l'historique.
- Survol : le masque du nom puis les deux boutons glissent depuis la droite (24 / 12 DIP) en se défloutant (flou gaussien Direct2D, 4 → 0 DIP) et en fondu, décalés de 35 ms, 240 ms en cubic-bezier(.2,0,0,1) ; la sortie est groupée et plus courte (140 ms). Interruptible sans saut. Mouvement réduit : fondu 100 ms seul. Ouverture : contenu qui descend de 6 DIP en 180 ms. Images cadencées par le même compositor clock que la barre d'outils, aucun timer au repos (sauf le compte à rebours 1 s pendant un téléchargement visible).
- Clavier : Tab / flèches entre les boutons (la ligne focalisée se révèle), Entrée / Espace, Échap ferme et rend le focus à la page. Infobulles sur chaque bouton.
- Le popover montre les 4 derniers téléchargements et un lien « View all » (16 DIP sous la dernière ligne, hauteur 276).
- « View all » ouvre un drawer de 268 DIP ancré au bord droit, sous la barre d'outils jusqu'en bas de la fenêtre : tout l'historique groupé par Today / Yesterday / Last week / Last month / Last year (jours calendaires locaux). Chaque section se replie avec son chevron (aligné sur la croix) : les lignes se rangent sous l'en-tête en fondu, le chevron tourne de -90°, la suite remonte, 280 ms. Depuis « View all », le popover se transforme en drawer (morph 360 ms, cubic-bezier(.32,.72,0,1)) : son rectangle s'étire jusqu'au bord droit et au bas de la fenêtre pendant que la liste glisse d'un bloc depuis les lignes du popover, les en-têtes de section sortant de sous le titre et le reste apparaissant en fondu ; « View all » s'efface dans les premiers 30 %. Coût : aucune fenêtre redimensionnée ni transparente, une image Direct2D et une région GDI par image d'écran pendant 360 ms, rien au repos. La croix, Échap ou le bouton Téléchargements le font repartir vers la droite (220 ms) : la fenêtre se déplace sous une région qui épouse le coin arrondi de la fenêtre principale, sans repeindre. Un drawer ouvert autrement glisse depuis le bord droit (320 ms). Défilement molette lissé (160 ms), fondus de bord (16 DIP en haut, 128 DIP en bas) seulement quand du contenu dépasse. Mouvement réduit : tout est instantané.
- Les téléchargements terminés, échoués ou annulés (50 max) sont conservés dans `downloads`, à côté de `session`, avec leur date de début et le type MIME envoyé par le serveur (format 2, le type en dernier champ ; une ligne sans date, héritée de l'ancien format, prend la date de création de son fichier, sinon celle du fichier d'historique, puis est réenregistrée).

- Icône animée du bouton Téléchargements (Lottie natif ThorVG, `design/lottie/download-progress.py`) : au démarrage, le plateau se referme en anneau (233 ms) et la flèche y descend ; tant que des téléchargements sont actifs, la flèche fait un va-et-vient (1,3 s) pendant que l'anneau se remplit en #3E67FF selon la progression cumulée ; à la fin, une onde bleue (×4, flou, 600 ms, dessinée par-dessus les boutons voisins) part de l'anneau, puis tout revient au plateau (450 ms) au repos de la flèche. Annulation : retour sans onde. Quatre calques (tracé, remplissage, flèche, découpe) composés nativement ; le gris utilise l'encre des autres icônes. Seul le bouton est repeint, rien au repos ; mouvement réduit : anneau statique avec la progression.

Vérification : `test-downloads.ps1` (formatage, historique, timing du reveal, rendus PNG des états et des frames d'animation dans `build/downloads-qa` ; types de fichiers, vignettes et leurs replis, SVG jamais décodé : `tests/downloads/download_file_kinds_test.cpp`, sans fenêtre) et l'étape téléchargement du smoke `test.ps1`.

## Historique de navigation

Le bouton Historique de la barre d'outils (horloge Phosphor Bold « clock-counter-clockwise », juste à gauche de Téléchargements ; le champ d'adresse raccourcit de 30 DIP pour lui) ou Ctrl+H ouvre un drawer natif « History » ancré au bord droit sous la barre d'outils, sous son bouton et là où se rangent les drawers Téléchargements et Réglages (ouvrir l'un ferme les autres) : le jumeau du drawer des téléchargements (268 DIP, en-tête 24 avec la croix, sections Today / Yesterday / Last week / Last month / Last year repliables sur leur chevron, lignes de 48 DIP, fondus de bord au défilement, molette lissée). Les pages viennent de l'historique déjà tenu pour les suggestions d'adresse (`history`, à côté de `session`, 1 000 pages, une entrée par page datée de sa dernière visite) : rien de nouveau n'est stocké.

- Ligne : tuile 32 avec le favicon mémorisé du site (globe sinon, document pour un fichier local), titre de la page (ou son adresse lisible, ou le nom du fichier), détail `github.com · 14:05` (aujourd'hui et hier), `Nov 3` (cette année), `Nov 3, 2025` (avant).
- Clic : ouvre la page dans l'onglet actif et ferme le drawer. Au survol, le titre s'éclaire, le masque puis deux actions glissent depuis la droite en se défloutant (même révélation que les téléchargements) : « + » ouvre dans un nouvel onglet (aussi Ctrl+clic, clic milieu, Ctrl/Maj+Entrée), « × » retire la page de l'historique (et son favicon si le site n'a plus de page).
- Recherche : champ sous l'en-tête, focalisé à l'ouverture ; taper n'importe où filtre aussitôt (chaque mot dans le titre ou l'adresse, sans casse), bouton d'effacement, Entrée ouvre le premier résultat. États vides : « No history yet » / « No results for “…” ».
- Clavier : Tab / flèches haut-bas entre croix, recherche, sections et lignes ; droite / gauche atteignent les deux actions d'une ligne ; Entrée / Espace activent ; Suppr retire la ligne ; Échap efface d'abord la recherche, puis ferme et rend le focus à la page. Infobulles sur chaque bouton. Le bouton est nommé « Historique » (raccourci Ctrl+H) dans la barre « Navigation » pour UI Automation ; le Narrateur annonce l'ouverture (nombre de pages), l'élément focalisé, le nombre de résultats et les suppressions (notifications portées par ce bouton).
- Mouvement : glisse depuis le bord droit et repart par le même chemin (ressorts critiquement amortis des drawers, réponse 0,32 s à l'entrée, 0,24 s à la sortie), sans redimensionner ni repeindre pendant le glissement ; mouvement réduit : tout est instantané, révélations en fondu 100 ms. Aucun timer au repos (curseur de recherche fixe).

Vérification : `test-history.ps1` (filtrage, ordre, périodes, libellés de date, géométrie, persistance, rendus PNG des états dans `build/history-qa`) et l'étape historique du smoke `test.ps1` (ouverture depuis le bouton Historique, recherche, Échap, fermeture).

## Réglages

Le bouton Réglages (engrenage) ouvre un drawer natif de 332 DIP ancré au bord droit sous la barre d'outils, d'après la page Paper « Réglages v4 — implémenté » (`src/settings-panel.h`).

Organisation (page Paper « Réglages v4 — implémenté » ; champs, menus décrits et autorisations des sites sur la page « Réglages — états détaillés ») : une racine courte et une sous-vue par catégorie.
- Racine : champ « Rechercher un réglage », Moteur de recherche (sous-vue) et Page d'accueil, puis Onglets, Confidentialité, Téléchargements et Affichage et son, chacun avec une icône et le résumé de son état (« Restaurés », « Équilibré », nom du dossier, zoom). La version reste en pied de chaque vue.
- Sous-vues : Moteur de recherche (moteurs et suggestions), Onglets (Ouverture, Fermeture, Veille), Confidentialité (Protection, Formulaires, Données, dont « Effacer les données… » et Autorisations des sites), Téléchargements, Affichage et son (Pages, Son et vidéo). Elles s'empilent comme sur iOS (jusqu'à Confidentialité › Autorisations › site) ; Échap, Retour arrière ou le bouton Précédent de la souris reviennent, le focus retrouve la ligne d'origine.
- Recherche : les résultats suivent la frappe (titres puis mots-clés, sans tenir compte des accents) dans une carte posée 6 DIP sous le champ, la racine estompée à 32 % derrière ; la partie trouvée du titre est en blanc et le chemin s'affiche dessous (« Confidentialité › Protection »). Un interrupteur se bascule depuis le résultat ; les autres ouvrent leur sous-vue sur la ligne. Entrée ouvre le premier résultat, ↓ entre dans la liste, Échap efface ; F3 ou Ctrl+F placent le curseur (accent #3E67FF) dans le champ. Il fonctionne comme le drawer des téléchargements, sans morph : il glisse depuis le bord droit (ressort critique, 320 ms) et repart par le même chemin (220 ms), la fenêtre se déplaçant sous une région qui épouse le coin de la fenêtre principale. Les deux drawers partagent le bord droit : en ouvrir un ferme l'autre. Un clic hors du drawer, Échap, la croix ou l'engrenage le referment ; les dialogues qu'il ouvre (dossier, confirmation) le laissent ouvert.

- Moteur de recherche : DuckDuckGo (par défaut), Google, Brave Search, puis Bing, Ecosia et Qwant derrière « Voir plus… » (dépliage comme une section de téléchargements ; déplié d'office si le moteur choisi s'y trouve). La sélection est une plaque qui glisse vers la ligne choisie avec sa coche (ressort 260 ms). La barre d'adresse cherche avec ce moteur. Chaque moteur montre son favicon, embarqué dans `assets/engines` (aucune requête réseau), atténué tant qu'il n'est pas choisi.
- Démarrage : « Restaurer les onglets » (activé) ; désactivé, le navigateur démarre sur un onglet vide (la session reste enregistrée).
- Téléchargements : « Enregistrer dans » (sélecteur de dossier Windows ; vide = dossier Téléchargements du système, transmis au profil WebView2) et « Demander où enregistrer » (boîte Enregistrer sous pour chaque téléchargement ; Annuler annule le téléchargement sans ligne d'historique).
- Moteur personnalisé : « Personnalisé » (derrière « Voir plus… ») déplie un champ d'adresse sous sa ligne ; l'URL contient `%s` à la place de la recherche (`https://` ajouté s'il manque). Une adresse invalide reste dans le champ avec son message, sans être enregistrée. La saisie se fait dans un EDIT natif posé sur le champ (Entrée valide, Échap annule, le placeholder reste visible tant que le champ est vide).
- Démarrage : « Page d'accueil » (Vide, Sites fréquents : jusqu'à 8 tuiles des sites les plus visités, sans réseau ni script ; Page personnalisée : champ d'adresse comme ci-dessus).
- Onglets : « Nouveaux onglets » (à la fin ou à côté de l'onglet actif), « Confirmer la fermeture » (« Fermer N onglets ? » quand une fenêtre en a plusieurs), « Fermer avec le dernier onglet ».
- Moteur : « Suggestions de recherche » (désactivé, la liste sous la barre d'adresse ne s'ouvre plus ; la complétion en ligne reste).
- Bloqueur de publicités : uBlock Origin Lite (MV3, GPLv3, non modifié) installé comme extension WebView2 ; activable à chaud. Il est téléchargé à une version figée et vérifié (SHA-256) par `fetch-ublock-lite.py` au build, dans `assets/extensions/` (non versionné) ; licence et notice sont livrées avec le build (`third_party/ublock-lite/NOTICE.txt`).
- HTTPS uniquement : les navigations `http://` passent en `https://` (hôtes locaux et privés exclus) ; si c'est impossible, une page « Ce site n'est pas sécurisé » propose Revenir ou Continuer quand même (autorisé pour la session).
- Cookies tiers : bloqués via le flag Chromium `ForceThirdPartyCookieBlockingEnabled` (avec `ThirdPartyStoragePartitioning`), au prochain démarrage ; flag non documenté par Microsoft.
- Confidentialité : « Anti-pistage » (Désactivé, Basique, Équilibré par défaut, Strict ; prévention du pistage du profil WebView2), « Mots de passe » et « Saisie automatique » (lignes à description, appliquées à chaque onglet), « Effacer en quittant » (à la fermeture : mêmes données que « Effacer les données… », sans confirmation, au plus 3 s d'attente), « Autorisations des sites ».
- Autorisations des sites : sous-vue poussée depuis la droite (la vue d'origine recule de 30 % et s'assombrit ; Échap, Retour arrière ou le bouton Précédent de la souris reviennent). La liste des sites vient des autorisations du profil ; un site ouvre son détail, où chaque autorisation (caméra, micro, position, notifications, presse-papiers, autres) se règle sur Autoriser, Demander ou Bloquer. « Tout retirer » et « Retirer les autorisations » remettent les sites à « Demander ». Sans aucun site, la ligne est inerte et l'explique.
- Économiseur de mémoire : les onglets en arrière-plan demandent au moteur un usage mémoire réduit (`MemoryUsageTargetLevel`), l'onglet actif revient à la normale.
- Son et vidéo : « Lecture automatique » (Sans son par défaut, ou Autorisée ; argument du moteur, au prochain démarrage) et « Couper le son en arrière-plan » (seul l'onglet affiché joue du son).
- Les réglages appliqués au démarrage du moteur affichent « Au prochain démarrage. » tant qu'ils diffèrent de la session en cours.
- Performances : « Onglets en veille » (Jamais, après 30 min, 2 h par défaut, 6 h) : un onglet en arrière-plan depuis ce délai est suspendu (sauf s'il joue du son ou pendant un téléchargement), estompé dans la barre d'onglets et réveillé à la sélection.
- Affichage : « Zoom des pages » (80 à 150 %, appliqué à tous les onglets) et « Réduire les animations », qui s'ajoute à l'interrupteur « Effets d'animation » de Windows et s'applique immédiatement à toute l'interface.
- Pied : « Effacer les données… » (confirmation, puis historique, cookies, cache et données des sites du profil, onglets fermés et liste des téléchargements terminés ; les fichiers restent) et la version avec l'état des mises à jour ; le bouton lance une vérification, son icône tourne pendant la recherche.
- Les réglages à valeurs ouvrent le menu natif sous leur ligne, avec une description par choix ; les descriptions (panneau et menus) sont équilibrées sur leurs lignes, comme `text-wrap: balance`. Les menus entrent en 180 ms : fondu, glissement de 6 DIP depuis leur ancre et flou de 3 DIP qui se résorbe (instantané en mouvement réduit).
- Interrupteurs : la pastille glisse sur un ressort court (200 ms) et s'étire de 3 DIP pendant l'appui. Survol et appui teintent la ligne entière (seul fond : sur la ligne du dossier, l'icône s'éclaircit sans fond propre), focus clavier : Tab / flèches, Entrée / Espace. Défilement molette et fondus de bord quand la fenêtre est trop basse. Mouvement réduit : changements d'état instantanés, sans déplacement.
- Les réglages sont enregistrés dans `settings` (UTF-8, `clé=valeur`), à côté de `session` ; un fichier absent ou abîmé garde les valeurs par défaut. Le smoke test n'en lit ni n'en écrit aucun.

Vérification : `tests/settings_test.cpp` (format, valeurs par défaut, URL de recherche), lancé par `test.ps1`, et l'étape « settings drawer opened and closed » du smoke.

Imprimer : « Imprimer… » (Ctrl+P, aperçu d'impression du moteur) et « Enregistrer en PDF » (dans le dossier de téléchargements, ajouté à l'historique) sont dans le menu contextuel des onglets et des pages. Les menus du moteur sont en français (`--lang=fr`).

La croix de fermeture de la fenêtre se teinte au survol (#FA6A59 à 30 %, glyphe #FFD0C8 à 80 %), comme dans Paper.

Aperçu d'URL : au survol d'un lien, une bulle native (`src/status-bubble.h`) remplace la barre d'état du moteur, au coin bas gauche du panneau survolé uniquement (split view compris), d'après la frame Paper « Aperçu URL — contexte bas gauche » : 23 DIP, #171717, coin haut droit 8, Inter Display 14 blanc à 50 %, largeur ajustée au texte jusqu'à 393 DIP puis « … ». Transparente à la souris. Correspondance et preuves : [design/url-preview-paper.md](design/url-preview-paper.md) ; test : `test-status-bubble.ps1`.

## Mises à jour automatiques

Chaque merge poussé sur `main` du dépôt distant (privé) `VALXXII/browser` déclenche le workflow `.github/workflows/update-release.yml` : build Windows x64 avec les outils figés du projet, tests natifs, paquet `browser-<version>-win-x64.lsrupd` + `update-manifest-win-x64.txt`, puis publication dans le dépôt public de binaires `VALXXII/browser-releases`, seulement si tout a réussi et après activation (secret `UPDATES_RELEASE_TOKEN`, variable `UPDATES_PUBLISH_ENABLED=true`). Un merge local non poussé ne déclenche rien ; la première release automatique suppose ce workflow présent sur `main` distant. Une branche se vérifie avant son merge sur notre serveur de test, pas sur GitHub : `gh workflow run branch-check.yml -R VALXXII/browser --ref <branche>` (une fois par branche groupée, pas à chaque push ; détails dans [design/updates.md](design/updates.md)). Aucune release n'est publiée à ce jour.

Le navigateur vérifie une fois au démarrage (silencieux hors ligne ou sans release), propose « Download », progression réelle, « Cancel », puis « Restart and install » ; rien n'est installé sans ce clic. Vérification manuelle : menu principal ▸ « Rechercher des mises à jour ». Installation par utilisateur dans `%LOCALAPPDATA%\browser` (versions séparées, profil et session stables dans `data\`, copie unique depuis un build portable, jamais de déplacement ni de suppression de l'ancien profil).

Build et tests sans PowerShell :

```
python tools/release/build.py --out build/update-integration
python tests/update-integration/run_all.py --app build/update-integration
python tools/release/package.py --app build/update-integration --out build/update-integration-dist
```

Version : le numéro écrit dans `release-notes/notes.json` (`0.6.2`, puis `0.6.3`… : un pas par version publiée). Un build local montre `0.6.2-dev.<nombre de commits>` dans « À propos ». Détails : [design/updates.md](design/updates.md).

## Vue partagée (split view)

Glisser un onglet sous la barre d'adresse le soulève. Le bord le plus proche décide :
à gauche ou à droite pour placer les pages côte à côte, en haut ou en bas pour les
empiler. Sur une vue partagée, le centre d'un panneau remplace ce site et ses bords
insèrent un site de plus. Il n'y a pas de plafond : chaque site garde au moins 360 px
CSS de large (256 de haut empilé), convertis selon le zoom de page. Sans place, la
pastille « Pas de place pour un 4ᵉ site » refuse le dépôt ; l'aperçu, lui, ne porte que le nom court du site déplacé (« GitHub », pas le titre complet de la page). Quand la fenêtre rétrécit,
le site le moins récent se replie en rail de 32 DIP, sans fermeture ni rechargement.

- Les coins extérieurs du bas des pages sont arrondis à 6 DIP, comme la fenêtre, avec un
  vrai masquage natif.
- Le panneau actif porte l'adresse et les commandes. Un clic ou le focus dans une page
  l'active, jamais le survol. Son contour est neutre : discret après un clic (blanc 10 %),
  fort au clavier (blanc 50 %). L'accent #3E67FF reste réservé à l'aperçu de dépôt.
  F6 / Maj+F6 parcourent les panneaux puis la barre.
- Dans la barre, les onglets d'un groupe ont une bordure neutre, des coins extérieurs
  arrondis et intérieurs droits, un petit séparateur entre eux ; l'actif se lit à sa
  surface.
- Séparateurs : au repos, un gap neutre de 4 DIP. La poignée sombre (8 × 36) n'apparaît
  qu'au survol, au glisser ou au focus clavier (avec un anneau). La cible au pointeur
  reste de 16 DIP. Dès que le glisser démarre (3 DIP), le séparateur passe en accent et
  les deux pages voisines sont masquées par des surfaces #171717. Chacune porte au
  centre le favicon, le nom court et le domaine nu du site. Les pages réapparaissent une
  fois rendues à leur nouvelle taille. Glisser (aimants ⅓ ½ ⅔ à deux sites), double-clic
  pour répartir
  également, ou menu « Redimensionner les panneaux » au clavier (flèches, Tab, Entrée,
  Échap).
- Sans glisser, le menu d'onglet (clic droit, touche Menu, Maj+F10) nomme sa cible dans
  un en-tête : « Avec YouTube · affiché », ou « Avec la vue partagée · 3 sites ».
  Viennent ensuite « À droite / À gauche / Au-dessus / En dessous » (pour un groupe :
  « Ajouter au début / à la fin », « Insérer entre › » et « Remplacer un site › »), puis
  « Avec un autre site › » pour n'importe quel autre onglet ou groupe. Une action
  indisponible garde sa raison écrite. Sur un groupe : « Inverser les panneaux »,
  « Empiler les panneaux » ou « Placer côte à côte », « Quitter la vue partagée ».
- Échap ou Alt+Tab pendant un glisser restaurent l'ordre des onglets. Fermer un panneau
  passe la main à son voisin. Les groupes sont enregistrés dans la session (format 2).

Vérification : `test-split-view.ps1` pour le modèle et le comportement, et
`test-split-view.ps1 -Native` pour de vraies WebView2 sur des pages locales (sans
réseau), avec les captures dans `build/split-dev/split-qa`.

## Licence, marques et contenus tiers

- **Licence.** Le code de ce dépôt est publié sous licence MIT : [LICENSE](LICENSE).
- **Composants tiers.** Les bibliothèques, polices et icônes venues d'autres auteurs gardent leur propre licence (Apache-2.0 pour Gui et Paper Shaders, MIT pour ThorVG, RapidJSON et Phosphor, OFL pour les polices, GPL-3.0 pour uBlock Origin Lite, livré à part et non modifié). Liste et fichiers de licence : [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
- **Marques et contenus tiers.** Les noms, logos, icônes et captures d'écran de sites, de moteurs de recherche, d'assistants ou d'autres navigateurs ne sont utilisés qu'à titre d'exemple. **Ce projet n'est ni affilié à ces marques, ni soutenu ou approuvé par elles.** Ces éléments restent la propriété de leurs détenteurs et ne sont pas couverts par la licence MIT. Détails : [TRADEMARKS.md](TRADEMARKS.md).
- *Third-party names, logos, icons and screenshots are used only as examples. This project is not affiliated with, sponsored by or endorsed by any of these brands. See [TRADEMARKS.md](TRADEMARKS.md).*
- **Sécurité.** Pour signaler une faille, ne pas ouvrir d'issue publique : voir [SECURITY.md](SECURITY.md).
- **Copie publique.** Le développement se fait dans un dépôt privé. Le dépôt public `VALXXII/valsbrowser` en est une copie, synchronisée depuis le dépôt privé. Son historique est réécrit : les chemins personnels sont anonymisés, et le site web, ses tests et les captures de preuve volumineuses (`design/*-evidence`, `design/e2e-runs`) en sont retirés. Les identifiants de commit diffèrent donc de ceux cités dans les rapports de `design/`, mais le nombre de commits, et donc le numéro de version, reste identique.
