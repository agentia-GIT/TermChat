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


## 2.3.0 — voix, webcam, service, nouvelle interface

- **Saisie vocale** (case « Saisie vocale ») : `mj --voix` ou `/voix` en conversation, et bouton *Dicter* dans la fenêtre.
  Utilise la reconnaissance vocale de Windows (System.Speech, français si installé) et le micro par défaut de la machine.
- **Webcam** (case « Webcam ») : `mj --photo [question]`, ou en phrase (« prends une photo », « que vois-tu »), et bouton *Photo*.
  La photo est enregistrée dans `%APPDATA%\TermChat\photo.bmp`. Pour la faire décrire, choisir un **modèle de vision**
  comme modèle principal (ex. Qwen2-VL, Gemma 3, LLaVA) et indiquer son fichier **mmproj** dans la fenêtre.
- **Service** : la fenêtre affiche l'état du processus `mj.exe --serve`, avec *Démarrer/Arrêter le service* et
  *Fermer tous les mj.exe* (termine les processus mj.exe/TermChat.exe restés actifs).
- **Interface** : thème clair ou sombre selon Windows, cartes, interrupteurs, boutons arrondis.
- Le client accepte désormais un service lancé depuis un autre dossier (même utilisateur, mj.exe ou TermChat.exe).
