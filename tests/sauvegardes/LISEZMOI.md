# Sauvegardes des jeux, de bout en bout

`tests/sauvegardes/lancer.sh [copie des sources] [sortie]` (2 min, un kronos à la fois par
`kronos-verrou`) joue Yu-No (disques A et B, archive redump) et lit les fichiers de sauvegarde avec
`outils/bup.py` (aucune image comparée) :

1. premier lancement, arrêt brutal (`--sortie-brutale`) : les fichiers créés par le jeu sont sur disque
   (écriture automatique du cœur, environ une seconde après la modification) ;
2. relance sur cette mémoire : fichiers retrouvés, contenu inchangé ;
3. couvercle ouvert (`--couvercle ouvrir:N`) : menu du lecteur de CD du BIOS, gestionnaire de mémoire,
   « Copy Item to Cartridge » vers une cartouche de 512 Ko ; la mémoire interne reste intacte ;
4. changement de disque A → B (`--changer-disque`) : la mémoire reste celle du jeu lancé ;
5. état chargé (`--state-load`) : la mémoire de l'état est reprise, l'ancienne gardée dans
   `<fichier>.avant-etat`.

Les appuis du gestionnaire de mémoire sont ceux du BIOS v1.01 (multinorm). Le comportement du matériel
(octets impairs, bibliothèque de sauvegarde du BIOS, persistance, cartouches) est vérifié par le banc
matériel (`tests/materiel/rom/sauvegarde.c`, `rom/cartouche.c`).

`outils/bup.py liste [--tout] <fichier>...` montre les fichiers d'une mémoire (`--tout` : supprimés
aussi), `extraire` en tire un, `diff` compare deux mémoires.
