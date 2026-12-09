#!/bin/bash
# File de fusion commune (voir outils/fusionner.py et docs/modernisation/VERIFICATION.md) :
#   outils/fusionner.sh <branche> | --verifier | --etat
exec python3 "$(dirname "$0")/fusionner.py" "$@"
