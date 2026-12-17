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
const char * const ASSET = "TermChat-windows-x64.zip";

struct Release { std::string version, url, sha256; };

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
    HINTERNET s = WinHttpOpen(L"TermChat", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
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
    std::string token = loadToken(), body;
    int code = httpGet(HOST, LATEST, token, L"application/vnd.github+json", body, 4u << 20);
    if (code == 401 || code == 403) { message = "Jeton GitHub refusé (expiré ou sans accès au dépôt)."; return false; }
    if (code == 404) { message = "Aucune version trouvée. Dépôt privé : saisissez un jeton GitHub avec accès en lecture à TermChat."; return false; }
    if (code != 200) { message = "GitHub injoignable (code " + std::to_string(code) + ")."; return false; }
    auto j = nlohmann::json::parse(body);
    std::string tag = j.at("tag_name").get<std::string>();
    if (!tag.empty() && tag[0] == 'v') tag.erase(0, 1);
    if (!newer(tag, VERSION)) { message = std::string("TermChat est à jour (version ") + VERSION + ")."; return true; }
    for (auto & a : j.at("assets")) {
        if (a.value("name", "") != ASSET) continue;
        r.version = tag;
        r.url = a.at("url").get<std::string>();
        if (a.contains("digest") && a["digest"].is_string()) r.sha256 = a["digest"].get<std::string>();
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

inline std::vector<std::wstring> list(const std::wstring & dir) {
    std::vector<std::wstring> out;
    WIN32_FIND_DATAW d;
    HANDLE f = FindFirstFileW((dir + L"\\*").c_str(), &d);
    if (f == INVALID_HANDLE_VALUE) return out;
    do if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) out.push_back(d.cFileName);
    while (FindNextFileW(f, &d));
    FindClose(f);
    return out;
}

// Supprime les anciens fichiers laissés par la mise à jour précédente.
inline void cleanup() {
    for (auto & n : list(exeDir()))
        if (n.size() > 4 && n.compare(n.size() - 4, 4, L".old") == 0) DeleteFileW((exeDir() + L"\\" + n).c_str());
}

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

// Télécharge, vérifie l'empreinte, extrait puis remplace les fichiers (retour arrière si échec).
inline bool install(const Release & r, std::string & message) {
    const std::string prefix = "https://api.github.com/";
    if (r.url.compare(0, prefix.size(), prefix) != 0) { message = "Adresse de téléchargement inattendue."; return false; }
    std::string zip;
    int code = httpGet(HOST, widen(r.url.substr(prefix.size() - 1)), loadToken(), L"application/octet-stream", zip, 512u << 20);
    if (code != 200) { message = "Téléchargement impossible (code " + std::to_string(code) + ")."; return false; }
    if (r.sha256.empty() || sha256(zip) != r.sha256) { message = "Empreinte SHA-256 absente ou incorrecte : mise à jour annulée."; return false; }

    std::wstring dir = exeDir(), stage = dir + L"\\maj-" + std::to_wstring(GetTickCount64());
    std::wstring archive = stage + L"\\paquet.zip";
    if (!CreateDirectoryW(stage.c_str(), nullptr) || !writeFile(archive, zip)) {
        message = "Écriture impossible dans le dossier de TermChat."; return false;
    }
    wchar_t sys[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH);
    std::wstring tar = std::wstring(sys) + L"\\tar.exe";
    std::wstring cmd = L"tar.exe -xf \"" + archive + L"\" -C \"" + stage + L"\"";
    STARTUPINFOW si = {}; si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    DWORD exitCode = 1;
    if (CreateProcessW(tar.c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, stage.c_str(), &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 300000);
        GetExitCodeProcess(pi.hProcess, &exitCode);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    DeleteFileW(archive.c_str());

    std::vector<std::wstring> files = list(stage), done;
    bool ok = exitCode == 0 && GetFileAttributesW((stage + L"\\mj.exe").c_str()) != INVALID_FILE_ATTRIBUTES;
    if (ok) {
        stopService();
        for (auto & n : files) {
            std::wstring dst = dir + L"\\" + n, old = dst + L".old";
            DeleteFileW(old.c_str());
            bool existed = GetFileAttributesW(dst.c_str()) != INVALID_FILE_ATTRIBUTES;
            if (existed && !MoveFileW(dst.c_str(), old.c_str())) { ok = false; break; }
            done.push_back(n);
            if (!MoveFileW((stage + L"\\" + n).c_str(), dst.c_str())) { ok = false; break; }
        }
        if (!ok)
            for (auto & n : done) {
                std::wstring dst = dir + L"\\" + n, old = dst + L".old";
                if (GetFileAttributesW(old.c_str()) != INVALID_FILE_ATTRIBUTES)
                    MoveFileExW(old.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING);
            }
    }
    for (auto & n : list(stage)) DeleteFileW((stage + L"\\" + n).c_str());
    RemoveDirectoryW(stage.c_str());
    message = ok ? "Version " + r.version + " installée." : "Installation échouée : l'ancienne version est conservée.";
    return ok;
}

inline void restart() {
    std::wstring exe = exeDir() + L"\\TermChat.exe", cmd = L"\"" + exe + L"\"";
    STARTUPINFOW si = {}; si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    if (CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
}

}} // namespace tc::upd
