#!/usr/bin/env bash
# Enregistre le son de quelques jeux dans deux modes du SCSP, pour les comparer à l'oreille :
#   <jeu>.nouveau.wav : mode exact (rattrapage avant chaque accès SH-2, défaut du cœur) ;
#   <jeu>.ancien.wav  : ancien fil son par horizons d'une ligne (KRONOS_SCSP_MODE=horizons).
# usage : frontend/test/son-wav.sh <dossier de sortie> [images, défaut 3600] [jeu redump...]
# Sans jeu nommé : Sega Rally, NiGHTS, Virtua Fighter 2, Daytona USA, Burning Rangers, Guardian Heroes.
# Aucune manette n'est touchée (démonstrations et introductions des jeux) ; KRONOS_SON_TAP=<image>
# appuie sur Start à cette image. Les WAV restent hors du dépôt : donner un dossier hors de l'arbre.
# Sorties : les WAV, un journal par exécution, comparaison.txt (niveaux et écart entre les deux modes).
# Variables : les autres KRONOS_* de l'environnement passent au cœur ; KRONOS_BIN=<dossier> pour
# prendre kronos-run et kronos_libretro.so tout faits ; KRONOS_SANS_VERROU=1 pour se passer du verrou.
set -uo pipefail
cd "$(dirname "$0")/../.."
OUT="${1:?dossier de sortie}"; shift
FRAMES="${1:-3600}"; [ $# -gt 0 ] && shift
if [ $# -gt 0 ]; then GAMES=("$@"); else GAMES=(
  "Sega Rally Championship (USA)"
  "NiGHTS into Dreams. (USA, Brazil)"
  "Virtua Fighter 2 (USA)"
  "Daytona USA (USA)"
  "Burning Rangers (USA)"
  "Guardian Heroes (USA)"
); fi
R="${SATURN_DIR:-/run/media/francois/Archives/Saturn}"
BIOS="$R/Sega Saturn BIOS v1.01 (multinorm).bin"
export KRONOS_RTC="${KRONOS_RTC:-915148800}"   # même date à chaque exécution
mkdir -p "$OUT/bin"
OUT="$(cd "$OUT" && pwd)"
case "$OUT/" in "$(pwd)/"*) echo "erreur : $OUT est dans le dépôt ; les WAV doivent rester dehors" >&2; exit 1;; esac
ulimit -v 6000000   # garde-fou mémoire par exécution
# Verrou des campagnes : chaque kronos-run prend un emplacement de kronos-verrou pour sa seule durée.
VERROU=(kronos-verrou)
{ [ -n "${KRONOS_SANS_VERROU:-}" ] || ! command -v kronos-verrou >/dev/null; } && VERROU=()
# Binaires figés dans $OUT/bin : on peut recompiler pendant que les jeux tournent.
if [ -n "${KRONOS_BIN:-}" ]; then
  cp "$KRONOS_BIN/kronos-run" "$KRONOS_BIN/kronos_libretro.so" "$OUT/bin/"
else
  cmake --build build >/dev/null || exit 1
  cp build/frontend/kronos-run build/yabause/src/libretro/kronos_libretro.so "$OUT/bin/"
fi
TAP=()
[ -n "${KRONOS_SON_TAP:-}" ] && TAP=(--tap-start "$KRONOS_SON_TAP")
for g in "${GAMES[@]}"; do
  nom="$(printf '%s' "$g" | tr -c 'A-Za-z0-9\n' '_' | tr -s '_' | sed 's/_$//')"
  for mode in nouveau ancien; do
    (
      [ "$mode" = ancien ] && export KRONOS_SCSP_MODE=horizons || unset KRONOS_SCSP_MODE
      KRONOS_WAV="$OUT/$nom.$mode.wav" "${VERROU[@]}" timeout 900 "$OUT/bin/kronos-run" --quiet \
        --core "$OUT/bin/kronos_libretro.so" --bios "$BIOS" --disc "$R/Sega - Saturn - redump/$g.zip" \
        --frames "$FRAMES" "${TAP[@]}" > "$OUT/$nom.$mode.log" 2>&1
      echo "$g ($mode) : code $?, $(tail -1 "$OUT/$nom.$mode.log")"
    ) &
  done
done
wait
python3 - "$OUT" > "$OUT/comparaison.txt" <<'PY'
# Niveaux des deux modes, décalage temporel entre eux (intercorrélation sur ±0,5 s) et écart
# restant une fois les deux recalés : un écart faible après recalage = même son, juste décalé.
import os, sys, wave
import numpy as np
out = sys.argv[1]
def lire(p):
    with wave.open(p) as w:
        return np.frombuffer(w.readframes(w.getnframes()), dtype='<i2').astype(np.float64).reshape(-1, 2), w.getframerate()
def rms(a):
    return float(np.sqrt(np.mean(a * a))) if a.size else 0.0
print("jeu : durée nouveau / ancien (s) ; niveau efficace nouveau / ancien ; écart brut ; décalage de l'ancien (ms) ; écart après recalage")
for f in sorted(os.listdir(out)):
    if not f.endswith(".nouveau.wav"): continue
    base = f[:-len(".nouveau.wav")]
    pa = os.path.join(out, base + ".ancien.wav")
    if not os.path.exists(pa): continue
    n, r = lire(os.path.join(out, f)); a, _ = lire(pa)
    k = min(len(n), len(a)); n2, a2 = n[:k], a[:k]
    m = r // 2
    x, y = n2.mean(axis=1), a2.mean(axis=1)
    L = 1 << int(np.ceil(np.log2(2 * k)))
    c = np.fft.irfft(np.fft.rfft(x, L) * np.conj(np.fft.rfft(y, L)), L)
    c = np.concatenate((c[-m:], c[:m + 1]))      # décalages -m..+m
    lag = int(np.argmax(c)) - m                  # x[t] ~ y[t - lag]
    if lag >= 0: dn, da = n2[lag:], a2[:k - lag]
    else: dn, da = n2[:k + lag], a2[-lag:]
    print(f"{base} : {len(n) / r:.1f} / {len(a) / r:.1f} ; {rms(n):.0f} / {rms(a):.0f} ; {rms(n2 - a2):.0f} ; "
          f"{lag * 1000 / r:+.1f} ; {rms(dn - da):.0f}")
PY
cat "$OUT/comparaison.txt"
echo "WAV dans $OUT"
