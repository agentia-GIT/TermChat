# TermChat : historique des versions

## 2.12.1 (2026-12-29)
- Linux : plus de bulle isolée sur le bureau quand la console TermChat est ouverte (mj n'en lance plus dans cette console).
- Linux : lanceur sans terminal « TermChat » (menu des applications, épinglable dans le dock/la barre) avec icône propre ; il ouvre directement la console (`termchat-gui --console`), action « Réglages » au clic droit.

## 2.12.0 (2026-12-29)
- Console TermChat intégrée (design « rail latéral ») : « Go mj » (Windows) et « Ouvrir un terminal mj » (Linux, VTE) ouvrent une fenêtre sombre dont la bulle animée fait partie (en haut du rail), avec l'état (En attente / En cours / mj travaille) et trois boutons : Console, Historique des commandes, Réglages. La fenêtre de réglages se masque à l'ouverture et revient à la fermeture. `mj --console` (Windows) l'ouvre directement.
- Windows : sélection/copie (clic droit : copier ou coller), Ctrl+C interrompt la commande en cours, historique (flèches), défilement, cd, changement de lecteur, set, cls, exit. mj y fonctionne en ligne et en conversation, et les commandes proposées sont exécutées. Programmes exigeant un vrai terminal (éditeurs plein écran, ssh interactif) : utiliser une console classique.
- Linux : repli automatique sur un terminal externe si VTE (gir1.2-vte-2.91) est absent.
- L'option « Bulle lumineuse » ne concerne plus que mj lancé dans une autre console.

## 2.11.0 (2026-12-29)
- « Go mj » (Windows) et « Ouvrir un terminal mj » (Linux) : la fenêtre de réglages disparaît et la bulle apparaît tant que la console TermChat est ouverte ; à la fermeture de la console, la bulle disparaît et la fenêtre revient. Double-clic sur la bulle : rouvre la fenêtre. Option : « Bulle lumineuse à la place de la fenêtre ».
- Rappel : un mj lancé dans une autre console fait toujours apparaître la bulle (5 minutes après le dernier mj, `orb_minutes`).

## 2.10.0 (2026-12-29)
- Bulle lumineuse indépendante de la fenêtre (lancée par mj), détection des mj administrateur, journal orb.log, essai `mj --bulle`.
- Réponses directes aux questions « quelle année / quel jour / quelle heure » (sans modèle). Bulle affichée 5 minutes après le dernier mj (`orb_minutes`).
- Fermer la fenêtre (ou Quitter dans la bulle) arrête le service.
- Test de vitesse des disques dans « Optimiser » et `mj --disques` : conseil et copie du modèle sur le disque le plus rapide.
- Linux : version affichée dans l'interface.

## 2.9.0 (2026-12-29)
- Bulle lumineuse (fenêtre réduite en rond déplaçable, anneaux qui tournent quand mj travaille).

## 2.8.0
- Interface graphique Linux (GTK) : installation, terminal, modèle, options, mise à jour, test.

## 2.7.1
- Demandes en plusieurs parties : exécution puis commentaire du résultat par le modèle.

## 2.7.0
- composants.json, licence du moteur, rapport des composants, nettoyage des fichiers 1.x.

## 2.6.0
- Version Kali Linux (root), mise à jour complète ou exécutable seul.
