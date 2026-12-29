# TermChat : manuel

TermChat est un assistant en console : tapez `mj` suivi d'une phrase, il comprend la demande et exécute la commande ou l'action. Le modèle (fichier .gguf) tourne en local, sans Ollama.

## Démarrage
- **Windows** : décompressez le ZIP, lancez `TermChat.exe`, choisissez le modèle, cliquez sur **Optimiser** puis **Enregistrer**, puis **Go mj** (ouvre la console). Tapez par exemple `mj ouvre word`.
- **Kali Linux (root)** : décompressez le ZIP, lancez `./termchat-gui`, bouton **Installer mj**, choisissez le modèle, **Optimiser**, **Enregistrer**, puis **Ouvrir un terminal mj**.

## Commandes
| Commande | Effet |
|---|---|
| `mj <phrase>` | exécute la demande (plusieurs parties possibles : « liste les fichiers et dis-moi lequel est le plus gros ») |
| `mj --stop` | décharge le modèle et arrête le service |
| `mj --oubli` | efface la mémoire des échanges |
| `mj --bulle` | essai de la bulle lumineuse (10 secondes) |
| `mj --disques` | vitesse des disques et emplacement conseillé du modèle |
| `mj --gui` / `mj --config` | ouvre l'interface / les réglages |

## La bulle
**Console TermChat** : « Go mj » (ou `mj --console` sous Windows) ouvre une console sombre avec un rail latéral : bulle animée, état de mj, boutons Console / Historique / Réglages. Clic droit : copier la sélection ou coller ; Ctrl+C interrompt la commande. Sous Linux elle utilise VTE (`sudo apt install gir1.2-vte-2.91`), sinon un terminal externe s'ouvre.

Dans une autre console, quand `mj` est lancé, un petit rond lumineux apparaît sur le bureau (fenêtre TermChat réduite si elle était ouverte). Les anneaux tournent doucement ; ils s'accélèrent quand mj travaille. Glisser : déplacer. Double-clic : rouvrir la fenêtre. Clic droit : Ouvrir / Quitter. Elle reste affichée 5 minutes après le dernier mj (réglable : `orb_minutes=` dans config.ini, 0 = jusqu'à Quitter). Désactivable dans Options. Si elle n'apparaît pas : `mj --bulle`, puis lire le journal `orb.log` du dossier de configuration (Windows : `%APPDATA%\TermChat`, Linux : `/root/.config/termchat`).

## Fermer l'application
Fermer la fenêtre arrête le service et décharge le modèle (libère la mémoire). mj le relance à la demande suivante.

## Disques et modèle
**Optimiser** règle le moteur selon la machine, puis mesure la vitesse de chaque disque. Si un autre disque est nettement plus rapide et a assez de place, TermChat propose de copier le modèle dessus (l'original n'est pas supprimé). Cliquez ensuite sur **Enregistrer**.

## Mise à jour
Boutons **Mise à jour complète** (exécutable + fichiers) ou **exécutable seul** dans l'interface.
