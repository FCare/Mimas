# L'interpréteur SH-2 de Kronos : ce qu'il faut savoir avant d'y toucher

Fichiers : `core/sh2/sh2_kronos/src/sh2int.c` (boucle, table du code décodé),
`sh2_opcodes.c` (gestionnaires), `sys/sh2/src/sh2core.c` (registres internes, FRT, WDT,
DMA), `sys/memory/src/memory.c` (accès mémoire), `ctrl/src/yabause.c` (boucle de la machine).

- **Gestionnaires** : une fonction par code d'instruction (`opcodeTable[65536]`, opérandes
  figés, générées par `sh2_functions.inc`). Chacune met elle-même à jour `regs.PC` et
  `cycles`.
- **Code décodé** : `cacheCode[processeur][zone][(PC>>1) & masque]` contient, pour chaque
  adresse, la fonction à appeler : `decode` (pas encore vue : lit le code, installe son
  gestionnaire, l'exécute), le gestionnaire, ou un **crochet** (`decodeInt` : interruption
  en attente, se déplace d'instruction en instruction pendant 13 cycles ; `outOfInt` :
  retour d'interruption ; fonctions BUP). Toute écriture dans la table passe par `cacheSet`.
- **Invalidation** : toute écriture mémoire appelle `SH2WriteNotify`, qui remet à `decode`
  les entrées des adresses écrites, pour les deux processeurs. `codePages` compte par page
  de 4 Ko les entrées qui ne valent pas `decode` : page à zéro, rien à faire.
- **Créneau de retard** : l'instruction qui suit un branchement est relue par le chemin
  mémoire complet et appelée par `opcodeTable`, pas par `cacheCode` (un crochet posé sur
  elle n'est donc pas exécuté).
- **Tranches** : `YabauseEmulate` fait avancer maître, esclave puis SCU par tranches de 32
  cycles (`MIN_STEP_RUN`). C'est ce qui fixe l'entrelacement : ne pas y toucher. Une tranche
  finit à la première instruction où `cycles >= target_cycles` et `doNotInterrupt == 0`.
  Les interruptions ne sont prises qu'en début de tranche ou par un crochet.
- **Fin de tranche** (`SH2Exec`) : FRT, WDT et DMA ne sont appelés que si quelque chose est
  dû (`frtWake`, `wdtStale`). Tout code qui lit ou écrit l'état du FRT ou du WDT doit
  d'abord appeler `SH2TimersCatchUp` (les accès aux registres internes le font).
- **Accès mémoire** : aiguillage par les 3 bits de tête de l'adresse, puis par tranche de
  64 Ko. Une lecture n'est pas neutre : état d'accès au bus (`isAccessingCPUBUS`,
  `isBlocked`), pénalité de changement de rangée de la RAM (`lastHWRamBankCol`, partagé
  par les deux processeurs, ajoute des cycles). Garder ces effets à l'identique.
- **Bus occupé** : quand un DMA du SCU ou le VDP2 bloque le bus, l'exécution passe par
  `ExecSave` (relit chaque instruction, peut annuler la dernière) : autre boucle, à ne pas
  oublier quand on modifie la première.
- **Bizarreries à conserver** (elles font partie du comportement) : `wdtcycles` n'est pas
  remis à zéro en début d'image alors que `cycles` l'est ; `SH2sleep` ajoute 3 cycles sans
  avancer le PC ; quelques coûts en cycles diffèrent du manuel (voir `tests/sh2`).
- **Fil son** (`scsp.c`) : le 68000 et le SCSP suivent les SH-2 à une ligne, rendez-vous par
  compteurs atomiques ; le fil son dort après 2 ms sans travail.
