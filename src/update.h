// Mise à jour depuis les versions publiées (GitHub Releases) du dépôt privé.
#pragma once
#include "common.h"

#include <bcrypt.h>
#include <wincrypt.h>
#include <winhttp.h>

#include <nlohmann/json.hpp>

namespace tc { namespace upd {

const wchar_t * const HOST = L"api.github.com";
const wchar_t * const LATEST = L"/repos/agentia-GIT/TermChat/releases/latest";
const char * const ASSET = "TermChat.exe";                 // exécutable seul
const char * const ASSET_FULL = "TermChat-windows-x64.zip";  // paquet complet (exécutable + fichiers)

#ifndef TC_LLAMA_TAG
#define TC_LLAMA_TAG "inconnue"
#endif

struct Release { std::string version, url, sha256, fullUrl, fullSha256; };

// --------------------------------------------- jeton (chiffré par Windows) ----
inline bool saveToken(const std::string & token) {
    DATA_BLOB in = {(DWORD) token.size(), (BYTE *) token.data()}, out = {};
    if (!CryptProtectData(&in, L"TermChat", nullptr, nullptr, nullptr, 0, &out)) return false;
    bool ok = writeFile(dataPath(L"jeton.bin"), std::string((char *) out.pbData, out.cbData));
    LocalFree(out.pbData);
    return ok;
}
inline std::string loadToken() {
    std::string data;
    if (!readFile(dataPath(L"jeton.bin"), data, 65536) || data.empty()) return "";
    DATA_BLOB in = {(DWORD) data.size(), (BYTE *) &data[0]}, out = {};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, 0, &out)) return "";
    std::string t((char *) out.pbData, out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return t;
}
inline bool hasToken() { return GetFileAttributesW(dataPath(L"jeton.bin").c_str()) != INVALID_FILE_ATTRIBUTES; }

// ------------------------------------------------------------------ HTTPS ----
// GET HTTPS. Les redirections sont suivies à la main : le jeton n'est envoyé qu'à api.github.com.
inline int httpGet(std::wstring host, std::wstring path, const std::string & token, const wchar_t * accept,
                   std::string & body, size_t max) {
    HINTERNET s = WinHttpOpen(L"TermChat (https://github.com/agentia-GIT/TermChat)", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!s) return 0;
    int status = 0;
    for (int hop = 0; hop < 5; ++hop) {
        HINTERNET c = WinHttpConnect(s, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
        HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path.c_str(), nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE) : nullptr;
        std::wstring headers = std::wstring(L"Accept: ") + accept + L"\r\n";
        if (host == HOST && !token.empty()) headers += L"Authorization: Bearer " + widen(token) + L"\r\n";
        DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER, code = 0, len = sizeof code;
        std::wstring next;
        status = 0;
        if (r && WinHttpSetOption(r, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never) &&
            WinHttpSendRequest(r, headers.c_str(), (DWORD) -1, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr) &&
            WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &len, nullptr)) {
            status = (int) code;
            if (code >= 300 && code < 400) {
                wchar_t loc[8192]; DWORD n = sizeof loc;
                if (WinHttpQueryHeaders(r, WINHTTP_QUERY_LOCATION, nullptr, loc, &n, nullptr)) next = loc;
            } else {
                body.clear();
                char buf[65536]; DWORD n = 0;
                BOOL ok;
                while ((ok = WinHttpReadData(r, buf, sizeof buf, &n)) && n && body.size() <= max) body.append(buf, n);
                if (!ok || body.size() > max) status = 0;
            }
        }
        if (r) WinHttpCloseHandle(r);
        if (c) WinHttpCloseHandle(c);
        if (next.empty()) break;
        URL_COMPONENTS u = {};
        u.dwStructSize = sizeof u;
        u.dwHostNameLength = u.dwUrlPathLength = u.dwExtraInfoLength = (DWORD) -1;
        if (!WinHttpCrackUrl(next.c_str(), 0, 0, &u) || u.nScheme != INTERNET_SCHEME_HTTPS) { status = 0; break; }
        host.assign(u.lpszHostName, u.dwHostNameLength);
        path = std::wstring(u.lpszUrlPath, u.dwUrlPathLength) + std::wstring(u.lpszExtraInfo, u.dwExtraInfoLength);
    }
    WinHttpCloseHandle(s);
    return status;
}

inline bool newer(const std::string & a, const std::string & b) {
    int x[3] = {0, 0, 0}, y[3] = {0, 0, 0};
    sscanf(a.c_str(), "%d.%d.%d", x, x + 1, x + 2);
    sscanf(b.c_str(), "%d.%d.%d", y, y + 1, y + 2);
    return std::lexicographical_compare(y, y + 3, x, x + 3);
}

// Renvoie true si la vérification a abouti ; r.version reste vide si tout est à jour.
inline bool check(Release & r, std::string & message) {
    std::string body;       // dépôt public : aucun jeton nécessaire
    int code = httpGet(HOST, LATEST, "", L"application/vnd.github+json", body, 4u << 20);
    if (code == 403 || code == 429) { message = "GitHub limite temporairement les requêtes : réessayez dans quelques minutes."; return false; }
    if (code == 404) { message = "Aucune version publiée trouvée sur GitHub."; return false; }
    if (code != 200) { message = "GitHub injoignable (code " + std::to_string(code) + ")."; return false; }
    auto j = nlohmann::json::parse(body);
    std::string tag = j.at("tag_name").get<std::string>();
    if (!tag.empty() && tag[0] == 'v') tag.erase(0, 1);
    if (!newer(tag, VERSION)) { message = std::string("TermChat est à jour (version ") + VERSION + ")."; return true; }
    for (auto & a : j.at("assets")) {
        std::string name = a.value("name", "");
        std::string digest = a.contains("digest") && a["digest"].is_string() ? a["digest"].get<std::string>() : "";
        if (name == ASSET) { r.url = a.at("url").get<std::string>(); r.sha256 = digest; }
        else if (name == ASSET_FULL) { r.fullUrl = a.at("url").get<std::string>(); r.fullSha256 = digest; }
    }
    if (!r.url.empty()) {
        r.version = tag;
        message = "Version " + tag + " disponible.";
        return true;
    }
    message = "La version " + tag + " ne contient pas encore le paquet Windows.";
    return false;
}

inline std::string sha256(const std::string & data) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    unsigned char h[32];
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) return "";
    bool ok = !BCryptHash(alg, nullptr, 0, (PUCHAR) data.data(), (ULONG) data.size(), h, sizeof h);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (!ok) return "";
    std::string s = "sha256:";
    char b[3];
    for (unsigned char c : h) { snprintf(b, sizeof b, "%02x", c); s += b; }
    return s;
}

// Supprime l'ancien exécutable laissé par la mise à jour précédente.
inline void cleanup() { DeleteFileW((exePath() + L".old").c_str()); }

inline void stopService() {
    std::string err;
    HANDLE h = connectServer(false, err);
    if (h == INVALID_HANDLE_VALUE) return;
    sendFrame(h, 'X');
    char t; std::string s;
    recvFrame(h, t, s);
    CloseHandle(h);
    Sleep(1000);
}

// Télécharge un fichier de la release et vérifie son empreinte SHA-256.
inline bool download(const std::string & url, const std::string & sha, std::string & data, std::string & message) {
    const std::string prefix = "https://api.github.com/";
    if (url.compare(0, prefix.size(), prefix) != 0) { message = "Adresse de téléchargement inattendue."; return false; }
    int code = httpGet(HOST, widen(url.substr(prefix.size() - 1)), "", L"application/octet-stream", data, 512u << 20);
    if (code != 200) { message = "Téléchargement impossible (code " + std::to_string(code) + ")."; return false; }
    if (sha.empty() || sha256(data) != sha) { message = "Empreinte SHA-256 absente ou incorrecte : mise à jour annulée."; return false; }
    return true;
}

// Décompresse un zip avec tar.exe (fourni par Windows 10 et 11) dans un dossier vide.
inline bool unzipTo(const std::wstring & zip, const std::wstring & dir) {
    wchar_t sys[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH);
    std::wstring tar = std::wstring(sys) + L"\\tar.exe", cmd = L"\"" + tar + L"\" -xf \"" + zip + L"\" -C \"" + dir + L"\"";
    STARTUPINFOW si = {}; si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(tar.c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return false;
    WaitForSingleObject(pi.hProcess, 120000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return code == 0;
}

// Remplace l'exécutable en cours (retour arrière si échec).
inline bool replaceSelf(const std::string & exe, std::string & message) {
    std::wstring self = exePath(), fresh = self + L".new", old = self + L".old";
    if (!writeFile(fresh, exe)) { message = "Écriture impossible dans le dossier de TermChat."; return false; }
    stopService();
    DeleteFileW(old.c_str());
    bool ok = MoveFileW(self.c_str(), old.c_str()) != 0;
    if (ok && !MoveFileW(fresh.c_str(), self.c_str())) {
        MoveFileW(old.c_str(), self.c_str());
        ok = false;
    }
    if (!ok) DeleteFileW(fresh.c_str());
    return ok;
}

// Compare les composants tiers intégrés (voir composants.json) à la dernière version de leur fournisseur.
inline std::string componentsReport() {
    std::string body;
    int code = httpGet(HOST, L"/repos/ggml-org/llama.cpp/releases/latest", "", L"application/vnd.github+json", body, 4u << 20);
    std::string mine = TC_LLAMA_TAG, line = "Composant llama.cpp (moteur) : " + mine + " intégré. ";
    if (code != 200) return line + "Version du fournisseur : non vérifiable pour l'instant.";
    auto j = nlohmann::json::parse(body, nullptr, false);
    if (!j.is_object() || !j.contains("tag_name") || !j["tag_name"].is_string()) return line + "Réponse du fournisseur inattendue.";
    std::string up = j["tag_name"].get<std::string>();
    if (up == mine) return line + "C'est la dernière version du fournisseur.";
    int a = atoi(mine.c_str() + (mine.size() && mine[0] == 'b')), b = atoi(up.c_str() + (up.size() && up[0] == 'b'));
    if (b > a) return line + "Le fournisseur propose " + up + " : elle sera intégrée dans une prochaine version de TermChat, "
                       "après un test de compilation Windows et Linux (le moteur est dans l'exécutable).";
    return line + "Le fournisseur indique " + up + ".";
}

// Fichiers des anciennes versions 1.x (DLL du moteur), désormais inutiles : le moteur est dans l'exécutable.
inline void removeObsolete(const std::wstring & dir) {
    for (const wchar_t * pattern : {L"ggml*.dll", L"libllama*.dll", L"libstdc++-6.dll", L"libgcc_s_seh-1.dll",
                                    L"libwinpthread-1.dll", L"install.cmd"}) {
        WIN32_FIND_DATAW d;
        HANDLE f = FindFirstFileW((dir + L"\\" + pattern).c_str(), &d);
        if (f == INVALID_HANDLE_VALUE) continue;
        do DeleteFileW((dir + L"\\" + d.cFileName).c_str()); while (FindNextFileW(f, &d));
        FindClose(f);
    }
}

// full = false : seul l'exécutable est remplacé. full = true : tout le paquet (exécutable + fichiers d'accompagnement).
inline bool install(const Release & r, bool full, std::string & message) {
    std::string data;
    if (!full) {
        if (!download(r.url, r.sha256, data, message)) return false;
        if (data.compare(0, 2, "MZ") != 0) { message = "Fichier téléchargé invalide."; return false; }
        bool ok = replaceSelf(data, message);
        message = ok ? "Exécutable " + r.version + " installé." : "Installation échouée : l'ancienne version est conservée.";
        return ok;
    }
    if (r.fullUrl.empty()) { message = "Cette version ne contient pas de paquet complet."; return false; }
    if (!download(r.fullUrl, r.fullSha256, data, message)) return false;
    if (data.compare(0, 2, "PK") != 0) { message = "Paquet téléchargé invalide."; return false; }
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring work = std::wstring(tmp) + L"TermChat-maj-" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(work.c_str(), nullptr);
    std::wstring dest = work + L"\\fichiers", zip = work + L"\\paquet.zip";
    CreateDirectoryW(dest.c_str(), nullptr);
    bool ok = writeFile(zip, data) && unzipTo(zip, dest);
    std::string exe;
    ok = ok && readFile(dest + L"\\TermChat.exe", exe, 512u << 20) && exe.compare(0, 2, "MZ") == 0;
    if (!ok) { message = "Paquet complet illisible : mise à jour annulée."; }
    else {
        ok = replaceSelf(exe, message);
        if (ok) removeObsolete(exeDir());
        if (ok) {       // fichiers d'accompagnement (documentation...) à côté de l'exécutable
            WIN32_FIND_DATAW d;
            HANDLE f = FindFirstFileW((dest + L"\\*").c_str(), &d);
            if (f != INVALID_HANDLE_VALUE) {
                do {
                    std::wstring n = d.cFileName;
                    if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || n == L"TermChat.exe") continue;
                    CopyFileW((dest + L"\\" + n).c_str(), (exeDir() + L"\\" + n).c_str(), FALSE);
                } while (FindNextFileW(f, &d));
                FindClose(f);
            }
        }
        message = ok ? "Mise à jour complète " + r.version + " installée." : "Installation échouée : l'ancienne version est conservée.";
    }
    // nettoyage du dossier temporaire
    DeleteFileW(zip.c_str());
    DeleteFileW((dest + L"\\TermChat.exe").c_str());
    WIN32_FIND_DATAW d;
    HANDLE f = FindFirstFileW((dest + L"\\*").c_str(), &d);
    if (f != INVALID_HANDLE_VALUE) {
        do if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileW((dest + L"\\" + d.cFileName).c_str()); while (FindNextFileW(f, &d));
        FindClose(f);
    }
    RemoveDirectoryW(dest.c_str());
    RemoveDirectoryW(work.c_str());
    return ok;
}

// Relance la fenêtre depuis le même chemin (mémorisé avant le renommage).
inline void restart(const std::wstring & exe) {
    std::wstring cmd = L"\"" + exe + L"\" --gui";
    STARTUPINFOW si = {}; si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    if (CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
}

// ----------------------------------------------- installation de "mj" ----
// Ajoute le dossier au PATH de l'utilisateur, sans toucher au PATH système.
inline bool addToUserPath(const std::wstring & dir) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Environment", 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &key)) return false;
    DWORD type = REG_EXPAND_SZ, size = 0;
    std::wstring path;
    LONG q = RegQueryValueExW(key, L"Path", nullptr, &type, nullptr, &size);
    if (q == ERROR_SUCCESS && size) {
        path.resize(size / sizeof(wchar_t));
        q = RegQueryValueExW(key, L"Path", nullptr, &type, (BYTE *) &path[0], &size);
        path.resize(wcslen(path.c_str()));
    }
    bool ok = q == ERROR_SUCCESS || q == ERROR_FILE_NOT_FOUND;    // ne jamais écraser un PATH illisible
    if (q == ERROR_FILE_NOT_FOUND) type = REG_EXPAND_SZ;
    if (ok) {
        std::wstring all = L";" + path + L";", wanted = L";" + dir + L";";
        for (auto & c : all) c = towlower(c);
        for (auto & c : wanted) c = towlower(c);
        if (all.find(wanted) == std::wstring::npos) {
            if (!path.empty() && path.back() != L';') path += L';';
            path += dir;
            ok = !RegSetValueExW(key, L"Path", 0, type, (const BYTE *) path.c_str(), (DWORD) ((path.size() + 1) * sizeof(wchar_t)));
            DWORD_PTR unused;
            SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM) L"Environment", SMTO_ABORTIFHUNG, 3000, &unused);
        }
    }
    RegCloseKey(key);
    return ok;
}

// Deux fichiers de même taille et même date : la copie installée est déjà à jour.
inline bool sameFileStamp(const std::wstring & a, const std::wstring & b) {
    WIN32_FILE_ATTRIBUTE_DATA x, y;
    if (!GetFileAttributesExW(a.c_str(), GetFileExInfoStandard, &x) || !GetFileAttributesExW(b.c_str(), GetFileExInfoStandard, &y)) return false;
    return x.nFileSizeLow == y.nFileSizeLow && x.nFileSizeHigh == y.nFileSizeHigh && CompareFileTime(&x.ftLastWriteTime, &y.ftLastWriteTime) == 0;
}

inline bool installCommand(std::string & message) {
    std::wstring dir = installDir(), target = dir + L"\\mj.exe", self = exePath();
    CreateDirectoryW((dir.substr(0, dir.find_last_of(L'\\'))).c_str(), nullptr);
    CreateDirectoryW(dir.c_str(), nullptr);
    if (!samePath(self, target) && !sameFileStamp(self, target)) {
        stopService();
        std::wstring old = target + L".old";
        DeleteFileW(old.c_str());
        MoveFileW(target.c_str(), old.c_str());          // peut être en cours d'utilisation
        if (!CopyFileW(self.c_str(), target.c_str(), FALSE)) {
            MoveFileW(old.c_str(), target.c_str());
            message = "Copie impossible vers " + narrow(dir); return false;
        }
        DeleteFileW(old.c_str());
        // fichiers des versions 1.x, devenus inutiles
        for (const wchar_t * pattern : {L"ggml*.dll", L"libllama*.dll", L"libstdc++-6.dll", L"libgcc_s_seh-1.dll",
                                        L"libwinpthread-1.dll", L"TermChat.exe", L"install.cmd"}) {
            WIN32_FIND_DATAW d;
            HANDLE f = FindFirstFileW((dir + L"\\" + pattern).c_str(), &d);
            if (f == INVALID_HANDLE_VALUE) continue;
            do DeleteFileW((dir + L"\\" + d.cFileName).c_str()); while (FindNextFileW(f, &d));
            FindClose(f);
        }
    }
    if (!addToUserPath(dir)) { message = "mj copié, mais le PATH n'a pas pu être modifié : ajoutez " + narrow(dir); return false; }
    message = "Commande mj installée. Ouvrez une NOUVELLE invite de commandes.";
    return true;
}

}} // namespace tc::upd
