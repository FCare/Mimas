#!/bin/bash
# Banc du tracé exact du VDP1 : le port C de l'automate (yabause/src/sys/vdp1/src/vdp1_exact.c)
# contre le VDP1 du cœur MiSTer simulé par Verilator (tests/materiel/modele/vdp1_mister), écriture
# par écriture (adresse, valeur, octets, ordre), sur des états tirés au hasard (gen.c).
#
#   tests/vdp1/lancer.sh [nombre d'états] [première graine] [famille]
#
# Variables : SORTIE (dossier de travail, défaut ~/.cache/kronos-vdp1-banc), JOBS (défaut : nombre
# de cœurs). Rend 0 si tous les états sont identiques. Les journaux de MiSTer sont gardés en cache
# (clé : empreinte de vdp1ref et de l'état).
set -e
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
n="${1:-200}"; g0="${2:-1}"; fam="${3:-0}"
out="${SORTIE:-$HOME/.cache/kronos-vdp1-banc}"
jobs="${JOBS:-$(nproc)}"
mkdir -p "$out/etats" "$out/journaux"
"$depot/tests/materiel/modele/vdp1_mister/construire.sh" "$out/mister" >/dev/null
V="$depot/yabause/src/sys/vdp1"
gcc -O2 -o "$out/gen" "$ici/gen.c"
gcc -O2 -I"$V/include" -o "$out/compare" "$ici/compare.c" "$V/src/vdp1_exact.c"
emp=$(sha256sum "$out/mister/vdp1ref" | cut -c1-16)
export out emp fam
un() {
  g=$1
  e="$out/etats/$g-$fam.kbv1"
  [ -f "$e" ] || "$out/gen" "$g" "$e" "$fam"
  k=$(cat "$out/mister/vdp1ref" "$e" | sha256sum | cut -c1-24)
  j="$out/journaux/$k.txt"
  if [ ! -f "$j" ]; then
    VDP1REF_JOURNAL="$j.$$" timeout 300 "$out/mister/vdp1ref" "$e" /dev/null >/dev/null 2>&1 && mv "$j.$$" "$j" || { rm -f "$j.$$"; echo "$g MISTER-ECHEC"; return; }
  fi
  echo "$g $("$out/compare" "$e" "$j" gpu)"
}
export -f un
seq "$g0" $((g0 + n - 1)) | xargs -P "$jobs" -I{} bash -c 'un {}' > "$out/resultats.txt"
ok=$(grep -c " OK " "$out/resultats.txt" || true)
echo "$ok identiques sur $n (détail : $out/resultats.txt)"
grep -v " OK " "$out/resultats.txt" | sort -n | head -20
[ "$ok" = "$n" ]
