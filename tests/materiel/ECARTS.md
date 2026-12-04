# Écarts de Kronos relevés par le banc matériel

État au 4 décembre 2026, 73 vérifications du VDP1 : 64 conformes, 9 écarts. Les résultats sont
les mêmes en OpenGL et en Vulkan. Le détail point par point est dans le rapport de `lancer.sh`.

## Corrigé dans cette branche

**Relecture du tampon de tracé périmée.** La copie du tampon que le processeur relit était
tirée du GPU une fois puis gardée jusqu'au changement de tampon suivant. En mode manuel, sans
changement de tampon, un second tracé n'était donc jamais visible à la relecture : au premier
passage, seules 10 vérifications sur 73 réussissaient, toutes les relectures rendant le
premier tracé. Corrigé dans `yabause/src/sys/vdp1/src/vdp1.c` (la copie est jetée après chaque
exécution de commandes). **À valider par le fil VDP1/VDP2** avec la non-régression des jeux :
je ne l'ai vérifié qu'avec le banc.

## Ouverts

| Vérification | Manuel ST-013-R3 | Kronos |
|---|---|---|
| MAILLAGE POLYGONE, ORIGINE IMPAIRE, LIGNE, SPRITE MAILLAGE | « Mesh Enable » : seuls les points où X + Y est pair sont tracés | trace les points où X + Y est impair (damier inversé) |
| OMBRE SUR FOND MSB 0 | ombre : si le bit 15 du tampon est à 0, le tampon est laissé tel quel | écrit la couleur de la commande (FFFF) |
| CODE DE FIN RVB ECD 0, MODE 0 et MODE 4 TRANSPARENT ET FIN | « End Code Disable » : au second code de fin d'une ligne, le tracé de la ligne s'arrête | les codes de fin sont transparents mais la ligne continue après le second |
| CODE DE FIN RVB ECD 1 | ECD = 1 : le code de fin est une couleur comme les autres | en mode RVB, 7FFF reste non tracé (en 4 bits, F est bien tracé) |

Aucun de ces attendus n'est provisoire : le texte du manuel est explicite. Ils restent à
confirmer sur MiSTer ou console comme tout le reste.
