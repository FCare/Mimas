# Commun aux scripts de l'ordonnanceur (sched-exact.sh, sched-jeux.sh, sched-ecart.sh) : variables
# d'environnement de chaque mode d'ordonnancement.
#   ref     : référence à un cycle (MIMAS_STEP=1 MIMAS_SIGNAL=0)
#   exact   : mode exact sans l'avance privée (MIMAS_SCHED=exact MIMAS_SCHED_AHEAD=0)
#   avance  : mode exact avec l'avance privée de l'esclave (par défaut du mode exact)
#   quantum : mode par défaut
sched_mode_env() {
  case "$1" in
    ref) echo "MIMAS_STEP=1 MIMAS_SIGNAL=0" ;;
    exact) echo "MIMAS_SCHED=exact MIMAS_SCHED_AHEAD=0" ;;
    avance) echo "MIMAS_SCHED=exact MIMAS_SCHED_AHEAD=1" ;;
    quantum) echo "MIMAS_QUANTUM_DEFAUT=1" ;;   # variable sans effet : mode par défaut
    *) echo "mode inconnu : $1 (ref, exact, avance, quantum)" >&2; return 1 ;;
  esac
}
