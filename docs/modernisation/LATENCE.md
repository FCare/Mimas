# Latence d'entrée de l'interface autonome (7 décembre 2026)

Question de Francois : d'un appui sur un bouton à l'affichage du résultat, combien ajoute
l'émulateur, sans compter la latence du jeu lui-même ? Analyse seule, rien de changé dans la
boucle. Outil : `KRONOS_LATENCE=<dossier>` (voir `frontend/app/latence.h`), lancement par
`frontend/test/latence.sh <sortie> <nom> [--no-vsync]` (sous `kronos-verrou`, fenêtre sur
l'écran, manette virtuelle qui appuie au hasard), analyse par `frontend/test/latence_analyse.py`.

Machine de mesure : RTX 2060 SUPER, pilote NVIDIA 595, GNOME (Mutter) sous Wayland, écran
2560x1440 à 99,95 Hz. Jeu : Sega Rally Championship (USA).

## La chaîne, dans le code

1. **Lecture des manettes** : `SDL_PollEvent` en tête de la boucle de `main.cpp` (evdev pour les
   manettes, Wayland pour le clavier). Un appui attend le tour suivant : 0 à 16,7 ms.
2. **État remis au cœur** : `feed_input()` juste avant chaque `retro_run`, 0,05 ms après le
   sondage. C'est une photo : `input_poll_cb` de l'hôte ne fait rien, donc l'INTBACK du SMPC
   (`SmpcINTBACKPeripheral` -> `HandleEvents` -> `update_inputs`) relit la même photo.
3. **Découpage** : `retro_run` = une image de la ligne 0 à la ligne 262 (`YabauseEmulate`).
   La composition Vulkan (`VIDCSRender`, puis `video_cb`) part au VBLANK-IN (ligne 224) de
   cette même image : pas d'image de retard dans le cœur. Les 3 emplacements du cœur
   (`kVkFrames`) n'ajoutent rien : même file que l'affichage, soumise avant la présentation.
4. **Présentation** : `vkQueuePresentKHR` 0,15 ms après la fin de `retro_run` (dessin ImGui),
   mode MAILBOX par défaut (repli IMMEDIATE puis FIFO), sans attente de la synchro verticale :
   la boucle se cadence seule à 60 Hz (`SDL_DelayPrecise`), sans lien avec l'écran à 100 Hz.
5. **Compositeur** : Mutter compose à son prochain cycle puis l'écran affiche.

## Formule

Sur console, un jeu lit la manette par l'INTBACK à la ligne L de l'image N et montre le
résultat dès la ligne 0 de l'image N+1. Dans Kronos, la photo est prise au début de l'image N
(ligne 0), et la ligne 0 de l'image N+1 n'est à l'écran qu'après l'émulation de cette image et
la présentation. Surcoût de l'émulateur sur la console :

    surcoût = L/263 x 16,7 ms   (photo prise avant l'INTBACK : 0 à 14 ms selon le jeu)
            + E                 (temps de calcul d'une image entière)
            + 0,2 ms            (ImGui, appel de présentation)
            + P                 (présentation -> affiché, compositeur compris)

L dépend du jeu : Sega Rally en course lit le résultat de l'INTBACK 0,2 ms après le début de
`retro_run` (L ≈ 0) ; les logos et menus du début le lisent vers 13 ms (L ≈ 224, INTBACK au
VBLANK-IN).

## Mesures (machine chargée : charge 22, d'autres fils lançaient des campagnes)

P (vkQueuePresentKHR -> fin de vkWaitForPresentKHR), en ms :

| mode | médiane | moyenne | 5 % | 95 % |
|---|---|---|---|---|
| MAILBOX (défaut) | 19,7 | 19,1 | 7,4 | 28,9 |
| FIFO (imposé) | 10,3 | 10,9 | 3,8 | 20,5 |
| sans synchro (MAILBOX) | 21,0 | 19,9 | 7,6 | 29,3 |

Une première passe MAILBOX moins chargée (charge 9) donnait 11,9 de médiane, 13,1 de
moyenne : le compositeur ralentit avec la charge. MAILBOX coûte ici environ une période d'écran
de plus que FIFO (le pilote NVIDIA semble garder l'image un cycle de plus) ; à 60 images par
seconde sur un écran à 100 Hz, FIFO ne fait jamais la queue.

E sous cette charge : 16 à 18 ms de médiane (l'émulation tombe à 45-50 im/s, une image sur deux
environ est émulée deux par tour et la première n'est jamais affichée). Appui -> image suivante
affichée mesuré dans ces conditions : 94 ms en moyenne en MAILBOX, 73 ms en FIFO, 97 ms sans
synchro. Ces chiffres mesurent surtout la machine saturée.

## Estimation machine calme (E = 7,3 ms : Sega Rally à 137 im/s le 6 décembre ; P mesuré ci-dessus)

Surcoût de l'émulateur (au-delà de ce que fait la console avec le même jeu) :

| mode | meilleur cas | moyen | pire cas |
|---|---|---|---|
| MAILBOX (actuel) | 15 ms (0,9 image) | 27 à 41 ms (1,6 à 2,4 images) | 51 ms (3 images) |
| FIFO | 11 ms (0,7 image) | 18 à 33 ms (1,1 à 2 images) | 42 ms (2,5 images) |

(meilleur cas : L = 0 et P au 5e centile ; moyen : L = 0 à 224 ; pire : L = 224 et P au 95e
centile.) Appui -> écran pour un jeu qui n'ajoute rien (console : 2,5 / 10,8 / 19,2 ms, attente de
l'INTBACK comprise) : en moyenne 38 à 52 ms en MAILBOX, 29 à 43 ms en FIFO.

Non mesuré : USB de la manette (0 à 4 ms pour une manette Xbox 360 filaire, identique sur
console), balayage de l'écran, plein écran (Mutter peut alors afficher sans composer).

## Réductions possibles (aucune faite)

| piste | gain | coût |
|---|---|---|
| FIFO au lieu de MAILBOX sur cette machine | ~8 ms mesurés | une ligne ; mais sur un écran à 60 Hz, FIFO avec la cadence propre de la boucle ferait la queue : choisir selon la fréquence de l'écran, ou réglage |
| Sondage tardif : `input_poll_cb` de l'hôte refait `SDL_PumpEvents` + lecture des ports au moment de l'INTBACK | L/263 x E, au plus ~6 ms (machine calme), 0 pour Sega Rally ; supprime aussi la photo périmée de la 2e image des tours à deux images | petit : l'hôte appelle un rappel du frontal ; sondage sur le fil principal (là où tourne `retro_run`), quelques dizaines de µs par appel ; sans effet sur `kronos-run` |
| Émulation plus rapide | E entier est sur le chemin (7 ms calme, 17 ms chargée) | travail de fond déjà en cours |
| Caler la présentation sur le cycle de Mutter (VK_EXT_present_timing ou retours de present_wait, puis attendre avant d'émuler pour finir juste avant le cycle) | jusqu'à une demi-période d'écran, ~5 ms à 100 Hz | moyen : cadence pilotée par l'écran au lieu de 60 Hz fixes, risque d'à-coups si E varie (machine chargée) |
| Plein écran (affichage direct sans composition) | à mesurer, quelques ms possibles | F11 existe ; seulement mesurer |
| Avance (run-ahead) d'une image | -16,7 ms (efface une image de retard interne du jeu) | lourd : deux images émulées + sauvegarde/rechargement d'état par image affichée, état GPU du VDP1 à recharger, déterminisme requis ; hors de portée tant que E + E + KSS > 16,7 ms |
| Images en vol (cœur ou chaîne d'images) | aucun : rien ne s'y empile | — |

## Corrections faites (branche `latence-manettes`, accord de Francois du 7 décembre)

- **Sondage tardif** : l'hôte libretro appelle un rappel du frontal (`set_input_poll`) à chaque
  `input_poll_cb` du cœur (début de `retro_run`, INTBACK, lecture directe des ports) ;
  l'interface y repompe SDL (au plus une fois par demi-milliseconde) et redonne l'état des
  ports. `kronos-run` ne pose pas de rappel : rien ne change pour lui.
- **Présentation** : réglage `presentation` (menu Affichage > Présentation, défaut `auto`).
  `auto` prend FIFO quand l'écran rafraîchit au moins 1,5 fois plus vite que l'émulation
  (fréquence lue par SDL pour l'écran de la fenêtre), sinon l'ordre d'avant (MAILBOX, IMMEDIATE,
  FIFO). Sans synchro : inchangé.

Mesure avant/après (deux passes chacune, alternées, charge 10 à 17, `frontend/test/latence.sh`,
Sega Rally (USA), 2500 images) :

| passe | im/s | appui -> vu par l'INTBACK (moy.) | présentation -> affiché (méd.) | appui -> image suivante affichée (méd. / moy.) |
|---|---|---|---|---|
| avant 1 (MAILBOX) | 58,3 | 16,2 ms | 9,9 ms | 53,1 / 63,7 ms |
| après 1 (FIFO + sondage tardif) | 52,7 | 14,0 ms | 11,1 ms | 68,7 / 89,9 ms |
| avant 2 (MAILBOX) | 59,1 | 15,2 ms | 9,7 ms | 52,9 / 57,5 ms |
| après 2 (FIFO + sondage tardif) | 59,8 | 8,1 ms | 10,1 ms | 46,7 / 48,7 ms |

La passe « après 1 » est tombée à 52,7 im/s (pic de charge des autres fils : 545 tours à deux
images) et ne se compare pas. Sur la paire comparable (2), le sondage tardif ramène l'appui vu
par l'INTBACK de 15 à 8 ms en moyenne (le pire cas ne dépasse plus une image : 19 ms contre 59),
et l'appui affiché gagne ~6 ms de médiane, ~9 ms de moyenne. À charge moyenne, MAILBOX et FIFO
affichent aussi vite (~10 ms) : l'écart de 8 ms du matin n'apparaît que sous forte charge
(charge 22 : MAILBOX 19,7 ms, FIFO 10,3 ms de médiane). FIFO ne perd rien ici et protège ce cas.
