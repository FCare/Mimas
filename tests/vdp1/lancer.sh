#!/bin/bash
# Banc du tracé exact du VDP1 : le port C de l'automate (yabause/src/sys/vdp1/src/vdp1_exact.c)
# contre le VDP1 du cœur MiSTer simulé par Verilator (tests/materiel/modele/vdp1_mister), écriture
# par écriture (adresse, valeur, octets, ordre), sur des états tirés au hasard (gen.c). Vérifie
# aussi la méthode du GPU rejouée sur le processeur (lignes à part, écritures rangées par mot).
#
#   tests/vdp1/lancer.sh [nombre d'états] [première graine] [famille]
#
# Variables : SORTIE (dossier de travail, défaut ~/.cache/kronos-vdp1-banc), JOBS (défaut : nombre
# de cœurs), V1X_TEMPS=1 (lignes « K » de durée par commande, pour temps.py). Rend 0 si tous les
# états sont identiques. Ni les états ni les journaux de MiSTer ne sont gardés (des centaines de
# Ko et des dizaines de Mo) : seulement un résumé par état (empreinte des écritures, débuts des
# commandes), clé : empreinte de vdp1ref, graine et famille. Détail d'un écart : relancer
# vdp1ref avec VDP1REF_JOURNAL sur l'état (gen <graine> <fichier> <famille>) puis compare.
set -e
ici="$(cd "$(dirname "$0")" && pwd)"
depot="$(cd "$ici/../.." && pwd)"
n="${1:-200}"; g0="${2:-1}"; fam="${3:-0}"
out="${SORTIE:-$HOME/.cache/kronos-vdp1-banc}"
jobs="${JOBS:-$(nproc)}"
mkdir -p "$out/resumes" "$out/tmp"
"$depot/tests/materiel/modele/vdp1_mister/construire.sh" "$out/mister" >/dev/null
V="$depot/yabause/src/sys/vdp1"
gcc -O2 -o "$out/gen" "$ici/gen.c"
gcc -O2 -I"$V/include" -o "$out/compare" "$ici/compare.c" "$V/src/vdp1_exact.c"
emp=$(sha256sum "$out/mister/vdp1ref" "$ici/gen.c" | sha256sum | cut -c1-16)
export out emp fam
un() {
  g=$1
  e="$out/tmp/$g-$fam.kbv1"
  r="$out/resumes/$emp-$g-$fam.txt"
  "$out/gen" "$g" "$e" "$fam"
  if [ ! -f "$r" ]; then
    j="$out/tmp/$g-$fam.journal"
    if ! VDP1REF_JOURNAL="$j" timeout 300 "$out/mister/vdp1ref" "$e" /dev/null >/dev/null 2>&1; then
      rm -f "$j" "$e"; echo "$g MISTER-ECHEC"; return
    fi
    echo "$g $(V1X_RESUME="$r.$$" "$out/compare" "$e" "$j" gpu)"
    mv "$r.$$" "$r" 2>/dev/null || true
    rm -f "$j"
  else
    echo "$g $("$out/compare" "$e" "$r" gpu)"
  fi
  rm -f "$e"
}
export -f un
seq "$g0" $((g0 + n - 1)) | xargs -P "$jobs" -I{} bash -c 'un {}' > "$out/resultats.txt"
ok=$(grep -c " OK " "$out/resultats.txt" || true)
echo "$ok identiques sur $n (détail : $out/resultats.txt)"
grep -v " OK " "$out/resultats.txt" | sort -n | head -20
[ "$ok" = "$n" ]
