# Rapports d'erreur de Mimas pour Android

Le téléphone envoie un rapport, un ticket s'ouvre sur https://git.caronboulme.fr/francois/Mimas/issues.

    application  --HTTPS-->  recepteur.py  --fichier-->  agent.py  --API-->  Forgejo
    « Envoyer »              (public, sans clé)          (la clé, aucun port) + Gemma (thebrain)

| Fichier | Rôle |
|---|---|
| `recepteur.py` | `POST /rapport` sur https://rapports.caronboulme.fr : range le rapport, ne le rend jamais. 2 Mo au plus, 200 rapports par jour, 10 par minute et par adresse (Traefik) |
| `agent.py` | pour chaque rapport, trois passes du modèle : résumé, lignes de la pile, comparaison aux tickets connus. Ouvre un ticket (10 par jour au plus) ou commente celui du même défaut |
| `docker-compose.yml` | les deux conteneurs, `mimas-rapports` et `mimas-rapports-agent` |

- Le dépôt est public, donc les tickets aussi : ils portent le résumé, la pile, le commentaire du joueur et
  l'identifiant du téléphone. Le rapport complet reste dans `donnees/recus/<id>.json`, l'id est au bas du ticket.
- **Identifiant du téléphone** : 8 chiffres hexadécimaux, empreinte de l'`ANDROID_ID` que le système donne à cette
  application signée (l'adresse MAC n'est plus lisible, l'adresse IP change). Il reste le même après une
  réinstallation, pas après une remise à zéro du téléphone. L'application l'affiche au bas de l'accueil.
- Un ticket fermé reçoit encore les commentaires du même défaut, mais n'est pas rouvert.
- Modèle ou forge arrêtés : le rapport reste en attente, nouvel essai toutes les 10 minutes.
- `donnees/etat/etat.json` relie rapports et tickets. L'effacer ferait rouvrir un ticket par défaut connu.

## Installation (minidingue, `~/workspace/mimas-rapports`)

```bash
rsync -a --exclude agent.env --exclude donnees outils/rapports/ minidingue:workspace/mimas-rapports/
ssh minidingue 'cd ~/workspace/mimas-rapports && mkdir -p donnees/recus donnees/etat && docker compose build && docker compose up -d'
```

`agent.env` (droits 600, jamais dans le dépôt) contient `FORGEJO_TOKEN=...` : clé du compte `mimas-rapports`,
portée `write:issue`, dépôt francois/Mimas. Elle ne donne accès ni au code ni aux dépôts privés.

```bash
docker logs mimas-rapports-agent                                    # ce que l'agent a fait
docker compose run --rm agent python3 /agent.py --a-blanc           # montre les tickets sans rien envoyer
```
