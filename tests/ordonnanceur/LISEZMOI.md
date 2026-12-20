# Ordonnanceur : traces de référence

`references/<jeu>.trace` : sortie de `MIMAS_SH2_TRACE` (une ligne par image : condensé des registres
et des cycles des deux SH-2, condensé de la RAM de travail, PC et PR) de la référence à un cycle
(`MIMAS_STEP=1 MIMAS_SIGNAL=0`) sur 1500 images, `--tap-start 300`, `MIMAS_RTC=915148800`,
BIOS v1.01 multinorme. Ce sont les attendus du mode exact (`MIMAS_SCHED=exact MIMAS_SCHED_AHEAD=0`) et de
l'avance privée de l'esclave (par défaut du mode exact) : voir `docs/BUS_CYCLE_ETAPE_D.md`.

```bash
frontend/test/sched-jeux.sh enr exact      # mode exact contre ces traces (sans relancer la référence)
frontend/test/sched-jeux.sh enr avance     # avance privée contre ces traces
MIMAS_ENREGISTRE=1 frontend/test/sched-jeux.sh ref exact   # refait les traces (après un changement voulu de la référence)
frontend/test/sched-ecart.sh "<jeu>" <image> exact avance   # première instruction qui diverge
```

Une trace se refait seulement quand le comportement de la référence change exprès (correction d'un
temps, d'un périphérique) : le commit le dit.
