# Mode annotation — lot 5 : vrais agents, fil de diagnostic, Narrateur (24 novembre 2026)

Branche `VALXXII/annotation-lot5`. Plan général : `design/annotation-plan-2026-11-24.md` (§3, lignes O9, O11, O7 ; décision 4).
Le retrait de « Traiter ensemble » (O7) est fait par le lot R, pas ici.

## En bref

- Les essais réels avec Claude Code et Codex se lancent **à la main**, avec le script décrit ci-dessous. Leur compte rendu
  reste sur le PC du propriétaire, dans `build/` : il n'entre **jamais** dans le dépôt (décision du propriétaire, 19 décembre).
- Le fil de diagnostic ne tourne plus dans le navigateur publié (O11). Le coût mesuré est trop petit pour se voir.
- Lecteur d'écran : tout passe, avec et sans le vrai Narrateur. Deux défauts de la page restent à retirer (corrigés par le lot R).

## Les essais réels (O9)

Un essai avec Claude Code, un avec Codex. Chacun envoie **une seule demande**, la même :

> Dans styles/checkout.css, ajoute « margin-left: auto; » dans la règle .btn-primary pour aligner ce bouton à droite.
> Ne change rien d'autre et ne lance aucune commande. Réponds en une phrase.

**Résultat attendu** : dans la copie de test, une ligne ajoutée dans un fichier (`styles/checkout.css`, règle du bouton
« Payer »). À l'écran, le bouton « Payer » passe à droite.

**Où ça se passe**

- Une **copie de test** du petit site d'essai, créée pour l'occasion dans le dossier temporaire de Windows
  (`%TEMP%\browser-agent-trial\<agent>\site`), hors du projet du navigateur. Elle peut être supprimée après.
- Une **copie du navigateur** avec un profil tout neuf. Jamais le navigateur installé, jamais votre profil.
- Vos comptes Claude et Codex, tels qu'ils sont déjà connectés sur ce PC. Rien n'est modifié dans leur configuration.

**Ce que le script vérifie, dans l'ordre**

1. Avant de commencer : une empreinte de vos configurations Claude et Codex (voir plus bas).
2. Le chat a bien choisi la copie de test comme dossier, et le bon agent. **Sinon rien n'est envoyé.**
3. Un vrai clic sur « Payer » ouvre la bulle ; la demande est envoyée une fois.
4. L'agent demande l'autorisation avant d'écrire ; rien n'est écrit avant « Autoriser ».
5. Le script n'accepte que deux choses : la modification de `checkout.css`, ou une simple lecture dans la copie.
   Toute autre demande est refusée et l'essai est marqué en échec.
6. À la fin : un seul fichier a changé, et le changement est exactement celui attendu.
7. Le bouton est à droite dans la page.
8. « Tout annuler » remet le fichier comme avant.
9. Tout est fermé, rien ne reste en route. Nouvelle empreinte : aucune configuration n'a changé.

Le script note aussi, pour répondre à la question du plan (« l'agent prend-il et termine-t-il l'annotation ? »), quels
outils d'annotation l'agent a appelés de lui-même.

**Comment on prouve que rien d'autre n'a changé**

- Les fichiers de réglages (réglages, consignes, commandes, compétences, liste des serveurs) doivent être **identiques à
  l'octet près** avant et après.
- Deux fichiers que Claude et Codex réécrivent à chaque utilisation sont comparés **par leur sens** : serveurs connectés,
  autorisations et confiance de chaque projet. Seule une ligne concernant la copie de test est tolérée, et elle est signalée.
- Le reste (historique, sessions, jetons renouvelés) est seulement **compté** : un outil qui tourne y écrit forcément.
- Seules des empreintes et des noms sont gardés, jamais le contenu de vos fichiers.

**Où va le compte rendu**

- Le script écrit son rapport et son compte rendu sous `build/chat-qa/real-trials/<agent>/` (dossier ignoré par git).
- Ils ne sont **jamais** ajoutés au dépôt : `tests/chat/real-trials/` est dans `.gitignore`. Le dépôt est publié.
- Les gardes du script, elles, sont testées sans agent ni fenêtre (`tests/chat/real_trial_guard_test.py`, suite
  `real-trial-guard` du test général, ligne O9-gardes-des-essais).

**Deux précautions découvertes en préparant**

- Lancé depuis un terminal d'agent, le navigateur aurait transmis au vrai Claude Code les réglages de cet agent (un autre
  profil Claude). Le script démarre donc le navigateur avec **votre** environnement, comme le navigateur publié.
- Une seule demande réelle par agent : le script retient l'envoi et refuse d'en faire un second sans accord explicite.

## Le fil de diagnostic (O11)

Depuis la version 0.3.630, tant qu'une bulle était ouverte, un petit programme interne envoyait un signal toutes les
10 millisecondes. Il ne servait qu'aux tests. Il ne démarre plus que pendant les tests. Vérifié par un contrôle sans
fenêtre (11 points). La mesure du processeur au repos, avec et sans ce fil, est faite en vraie fenêtre
(`tests/chat/chat_qa_idle_bubble.py`).

## Le lecteur d'écran (Narrateur)

Le contrôle sans fenêtre lit ce que le navigateur donne réellement au Narrateur, dans 13 états de la bulle et 5 du panneau.
Tout ce qui arrive sans action de l'utilisateur est bien annoncé : la phrase de l'agent, l'étape en cours, la demande
d'autorisation (tout de suite), la fin du travail, une erreur (tout de suite). Chaque bouton a un nom, la touche Tab
passe partout et ne reste jamais bloquée.

**Deux défauts trouvés**, à corriger dans la page du chat après la fusion du lot R (il réécrit ce fichier) :

1. L'infobulle du bouton « Envoyer », invisible au repos, est quand même lue à la fin de la bulle.
2. Des boutons sont annoncés « élément de liste » au lieu de « bouton » (suggestions du panneau vide, liste des fichiers
   modifiés). L'utilisateur n'entend pas qu'il peut appuyer.

## Ce qui demande un créneau (vraie fenêtre)

| Ordre | Commande | Compte utilisé |
|---|---|---|
| 1 | `python tests/chat/chat_qa_real_agents.py --agent claude --rehearsal` | non (faux agent) |
| 2 | `python tests/chat/chat_qa_real_agents.py --agent codex --rehearsal` | non (faux agent) |
| 3 | `python tests/chat/chat_qa_idle_bubble.py` | non |
| 4 | `python tests/chat/chat_qa_narrator.py` | non |
| 5 | `python tests/chat/chat_qa_narrator.py --with-narrator` | non — **le Narrateur parle à voix haute environ 1 minute** |
| 6 | `python tests/chat/chat_qa_real_agents.py --agent claude --real` | **oui, Claude : une demande, lancée à la main** |
| 7 | `python tests/chat/chat_qa_real_agents.py --agent codex --real` | **oui, Codex : une demande, lancée à la main** |

Les essais 6 et 7 ne sont lancés que si leur répétition (1 et 2) est verte, et seulement par le propriétaire.
Les suites 3 et 4 sont dans la liste du test général (partie nuit). La ligne O9 du tableau de couverture reste une
lacune prévue : un essai réel n'est pas un test automatique, et son compte rendu ne va pas dans le dépôt.

## Narrateur en vraie fenêtre

- Tout passe avec le vrai Narrateur en marche : focus sur la saisie à l'ouverture, Tab sur des boutons nommés, annonce de
  la demande d'autorisation présente, « Refuser » et « Autoriser » atteignables au clavier, Échap rend le focus.
- Le script arrête le Narrateur avec le raccourci Windows (Win + Ctrl + Entrée).
- Limite : l'outil de lecture ne sait pas lire le degré d'urgence d'une annonce dans la vraie fenêtre. Ce point reste
  prouvé par le contrôle sans fenêtre.
