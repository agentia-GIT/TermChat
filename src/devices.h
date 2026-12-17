// Périphériques de la machine hôte : micro (dictée), webcam, état du service mj.
#pragma once
#include "common.h"

namespace tc {

struct Photo { int w = 0, h = 0; std::string rgb; };   // octets R,G,B ligne par ligne, du haut vers le bas

// Dictée vocale (reconnaissance de Windows, langue française si installée). Bloque jusqu'à la fin de la phrase.
bool listen(std::string & text, std::string & err);
// Prend une photo avec la première webcam.
bool takePhoto(Photo & photo, std::string & err);
// Enregistre une photo au format BMP.
bool saveBmp(const Photo & photo, const std::wstring & path);
std::wstring photoPath();

// Le service (mj.exe --serve) est-il actif ?
bool serviceRunning();
// Termine tous les autres processus mj.exe / TermChat.exe de l'utilisateur. Renvoie leur nombre.
int killOthers();

} // namespace tc
