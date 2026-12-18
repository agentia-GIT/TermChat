// Périphériques de la machine hôte : micro (dictée), webcam, état du service mj.
#pragma once
#include "common.h"

namespace tc {

// Dictée vocale (reconnaissance de Windows, langue française si installée). Bloque jusqu'à la fin de la phrase.
bool listen(std::string & text, std::string & err);

// Caractéristiques de la machine, pour proposer des réglages adaptés.
struct Machine { int cores = 0; unsigned long long ramMB = 0, freeRamMB = 0, vramMB = 0; std::string gpu; };
Machine probeMachine();
// Adapte la configuration (couches GPU, contexte, longueur, mémoire) à la machine et au modèle. Renvoie un compte rendu.
std::string optimize(Config & c, const Machine & m);

// Le service (mj.exe --serve) est-il actif ?
bool serviceRunning();
// Termine tous les autres processus mj.exe / TermChat.exe de l'utilisateur. Renvoie leur nombre.
int killOthers();

} // namespace tc
