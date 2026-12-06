# Ordonnanceur : traces de référence

`references/<jeu>.trace` : sortie de `KRONOS_SH2_TRACE` (une ligne par image : condensé des registres
et des cycles des deux SH-2, condensé de la RAM de travail, PC et PR) de la référence à un cycle
(`KRONOS_STEP=1 KRONOS_SIGNAL=0`) sur 1500 images, `--tap-start 300`, `KRONOS_RTC=915148800`,
BIOS v1.01 multinorme. Ce sont les attendus du mode exact (`KRONOS_SCHED=exact KRONOS_SCHED_AHEAD=0`) et de
l'avance privée de l'esclave (par défaut du mode exact) : voir `docs/BUS_CYCLE_ETAPE_D.md`.

```bash
frontend/test/sched-jeux.sh enr exact      # mode exact contre ces traces (sans relancer la référence)
frontend/test/sched-jeux.sh enr avance     # avance privée contre ces traces
KRONOS_ENREGISTRE=1 frontend/test/sched-jeux.sh ref exact   # refait les traces (après un changement voulu de la référence)
frontend/test/sched-ecart.sh "<jeu>" <image> exact avance   # première instruction qui diverge
```

Une trace se refait seulement quand le comportement de la référence change exprès (correction d'un
temps, d'un périphérique) : le commit le dit.
