// TermChat - éléments partagés : configuration, UTF-8, tube nommé, client.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <sddl.h>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

namespace tc {

#ifndef TC_VERSION
#define TC_VERSION "0.0.0"
#endif
inline const char * VERSION = TC_VERSION;

// ---------------------------------------------------------------- texte ----
inline std::wstring widen(const std::string & s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int) s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int) s.size(), &w[0], n);
    return w;
}
inline std::string narrow(const std::wstring & w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int) w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int) w.size(), &s[0], n, nullptr, nullptr);
    return s;
}
inline std::string trim(const std::string & s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
// Supprime les caractères de contrôle (ex. séquences d'échappement ANSI) produits par le modèle.
inline std::string sanitize(const std::string & s) {
    std::string out;
    for (unsigned char c : s)
        if (c >= 32 ? c != 127 : (c == '\n' || c == '\t')) out += (char) c;
    return out;
}

inline std::wstring exeDir() {
    wchar_t p[32768];
    GetModuleFileNameW(nullptr, p, 32768);
    std::wstring s = p;
    return s.substr(0, s.find_last_of(L"\\/"));
}

// -------------------------------------------------------- configuration ----
struct Config {
    std::string model;            // chemin du fichier .gguf
    int   gpu_layers   = 99;      // 0 = processeur seul
    int   ctx          = 4096;
    int   max_tokens   = 1024;
    float temperature  = 0.3f;
    int   keep_minutes = 0;       // durée de maintien du modèle en mémoire (0 = toujours)
    int   no_guard     = 1;       // exécute tout sans confirmation
    int   preload      = 0;       // charge le modèle à l'ouverture de la session Windows
    int   memory       = 10;      // échanges mémorisés d'un appel à l'autre (0 = aucune mémoire)
    int   auto_run     = 1;       // exécute sans demander les commandes sans risque
    int   web          = 1;       // autorise Wikipédia et la recherche dans le navigateur
    int   voice        = 0;       // saisie vocale (micro de cet ordinateur)
    int   webcam       = 0;       // webcam + analyse d'image
    std::string mmproj;           // projecteur de vision (.gguf) associé au modèle
    std::string system;           // consignes supplémentaires
};

inline std::wstring configPath() {
    wchar_t base[32768];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", base, 32768);
    std::wstring dir = (n ? std::wstring(base) : exeDir()) + L"\\TermChat";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\config.ini";
}

inline Config loadConfig() {
    Config c;
    HANDLE f = CreateFileW(configPath().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return c;
    std::string data;
    char buf[4096]; DWORD got = 0;
    while (ReadFile(f, buf, sizeof buf, &got, nullptr) && got && data.size() < 65536) data.append(buf, got);
    CloseHandle(f);
    size_t pos = 0;
    while (pos < data.size()) {
        size_t end = data.find('\n', pos);
        if (end == std::string::npos) end = data.size();
        std::string line = data.substr(pos, end - pos);
        pos = end + 1;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        auto num = [&](int lo, int hi, int def) {
            char * e = nullptr; long x = strtol(v.c_str(), &e, 10);
            return (e == v.c_str() || x < lo || x > hi) ? def : (int) x;
        };
        if      (k == "model")        c.model = v;
        else if (k == "gpu_layers")   c.gpu_layers = num(0, 999, c.gpu_layers);
        else if (k == "ctx")          c.ctx = num(512, 262144, c.ctx);
        else if (k == "max_tokens")   c.max_tokens = num(16, 65536, c.max_tokens);
        else if (k == "temperature")  c.temperature = std::max(0.0f, std::min(2.0f, (float) atof(v.c_str())));
        else if (k == "keep")         c.keep_minutes = num(0, 1440, c.keep_minutes);
        else if (k == "no_guard")     c.no_guard = num(0, 1, c.no_guard);
        else if (k == "preload")      c.preload = num(0, 1, c.preload);
        else if (k == "memory")       c.memory = num(0, 200, c.memory);
        else if (k == "auto_run")     c.auto_run = num(0, 1, c.auto_run);
        else if (k == "web")          c.web = num(0, 1, c.web);
        else if (k == "voice")        c.voice = num(0, 1, c.voice);
        else if (k == "webcam")       c.webcam = num(0, 1, c.webcam);
        else if (k == "mmproj")       c.mmproj = v;
        else if (k == "system")       c.system = v;
    }
    return c;
}

inline bool saveConfig(const Config & c) {
    std::string d = "model=" + c.model + "\r\ngpu_layers=" + std::to_string(c.gpu_layers) +
        "\r\nctx=" + std::to_string(c.ctx) + "\r\nmax_tokens=" + std::to_string(c.max_tokens) +
        "\r\ntemperature=" + std::to_string(c.temperature) + "\r\nkeep=" + std::to_string(c.keep_minutes) +
        "\r\nno_guard=" + std::to_string(c.no_guard) + "\r\npreload=" + std::to_string(c.preload) +
        "\r\nmemory=" + std::to_string(c.memory) + "\r\nauto_run=" + std::to_string(c.auto_run) + "\r\nweb=" + std::to_string(c.web) + "\r\nvoice=" + std::to_string(c.voice) +
        "\r\nwebcam=" + std::to_string(c.webcam) + "\r\nmmproj=" + c.mmproj + "\r\nsystem=" + c.system + "\r\n";
    HANDLE f = CreateFileW(configPath().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD w = 0;
    bool ok = WriteFile(f, d.data(), (DWORD) d.size(), &w, nullptr) && w == d.size();
    CloseHandle(f);
    return ok;
}

// ------------------------------------------------------------ protocole ----
// Trame : [longueur u32][type u8][données]
//   client -> serveur : 'Q' question, 'V' image + question, 'L' charger le modèle, 'X' arrêt, 'I' état
//   serveur -> client : 'S' information, 'T' texte, 'K' en cours, 'E' erreur, 'D' terminé
struct Message { std::string role, content; };

const uint32_t MAX_FRAME = 4u * 1024 * 1024;

inline bool writeAll(HANDLE h, const char * p, size_t n) {
    while (n) { DWORD w = 0; if (!WriteFile(h, p, (DWORD) n, &w, nullptr) || !w) return false; p += w; n -= w; }
    return true;
}
inline bool readAll(HANDLE h, char * p, size_t n) {
    while (n) { DWORD r = 0; if (!ReadFile(h, p, (DWORD) n, &r, nullptr) || !r) return false; p += r; n -= r; }
    return true;
}
inline bool sendFrame(HANDLE h, char type, const std::string & s = "") {
    if (s.size() > MAX_FRAME) return false;
    uint32_t len = (uint32_t) s.size();
    std::string b((const char *) &len, 4);
    b += type; b += s;
    return writeAll(h, b.data(), b.size());
}
inline bool recvFrame(HANDLE h, char & type, std::string & s) {
    uint32_t len = 0;
    if (!readAll(h, (char *) &len, 4) || len > MAX_FRAME || !readAll(h, &type, 1)) return false;
    s.assign(len, 0);
    return len == 0 || readAll(h, &s[0], len);
}
inline std::string encodeMessages(const std::string & cwd, const std::vector<Message> & msgs) {
    auto clean = [](std::string s) { s.erase(std::remove(s.begin(), s.end(), '\0'), s.end()); return s; };
    std::string out = clean(cwd) + '\0';
    for (auto & m : msgs) out += m.role + '\0' + clean(m.content) + '\0';
    return out;
}
inline void decodeMessages(const std::string & in, std::string & cwd, std::vector<Message> & msgs) {
    std::vector<std::string> parts;
    size_t pos = 0, end;
    while ((end = in.find('\0', pos)) != std::string::npos) { parts.push_back(in.substr(pos, end - pos)); pos = end + 1; }
    if (!parts.empty()) cwd = parts[0];
    for (size_t i = 1; i + 1 < parts.size(); i += 2) msgs.push_back({parts[i], parts[i + 1]});
}

// -------------------------------------------------------------- mémoire ----
inline std::wstring dataPath(const wchar_t * name) {
    std::wstring p = configPath();
    return p.substr(0, p.find_last_of(L'\\') + 1) + name;
}
inline bool readFile(const std::wstring & path, std::string & out, size_t max) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    char buf[65536]; DWORD n = 0;
    out.clear();
    while (ReadFile(f, buf, sizeof buf, &n, nullptr) && n && out.size() <= max) out.append(buf, n);
    CloseHandle(f);
    return out.size() <= max;
}
// Écriture via un fichier temporaire : jamais de fichier à moitié écrit.
inline bool writeFile(const std::wstring & path, const std::string & data) {
    std::wstring tmp = path + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    bool ok = writeAll(f, data.data(), data.size());
    CloseHandle(f);
    ok = ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
    if (!ok) DeleteFileW(tmp.c_str());
    return ok;
}
inline std::vector<Message> loadMemory() {
    std::string data, unused;
    std::vector<Message> m;
    if (readFile(dataPath(L"memoire.dat"), data, MAX_FRAME / 2)) decodeMessages(data, unused, m);
    return m;
}
// Ne conserve que les "keep" derniers échanges ; les très longs textes sont raccourcis.
inline void saveMemory(std::vector<Message> m, int keep) {
    if (keep <= 0) { DeleteFileW(dataPath(L"memoire.dat").c_str()); return; }
    if (m.size() > (size_t) keep * 2) m.erase(m.begin(), m.end() - (size_t) keep * 2);
    for (auto & x : m)
        if (x.content.size() > 4000) {
            size_t n = 4000;
            while (n && (x.content[n] & 0xC0) == 0x80) --n;
            x.content = x.content.substr(0, n) + " [...]";
        }
    while (!m.empty() && encodeMessages("", m).size() > MAX_FRAME / 4) m.erase(m.begin(), m.begin() + std::min<size_t>(2, m.size()));
    writeFile(dataPath(L"memoire.dat"), encodeMessages("", m));
}

inline std::wstring pipeName() {
    wchar_t user[257]; DWORD n = 257;
    if (!GetUserNameW(user, &n)) user[0] = 0;
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    return L"\\\\.\\pipe\\TermChat-" + std::wstring(user) + L"-" + std::to_wstring(session);
}

// --------------------------------------------------------------- client ----
inline std::wstring exePath() {
    wchar_t p[32768];
    GetModuleFileNameW(nullptr, p, 32768);
    return p;
}
// Emplacement de la commande "mj" une fois installée.
inline std::wstring installDir() {
    wchar_t base[32768];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, 32768);
    return (n ? std::wstring(base) : exeDir()) + L"\\Programs\\TermChat";
}
inline bool samePath(const std::wstring & a, const std::wstring & b) {
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}

// N'accepte que notre propre service : même utilisateur, et programme TermChat/mj
// (le service peut avoir été lancé depuis un autre dossier, p. ex. la fenêtre de réglages).
inline bool sameUserSid(HANDLE process) {
    HANDLE t1 = nullptr, t2 = nullptr;
    char b1[256], b2[256]; DWORD l = 0;
    bool ok = false;
    if (OpenProcessToken(process, TOKEN_QUERY, &t1) && OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t2) &&
        GetTokenInformation(t1, TokenUser, b1, sizeof b1, &l) && GetTokenInformation(t2, TokenUser, b2, sizeof b2, &l))
        ok = EqualSid(((TOKEN_USER *) b1)->User.Sid, ((TOKEN_USER *) b2)->User.Sid) != 0;
    if (t1) CloseHandle(t1);
    if (t2) CloseHandle(t2);
    return ok;
}
inline bool trustedServer(HANDLE pipe) {
    ULONG pid = 0;
    if (!GetNamedPipeServerProcessId(pipe, &pid)) return false;
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return false;
    wchar_t path[32768]; DWORD n = 32768;
    bool ok = QueryFullProcessImageNameW(p, 0, path, &n) != 0;
    bool user = ok && sameUserSid(p);
    CloseHandle(p);
    if (!ok) return false;
    std::wstring f = path;
    size_t k = f.find_last_of(L"\\/");
    std::wstring name = k == std::wstring::npos ? f : f.substr(k + 1);
    bool ours = samePath(f, exePath()) || samePath(f, installDir() + L"\\mj.exe") ||
                CompareStringOrdinal(name.c_str(), -1, L"mj.exe", -1, TRUE) == CSTR_EQUAL ||
                CompareStringOrdinal(name.c_str(), -1, L"TermChat.exe", -1, TRUE) == CSTR_EQUAL;
    return ours && user;
}

inline HANDLE openPipe() {
    return CreateFileW(pipeName().c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                       SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
}

inline bool startServer() {
    std::wstring exe = exePath(), cmd = L"\"" + exe + L"\" --serve", dir = exeDir();
    STARTUPINFOW si = {}; si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE,
                        DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP, nullptr, dir.c_str(), &si, &pi)) return false;
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return true;
}

// Ouvre une connexion ; démarre le service au besoin. Attend s'il est occupé.
inline HANDLE connectServer(bool autostart, std::string & err) {
    bool started = false;
    ULONGLONG limit = GetTickCount64() + 15000;
    for (;;) {
        HANDLE h = openPipe();
        if (h != INVALID_HANDLE_VALUE) {
            if (trustedServer(h)) return h;
            CloseHandle(h);
            err = "le tube TermChat est détenu par un autre programme (fermez-le dans le gestionnaire des tâches).";
            return INVALID_HANDLE_VALUE;
        }
        DWORD e = GetLastError();
        if (e == ERROR_PIPE_BUSY) {                  // une autre question est en cours
            WaitNamedPipeW(pipeName().c_str(), 500);
            limit = GetTickCount64() + 15000;
            continue;
        }
        if (!autostart) { err = "service non démarré."; return INVALID_HANDLE_VALUE; }
        if (!started) {
            if (!startServer()) { err = "impossible de lancer le service."; return INVALID_HANDLE_VALUE; }
            started = true;
        }
        if (GetTickCount64() > limit) { err = "le service ne répond pas."; return INVALID_HANDLE_VALUE; }
        Sleep(100);
    }
}

// Fait charger le modèle sans poser de question.
inline void preloadModel() {
    std::string err, s;
    HANDLE h = connectServer(true, err);
    if (h == INVALID_HANDLE_VALUE) return;
    char t;
    if (sendFrame(h, 'L'))
        while (recvFrame(h, t, s) && t != 'D' && t != 'E') {}
    CloseHandle(h);
}

// Envoie la conversation au modèle. onFrame renvoie false pour interrompre.
inline bool ask(const std::string & cwd, const std::vector<Message> & msgs,
                const std::function<bool(char, const std::string &)> & onFrame) {
    for (int attempt = 0; attempt < 2; ++attempt) {
        std::string err;
        HANDLE h = connectServer(true, err);
        if (h == INVALID_HANDLE_VALUE) { onFrame('E', err); return false; }
        bool any = false, ok = false, done = false;
        if (sendFrame(h, 'Q', encodeMessages(cwd, msgs))) {
            char t; std::string s;
            while (recvFrame(h, t, s)) {
                any = true;
                if (t == 'D') { ok = done = true; break; }
                if (t == 'E') { onFrame(t, s); done = true; break; }
                if (!onFrame(t, s)) { done = true; break; }
            }
        }
        CloseHandle(h);
        if (done) return ok;
        if (any) break;       // coupure en cours de réponse
        Sleep(300);           // le service venait de s'arrêter : on réessaie une fois
    }
    onFrame('E', "connexion au modèle interrompue (mémoire insuffisante ? essayez moins de couches GPU).");
    return false;
}

// Envoie une image (RGB) et une question au modèle de vision.
inline bool askVision(const std::string & question, int w, int h, const std::string & rgb,
                      const std::function<bool(char, const std::string &)> & onFrame) {
    std::string err;
    HANDLE hd = connectServer(true, err);
    if (hd == INVALID_HANDLE_VALUE) { onFrame('E', err); return false; }
    std::string q = question;
    for (auto & ch : q) if (ch == '\n' || ch == '\r' || ch == '\0') ch = ' ';
    bool ok = false, done = false;
    if (sendFrame(hd, 'V', std::to_string(w) + " " + std::to_string(h) + " " + q + "\n" + rgb)) {
        char t; std::string s;
        while (recvFrame(hd, t, s)) {
            if (t == 'D') { ok = done = true; break; }
            if (t == 'E') { onFrame(t, s); done = true; break; }
            if (!onFrame(t, s)) { done = true; break; }
        }
    }
    CloseHandle(hd);
    if (!done) onFrame('E', "connexion au modèle interrompue.");
    return ok;
}

} // namespace tc
