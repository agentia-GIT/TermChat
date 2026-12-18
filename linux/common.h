// TermChat pour Linux (Kali) - éléments partagés : configuration, protocole, service, client.
// Fonctionnement en mode root : le service n'écoute que sur une socket Unix réservée à root.
#pragma once
#include <arpa/inet.h>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace tc {

#ifndef TC_VERSION
#define TC_VERSION "0.0.0"
#endif
inline const char * VERSION = TC_VERSION;
const int BAD = -1;

// ---------------------------------------------------------------- texte ----
inline std::string trim(const std::string & s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
inline std::string lower(std::string s) {
    for (auto & c : s) c = (char) tolower((unsigned char) c);
    return s;
}
// Supprime les caractères de contrôle (séquences d'échappement ANSI) produits par le modèle.
inline std::string sanitize(const std::string & s) {
    std::string out;
    for (unsigned char c : s)
        if (c >= 32 ? c != 127 : (c == '\n' || c == '\t')) out += (char) c;
    return out;
}
inline uint64_t nowMs() {
    return (uint64_t) std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// ------------------------------------------------------------- chemins ----
inline std::string homeDir() {
    if (struct passwd * pw = getpwuid(0)) if (pw->pw_dir && *pw->pw_dir) return pw->pw_dir;
    return "/root";
}
inline std::string dataDir() {
    std::string d = homeDir() + "/.config";
    mkdir(d.c_str(), 0700);
    d += "/termchat";
    mkdir(d.c_str(), 0700);
    return d;
}
inline std::string configPath() { return dataDir() + "/config.ini"; }
inline std::string dataPath(const std::string & name) { return dataDir() + "/" + name; }
inline std::string socketPath() { return "/run/termchat.sock"; }
inline std::string exePath() {
    char p[4096];
    ssize_t n = readlink("/proc/self/exe", p, sizeof p - 1);
    return n > 0 ? std::string(p, n) : "";
}
inline std::string exeDir() {
    std::string e = exePath();
    size_t k = e.find_last_of('/');
    return k == std::string::npos ? "." : e.substr(0, k);
}

inline bool readFile(const std::string & path, std::string & out, size_t max) {
    FILE * f = fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[65536]; size_t n;
    out.clear();
    while ((n = fread(buf, 1, sizeof buf, f)) > 0 && out.size() <= max) out.append(buf, n);
    fclose(f);
    return out.size() <= max;
}
// Écriture via un fichier temporaire : jamais de fichier à moitié écrit.
inline bool writeFile(const std::string & path, const std::string & data, mode_t mode = 0600) {
    std::string tmp = path + "." + std::to_string(getpid()) + ".tmp";
    int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd < 0) return false;
    size_t off = 0;
    while (off < data.size()) {
        ssize_t w = write(fd, data.data() + off, data.size() - off);
        if (w <= 0) { close(fd); unlink(tmp.c_str()); return false; }
        off += (size_t) w;
    }
    close(fd);
    if (rename(tmp.c_str(), path.c_str()) != 0) { unlink(tmp.c_str()); return false; }
    return true;
}

// -------------------------------------------------------- configuration ----
struct Config {
    std::string model;            // chemin du fichier .gguf
    int   gpu_layers   = 0;       // 0 = processeur seul (version CPU)
    int   ctx          = 4096;
    int   max_tokens   = 1024;
    float temperature  = 0.3f;
    int   keep_minutes = 0;       // durée de maintien du modèle en mémoire (0 = toujours)
    int   no_guard     = 0;       // 1 = exécute tout sans confirmation
    int   memory       = 10;      // échanges mémorisés d'un appel à l'autre (0 = aucune mémoire)
    int   auto_run     = 1;       // exécute sans demander les commandes sans risque
    int   web          = 1;       // autorise la recherche web dans le navigateur
    std::string system;           // consignes supplémentaires
};

inline Config loadConfig() {
    Config c;
    std::string data;
    if (!readFile(configPath(), data, 65536)) return c;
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
            return e == v.c_str() ? def : (int) std::max<long>(lo, std::min<long>(hi, x));
        };
        if (k == "model")             c.model = v;
        else if (k == "gpu_layers")   c.gpu_layers = num(0, 999, c.gpu_layers);
        else if (k == "ctx")          c.ctx = num(512, 131072, c.ctx);
        else if (k == "max_tokens")   c.max_tokens = num(16, 65536, c.max_tokens);
        else if (k == "temperature")  c.temperature = std::max(0.0f, std::min(2.0f, (float) atof(v.c_str())));
        else if (k == "keep")         c.keep_minutes = num(0, 1440, c.keep_minutes);
        else if (k == "no_guard")     c.no_guard = num(0, 1, c.no_guard);
        else if (k == "memory")       c.memory = num(0, 200, c.memory);
        else if (k == "auto_run")     c.auto_run = num(0, 1, c.auto_run);
        else if (k == "web")          c.web = num(0, 1, c.web);
        else if (k == "system")       c.system = v;
    }
    return c;
}

inline bool saveConfig(const Config & c) {
    std::string d = "model=" + c.model + "\ngpu_layers=" + std::to_string(c.gpu_layers) +
        "\nctx=" + std::to_string(c.ctx) + "\nmax_tokens=" + std::to_string(c.max_tokens) +
        "\ntemperature=" + std::to_string(c.temperature) + "\nkeep=" + std::to_string(c.keep_minutes) +
        "\nno_guard=" + std::to_string(c.no_guard) + "\nmemory=" + std::to_string(c.memory) +
        "\nauto_run=" + std::to_string(c.auto_run) + "\nweb=" + std::to_string(c.web) +
        "\nsystem=" + c.system + "\n";
    return writeFile(configPath(), d);
}

// ------------------------------------------------------------ protocole ----
// Trame : [longueur u32][type u8][données]
//   client -> serveur : 'Q' question, 'L' charger le modèle, 'X' arrêt, 'I' état
//   serveur -> client : 'S' information, 'T' texte, 'K' en cours, 'E' erreur, 'D' terminé
struct Message { std::string role, content; };

const uint32_t MAX_FRAME = 4u * 1024 * 1024;

inline bool writeAll(int fd, const char * p, size_t n) {
    while (n) { ssize_t w = send(fd, p, n, MSG_NOSIGNAL); if (w <= 0) return false; p += w; n -= (size_t) w; }
    return true;
}
inline bool readAll(int fd, char * p, size_t n) {
    while (n) { ssize_t r = read(fd, p, n); if (r <= 0) return false; p += r; n -= (size_t) r; }
    return true;
}
inline bool sendFrame(int fd, char type, const std::string & s = "") {
    if (s.size() > MAX_FRAME) return false;
    uint32_t len = (uint32_t) s.size();
    std::string b((const char *) &len, 4);
    b += type; b += s;
    return writeAll(fd, b.data(), b.size());
}
inline bool recvFrame(int fd, char & type, std::string & s) {
    uint32_t len = 0;
    if (!readAll(fd, (char *) &len, 4) || len > MAX_FRAME || !readAll(fd, &type, 1)) return false;
    s.assign(len, 0);
    return len == 0 || readAll(fd, &s[0], len);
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
inline std::vector<Message> loadMemory() {
    std::string data, unused;
    std::vector<Message> m;
    if (readFile(dataPath("memoire.dat"), data, MAX_FRAME / 2)) decodeMessages(data, unused, m);
    return m;
}
// Ne conserve que les "keep" derniers échanges ; les très longs textes sont raccourcis.
inline void saveMemory(std::vector<Message> m, int keep) {
    if (keep <= 0) { unlink(dataPath("memoire.dat").c_str()); return; }
    if (m.size() > (size_t) keep * 2) m.erase(m.begin(), m.end() - (size_t) keep * 2);
    for (auto & x : m)
        if (x.content.size() > 4000) {
            size_t n = 4000;
            while (n && (x.content[n] & 0xC0) == 0x80) --n;
            x.content = x.content.substr(0, n) + " [...]";
        }
    while (!m.empty() && encodeMessages("", m).size() > MAX_FRAME / 4) m.erase(m.begin(), m.begin() + std::min<size_t>(2, m.size()));
    writeFile(dataPath("memoire.dat"), encodeMessages("", m));
}

// --------------------------------------------------------------- client ----
// Ouvre une connexion à la socket du service ; BAD si le service n'écoute pas.
inline int openSocket() {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return BAD;
    sockaddr_un a = {};
    a.sun_family = AF_UNIX;
    snprintf(a.sun_path, sizeof a.sun_path, "%s", socketPath().c_str());
    if (connect(fd, (sockaddr *) &a, sizeof a) != 0) { close(fd); return BAD; }
    // seul un service lancé par root est accepté
    ucred cred = {}; socklen_t len = sizeof cred;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || cred.uid != 0) { close(fd); return -2; }
    return fd;
}

inline bool startServer() {
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        setsid();
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); if (nul > 2) close(nul); }
        execl(exePath().c_str(), "mj", "--serve", (char *) nullptr);
        _exit(1);
    }
    return true;
}

// Ouvre une connexion ; démarre le service au besoin. Attend s'il est occupé.
inline int connectServer(bool autostart, std::string & err) {
    bool started = false;
    uint64_t limit = nowMs() + 15000;
    for (;;) {
        int fd = openSocket();
        if (fd >= 0) return fd;
        if (fd == -2) { err = "la socket TermChat appartient à un autre utilisateur que root."; return BAD; }
        if (!autostart) { err = "service non démarré."; return BAD; }
        if (!started) {
            if (!startServer()) { err = "impossible de lancer le service."; return BAD; }
            started = true;
        }
        if (nowMs() > limit) { err = "le service ne répond pas."; return BAD; }
        usleep(100000);
    }
}

// Fait charger le modèle sans poser de question.
inline void preloadModel() {
    std::string err, s;
    int h = connectServer(true, err);
    if (h == BAD) return;
    char t;
    if (sendFrame(h, 'L'))
        while (recvFrame(h, t, s) && t != 'D' && t != 'E') {}
    close(h);
}

// Envoie la conversation au modèle. onFrame renvoie false pour interrompre.
inline bool ask(const std::string & cwd, const std::vector<Message> & msgs,
                const std::function<bool(char, const std::string &)> & onFrame) {
    for (int attempt = 0; attempt < 2; ++attempt) {
        std::string err;
        int h = connectServer(true, err);
        if (h == BAD) { onFrame('E', err); return false; }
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
        close(h);
        if (done) return ok;
        if (any) break;       // coupure en cours de réponse
        usleep(300000);       // le service venait de s'arrêter : on réessaie une fois
    }
    onFrame('E', "connexion au modèle interrompue (mémoire insuffisante ? essayez un modèle plus petit).");
    return false;
}

} // namespace tc
