# TermChat

Assistant local pour l'invite de commandes Windows. Le programme charge lui-même un modèle **GGUF**
avec llama.cpp intégré : ni Ollama, ni serveur web, ni passerelle.

## Installation
Un seul fichier : `TermChat.exe` (page *Releases*, seul ou dans le zip). Il a deux parties :
- **les paramètres** : double-cliquer dessus, choisir le `.gguf`, tester, puis **Installer la commande mj** ;
- **la console** : ouvrir une nouvelle invite de commandes et taper `mj`.

L'installation copie le fichier en `%LOCALAPPDATA%\Programs\TermChat\mj.exe` et ajoute ce dossier au PATH utilisateur.
Windows 10/11 x64, processeur avec AVX2. GPU via Vulkan si le pilote le fournit.

## Utilisation
| Commande | Effet |
|---|---|
| `mj quel est mon adresse IP` | commande exécutée, ou réponse à la question |
| `mj` | conversation |
| `type log.txt \| mj explique` | analyse d'un texte (aucune commande exécutée) |
| `mj --config` | réglages, test, mises à jour |
| `mj --oubli` / `--stop` / `--status` | mémoire, déchargement, état |

Mettre la phrase entre guillemets si elle contient `| & < > ^`.
Les commandes s'exécutent dans un `cmd` enfant : `cd` ou `set` ne modifient pas la fenêtre courante.

## Demandes instantanées et base
`ouvre ...`, `va dans ...`, `remonte`, `recherche ...`, `météo ...` sont traitées sans le modèle.
Les commandes réussies proposées par le modèle sont notées dans `termchat-base.json` (à côté de l'exécutable)
et rejouées directement. `mj --base` l'ouvre, `mj --faux` oublie la dernière.

**Sans garde-fou** (coché par défaut) : toute commande proposée est exécutée sans confirmation, y compris
destructrice. Décocher pour retrouver les confirmations.

## Applications et web
`mj ouvre <application>` cherche dans le menu Démarrer. `mj cherche sur internet ...` ouvre duck.ai.
Une question factuelle peut être résumée depuis Wikipédia (sources affichées) ; ces textes ne déclenchent jamais de commande.
Le programme ne pilote pas l'intérieur d'une application ni d'un site (clics, formulaires).

## Exécution
Les commandes sans risque (navigation, consultation, applications courantes) s'exécutent aussitôt.
Les autres demandent `o`, les commandes sensibles `oui`. La case *Exécuter aussitôt* désactive l'automatisme.
Depuis `cmd`, un `cd` est saisi dans la fenêtre pour qu'il reste actif.

## Mémoire
- **Modèle chargé (min)** : le modèle reste en RAM/VRAM, les questions suivantes partent sans rechargement.
- **Mémoire (échanges)** : nombre de questions/réponses retenues entre deux appels `mj` (0 = aucune).
- Le début de conversation déjà calculé est réutilisé quand le modèle le permet.

La mémoire est un fichier non chiffré : `%APPDATA%\TermChat\memoire.dat`.

## Mise à jour
Bouton **Vérifier / Mettre à jour**. Le dépôt étant privé, créer un jeton GitHub *fine-grained*
limité à ce dépôt, permission **Contents : Read-only**, et le saisir une fois dans la fenêtre
(il est chiffré avec la protection Windows du compte). L'archive est vérifiée par SHA-256.

## Publier une version
Modifier `VERSION` (ex. `1.0.1`) et pousser sur `main` : GitHub Actions compile et publie.

## Compiler
`./build.sh` sur Ubuntu 24.04 (paquets listés en tête du script).


## 2.8.0 — interface graphique Linux

- `termchat-gui` (GTK 3, Python) : mêmes sections que Windows — Console (installer mj, ouvrir un terminal mj, commandes mj), Modèle (fichier .gguf, Optimiser, réglages), Options, Enregistrement, Mise à jour (complète, exécutable seul, composants), Test de chat, mode clair/sombre, infos-bulles.
- Remplace l'usage manuel de `install.sh` et `termchat.sh` : le bouton « Installer mj » les appelle, le bouton « Ouvrir un terminal mj » ouvre un terminal prêt.
- Lancement : `./termchat-gui`, `mj --gui`, `mj-gui` ou le menu des applications. L'interface se relance en root (pkexec ou sudo).
- Prérequis : `python3-gi` et `gir1.2-gtk-3.0` (présents sur Kali).

## 2.7.1 — demandes en plusieurs parties

- Une phrase comme « analyse le dossier X et dis-moi comment l'optimiser » est découpée en parties traitées une par une.
- La sortie de la commande est affichée puis donnée au modèle, qui la commente en texte (aucune commande n'est exécutée pendant le commentaire).
- Une commande déjà lancée n'est jamais relancée : le modèle doit répondre à partir des résultats déjà obtenus.
- Les résultats restent dans la mémoire de conversation : « à quoi sert ce programme ? » peut s'appuyer dessus.

## 2.6.0 — version Kali Linux, mise à jour complète ou exécutable seul

- **Windows** : deux boutons de mise à jour, *Mise à jour complète* (paquet `TermChat-windows-x64.zip` : exécutable + fichiers) et *Exécutable seulement* (`TermChat.exe`). Empreinte SHA-256 vérifiée dans les deux cas.
- **Kali Linux (mode root)** : `TermChat-linux-x64.zip` = exécutable `mj` + `install.sh` + fonction shell + documentation. Installation : `sudo ./install.sh`, puis `mj --config`. Le service qui garde le modèle écoute sur `/run/termchat.sock` (root uniquement). Mises à jour : `mj --maj` (complète) ou `mj --maj-exe` (exécutable seul). Voir `linux/` pour les sources.

## 2.5.0 — dépôt public, thème, aide intégrée

- Dépôt public : la mise à jour n'a plus besoin de jeton GitHub (le champ a disparu).
- Bouton **Mode clair / Mode sombre** (section Options), choix conservé.
- Section **Console** placée en haut à droite, avec le bouton **Commandes mj** : fenêtre qui liste les commandes de base (`mj --oubli`, `--status`, `--stop`...) avec une phrase d'explication.

## 2.4.1 — l’assistant répond lui-même

Le modèle répond directement aux questions générales et exécute les commandes locales (heure, date, dossiers) ; la recherche web ou la documentation Microsoft n’est utilisée que si vous la demandez, avec repli sur une réponse directe. `date` et `time` ne bloquent plus la console.

## 2.4.0 — assistant en console, sections claires, infobulles

TermChat est un **assistant en console** : on tape `mj` suivi d'une phrase, il comprend la demande et **exécute la commande ou l'action** (application, commande locale, web).

- **Go mj** (remplace « Installer la commande ») : installe/met à jour la commande `mj` si besoin puis ouvre directement la console.
- **Optimiser** (section Modèle) : analyse l'ordinateur (RAM, carte graphique via DXGI, cœurs) et le modèle choisi (fichier GGUF) puis règle couches GPU, contexte, longueur de réponse, mémoire et durée de chargement. Rien n'est enregistré avant d'avoir cliqué sur *Enregistrer*.
- **Documentation Microsoft** (learn.microsoft.com) remplace Wikipédia pour les questions techniques ; les recherches générales restent sur duck.ai.
- Sections distinctes : Modèle, Options, Gestion du modèle (Enregistrer / Décharger / Effacer la mémoire, chacun expliqué), Console, Mises à jour, Test de conversation.
- **Infobulles** sur tous les éléments de la fenêtre.
- La webcam et la gestion d'image ont été retirées ; la saisie vocale est conservée.
