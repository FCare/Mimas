# Étape 5 : ordonnanceur (branche `ordonnanceur`, étude en cours)

Décision de Francois (4 décembre 2026) : après la fusion du dynarec, passer à l'ordonnanceur
à horizons. État : instrumentation et premières mesures faites, **conception non écrite**,
aucun changement de comportement dans le code.

## Outils ajoutés (sans effet par défaut)

- `KRONOS_SCHED_STATS=1` : ce que font les tranches de 32 cycles (tranches « au même
  état », interruptions prises, captures FRT, travail du SCU), écrit à l'arrêt.
- `KRONOS_STEP=n` : taille de tranche d'essai (change la chronologie ; étude seulement).

## Mesures (3000 images, dynarec, Vulkan)

- 16 044 tranches par image et par SH-2 ; 2 à 6 interruptions prises par image par le
  maître ; 0 à 36 captures FRT par image ; SCU sans rien à faire dans 98,4 à 99,8 % des
  tranches. Tranches rendues au même état (PC et registres identiques) : maître 5 à 46 %,
  esclave 1 à 25 % selon le jeu (sous-estime l'attente : une boucle de plusieurs
  instructions ne finit pas toujours au même PC).
- Taille de tranche, temps SH-2+SCU et image finale :

| Jeu | 32 | 1 | 8 | 128 | 1000 |
|---|---|---|---|---|---|
| Virtua Fighter 2 | 6,7 s | 20,5 s, bloqué | 11,8 s, autre image | 5,1 s, autre image | 4,9 s, autre image |
| Sega Rally | 10,7 s | 19,6 s, bloqué | 15,7 s, même image | 9,0 s, même image | 8,7 s, même image |
| Burning Rangers | 10,0 s | 20,2 s, bloqué | 14,4 s, même image | 8,6 s, même image | 8,4 s, même image |
| Guardian Heroes | 8,2 s | 19,7 s, bloqué | 13,6 s, autre image | 6,5 s, autre image | 6,6 s, autre image |

  « bloqué » : les quatre jeux donnent la même empreinte finale (14650FB0739D0383), donc le
  même écran ; cause non cherchée, capture non regardée. « autre image » : non regardée non
  plus (peut n'être qu'un décalage de quelques images).

Lecture : le découpage en tranches coûte 15 à 27 % du temps SH-2+SCU, et la chronologie
actuelle dépend de la taille de tranche (elle ne tient même pas à 1 cycle, qui devrait être
le cas le plus fidèle).

## Changements de chronologie faits sur cette branche

1. **Demi-cycle du DSP du SCU reporté d'une tranche à l'autre** (`ScuExec`, `dspHalf`).
   Avant, `timing>>1` perdait un demi-cycle à chaque tranche impaire. Ce n'est pas neutre à
   32 cycles : les décilignes de 25, 103, 125 et 15 cycles finissent par une tranche
   impaire, le DSP perdait donc déjà quelques demi-cycles par ligne. Effet mesuré : traces
   différentes de `modernisation` à partir de l'image 104 (Virtua Fighter 2 et Guardian
   Heroes) ; image finale de Virtua Fighter 2 différente à 3000 images, celle de Guardian
   Heroes identique. Avec ce report, la machine démarre à 1 cycle. PROVISOIRE : à valider
   sur les jeux de référence et le banc matériel avant toute fusion.

## À faire ensuite

1. Blocage à 1 cycle : expliqué par Francois (4 décembre 2026), des modules tournent à
   demi-fréquence. Vérifié : `ScuExec` appelle `ScuDspExec(timing>>1)`, qui vaut 0 pour une
   tranche de 1 cycle (le DSP du SCU n'avance plus) ; le DMA du SCU compte aussi en
   demi-cycles (`consumedCycles = (target_cycles - cycles)/2`). À 2 et 3 cycles, Sega Rally
   démarre et finit sur la même image qu'à 32. Pour l'ordonnanceur : ces modules doivent
   garder le reste de la division d'une tranche à l'autre (ou avoir leur propre horloge),
   sinon une tranche impaire perd un demi-cycle.
2. Regarder les captures de Virtua Fighter 2 et Guardian Heroes à 8 et 128.
3. Écrire la conception et la soumettre à Francois. Piste : prendre pour référence
   l'entrelacement instruction par instruction, et exiger de l'ordonnanceur (tranches
   jusqu'au prochain événement, rendez-vous sur les accès partagés entre les deux SH-2)
   qu'il donne les mêmes traces que cette référence (`KRONOS_SH2_TRACE`).
