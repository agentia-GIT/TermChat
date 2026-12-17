// mj : TermChat en ligne de commande.
#include "command.h"
#include "common.h"
#include "devices.h"
#include "engine.h"
#include "intent.h"
#include "gui.h"

#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <cstdio>
#include <cwctype>

using namespace tc;

namespace {

int look(const std::string & question, const tc::Config & c);
bool isLookRequest(const std::string & question, std::string & ask);

bool isConsole(DWORD which) { DWORD m; return GetConsoleMode(GetStdHandle(which), &m) != 0; }

void print(const std::string & s, DWORD which = STD_OUTPUT_HANDLE) {
    HANDLE h = GetStdHandle(which);
    DWORD n;
    if (isConsole(which)) {
        std::wstring w = widen(s);
        WriteConsoleW(h, w.data(), (DWORD) w.size(), &n, nullptr);
    } else {
        WriteFile(h, s.data(), (DWORD) s.size(), &n, nullptr);
    }
}
void info(const std::string & s) { print(s, STD_ERROR_HANDLE); }

bool readLine(std::string & out) {
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    wchar_t buf[4096]; DWORD n = 0;
    if (!ReadConsoleW(h, buf, 4096, &n, nullptr) || n == 0) return false;
    if (buf[0] == 26) return false;              // Ctrl+Z
    out = trim(narrow(std::wstring(buf, n)));
    return true;
}

std::string currentDir() {
    wchar_t p[32768];
    DWORD n = GetCurrentDirectoryW(32768, p);
    return narrow(std::wstring(p, n));
}

// Dossier courant et dossiers réels de l'utilisateur (Documents peut être redirigé vers OneDrive).
std::string userContext() {
    std::string s = "courant : " + currentDir();
    const std::pair<const char *, const KNOWNFOLDERID *> folders[] = {{"Profil", &FOLDERID_Profile},
        {"Documents", &FOLDERID_Documents}, {"Bureau", &FOLDERID_Desktop}, {"Téléchargements", &FOLDERID_Downloads},
        {"Images", &FOLDERID_Pictures}};
    for (auto & f : folders) {
        PWSTR p = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(*f.second, 0, nullptr, &p))) s += std::string("\n") + f.first + " : " + narrow(p);
        CoTaskMemFree(p);
    }
    return s;
}

// Envoie la conversation. La réponse n'est affichée que s'il ne s'agit pas d'une commande.
bool chat(std::vector<Message> & history, std::string & answer) {
    answer.clear();
    bool failed = false;
    bool ok = ask(userContext(), history, [&](char t, const std::string & s) {
        if (t == 'T') answer += sanitize(s);
        else if (t == 'S') info(s + "\n");
        else if (t == 'E') { failed = true; info("\nTermChat : " + s + "\n"); }
        return true;
    });
    if (!answer.empty() && extractCommand(answer).text.empty() && toolBlock(answer, "app").empty() &&
        toolBlock(answer, "web").empty() && toolBlock(answer, "wiki").empty()) print(answer + "\n");
    return ok && !failed;
}

bool parentIsCmd() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e = {}; e.dwSize = sizeof e;
    DWORD me = GetCurrentProcessId(), parent = 0;
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e))
        if (e.th32ProcessID == me) { parent = e.th32ParentProcessID; break; }
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e))
        if (e.th32ProcessID == parent) { found = _wcsicmp(e.szExeFile, L"cmd.exe") == 0; break; }
    CloseHandle(snap);
    return found;
}

// Tape la commande dans la fenêtre : le cmd appelant l'exécute dès que mj se termine.
bool typeInParent(const std::string & cmd) {
    if (!isConsole(STD_INPUT_HANDLE) || !parentIsCmd()) return false;
    std::wstring w = widen(cmd) + L"\r";
    std::vector<INPUT_RECORD> keys;
    for (wchar_t ch : w) {
        INPUT_RECORD r = {};
        r.EventType = KEY_EVENT;
        r.Event.KeyEvent.bKeyDown = TRUE;
        r.Event.KeyEvent.wRepeatCount = 1;
        r.Event.KeyEvent.wVirtualKeyCode = ch == L'\r' ? VK_RETURN : 0;
        r.Event.KeyEvent.uChar.UnicodeChar = ch;
        keys.push_back(r);
        r.Event.KeyEvent.bKeyDown = FALSE;
        keys.push_back(r);
    }
    DWORD n = 0;
    return WriteConsoleInputW(GetStdHandle(STD_INPUT_HANDLE), keys.data(), (DWORD) keys.size(), &n) && n == keys.size();
}

// En conversation, "cd" s'applique à mj lui-même (puis à la fenêtre en quittant).
bool changeDirectory(const std::string & cmd) {
    std::string s = lower(cmd), target;
    if (s.compare(0, 6, "cd /d ") == 0) target = cmd.substr(6);
    else if (s.compare(0, 3, "cd ") == 0 || s.compare(0, 3, "cd.") == 0 || s.compare(0, 3, "cd\\") == 0) target = cmd.substr(2);
    else if (s.size() == 2 && s[1] == ':') target = cmd + "\\";
    else return false;
    target.erase(std::remove(target.begin(), target.end(), '"'), target.end());
    wchar_t out[32768];
    DWORD n = ExpandEnvironmentStringsW(widen(trim(target)).c_str(), out, 32768);
    if (!n || n > 32768 || !SetCurrentDirectoryW(out)) print("Dossier introuvable : " + trim(target) + "\n");
    else print(currentDir() + "\n");
    return true;
}

int runCommand(const std::string & cmd);

int runPowerShell(const std::string & script) {
    std::wstring w = widen(script);
    static const char * t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char * p = (const unsigned char *) w.data();
    size_t n = w.size() * sizeof(wchar_t);
    std::string b64;
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = p[i] << 16 | (i + 1 < n ? p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        b64 += t[v >> 18]; b64 += t[v >> 12 & 63];
        b64 += i + 1 < n ? t[v >> 6 & 63] : '=';
        b64 += i + 2 < n ? t[v & 63] : '=';
    }
    return runCommand("powershell -NoProfile -EncodedCommand " + b64);
}

int runCommand(const std::string & cmd) {
    wchar_t sys[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH);
    std::wstring shell = std::wstring(sys) + L"\\cmd.exe", line, script;

    if (cmd.find('\n') == std::string::npos) {
        line = L"cmd.exe /d /s /c \"" + widen(cmd) + L"\"";
    } else {                                     // plusieurs lignes : script temporaire
        wchar_t tmp[MAX_PATH];
        GetTempPathW(MAX_PATH, tmp);
        script = std::wstring(tmp) + L"termchat-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                 std::to_wstring(GetTickCount64()) + L".cmd";
        std::string body = "@echo off\r\nchcp 65001 >nul\r\n";
        for (char ch : cmd) { if (ch == '\n') body += "\r\n"; else if (ch != '\r') body += ch; }
        body += "\r\n";
        HANDLE f = CreateFileW(script.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr);
        DWORD n;
        if (f == INVALID_HANDLE_VALUE || !WriteFile(f, body.data(), (DWORD) body.size(), &n, nullptr)) {
            info("TermChat : impossible d'écrire le script temporaire.\n");
            return 1;
        }
        CloseHandle(f);
        line = L"cmd.exe /d /s /c \"\"" + script + L"\"\"";
    }

    STARTUPINFOW si = {}; si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    DWORD code = 1;
    if (CreateProcessW(shell.c_str(), &line[0], nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    } else {
        info("TermChat : impossible de lancer cmd.exe.\n");
    }
    if (!script.empty()) DeleteFileW(script.c_str());
    return (int) code;
}

bool confirm(const std::string & question) {
    print(question + " [o/N] ");
    FlushConsoleInputBuffer(GetStdHandle(STD_INPUT_HANDLE));
    std::string r;
    return readLine(r) && (lower(r) == "o" || lower(r) == "oui");
}

int launchApp(const std::string & name, bool autoRun) {
    std::vector<App> apps = findApps(name);
    if (apps.empty()) { print("Application introuvable dans le menu Démarrer : " + name + "\n"); return 0; }
    size_t pick = 0;
    if (apps.size() > 1) {
        for (size_t i = 0; i < apps.size() && i < 9; ++i) print("  " + std::to_string(i + 1) + ". " + narrow(apps[i].name) + "\n");
        print("Laquelle ouvrir ? (numéro, Entrée pour annuler) ");
        std::string r;
        if (!readLine(r)) return 0;
        int n = atoi(r.c_str());
        if (n < 1 || n > (int) std::min<size_t>(apps.size(), 9)) return 0;
        pick = n - 1;
    } else if (!autoRun && !confirm("Ouvrir " + narrow(apps[0].name) + " ?")) {
        return 0;
    }
    print("> " + narrow(apps[pick].name) + "\n");
    if (!openShell(apps[pick].path)) print("Ouverture impossible.\n");
    return 0;
}

void searchInBrowser(const std::string & query, bool autoRun) {
    if (!autoRun && !confirm("Chercher \"" + query + "\" dans le navigateur ?")) return;
    print("> recherche : " + query + "\n");
    openShell(widen("https://duck.ai/?q=" + urlEncode(query)));
}

// Question de connaissance : extraits Wikipédia résumés par le modèle, sans aucune exécution.
void answerFromWiki(const std::string & question, const std::string & subject) {
    std::string extracts, sources, text;
    info("Recherche Wikipédia : " + subject + "...\n");
    if (!wikiExtracts(subject, extracts, sources)) {
        print("Rien trouvé sur Wikipédia. Essayez : mj cherche sur internet " + subject + "\n");
        return;
    }
    ask("RESUME", {{"user", "Question : " + question + "\n\nExtraits :\n" + extracts}}, [&](char t, const std::string & s) {
        if (t == 'T') text += sanitize(s);
        else if (t == 'E') info("TermChat : " + s + "\n");
        return true;
    });
    print(text + "\nSources :\n" + sources);
}

// Applications et web. Renvoie true si la réponse demandait l'un de ces outils.
bool useTool(const std::string & question, const std::string & answer, const Config & c, bool fromPipe) {
    std::string app = toolBlock(answer, "app"), web = toolBlock(answer, "web"), wiki = toolBlock(answer, "wiki");
    if (app.empty() && web.empty() && wiki.empty()) return false;
    if (fromPipe || !isConsole(STD_INPUT_HANDLE) || !isConsole(STD_OUTPUT_HANDLE)) { print(answer + "\n"); return true; }
    if (!app.empty()) {
        const bool known = !findApps(app).empty();
        launchApp(app, c.auto_run != 0 || c.no_guard != 0);
        if (known) learn(question, "app", app);
    }
    else if (!c.web) print("La recherche sur le web est désactivée dans les paramètres.\n");
    else if (!web.empty()) searchInBrowser(web, c.auto_run != 0 || c.no_guard != 0);
    else answerFromWiki(question, wiki);
    return true;
}

// Commandes sans risque : exécutées aussitôt. Les autres demandent une confirmation.
int execute(Command cmd, const Config & c, bool fromPipe, bool interactive, const std::string & question) {
    const bool autoRun = c.auto_run != 0;
    if (fromPipe || !isConsole(STD_INPUT_HANDLE) || !isConsole(STD_OUTPUT_HANDLE)) {
        print(cmd.text + "\n");
        info("(commande non exécutée : entrée ou sortie redirigée)\n");
        return 0;
    }
    if (!cmd.powershell) cmd.text = withDriveSwitch(cmd.text);
    Risk level = risk(cmd);
    bool shown = false;
    if (!c.no_guard && (level != Risk::Safe || !autoRun)) {
        shown = true;
        print("> " + cmd.text + "\n");
        print(level == Risk::Dangerous ? "ATTENTION : cette commande peut modifier le système ou des fichiers.\nTapez \"oui\" pour l'exécuter : "
                                       : "Exécuter ? [o/N] ");
        FlushConsoleInputBuffer(GetStdHandle(STD_INPUT_HANDLE));    // ignore les frappes anticipées
        std::string r;
        if (!readLine(r)) return 0;
        r = lower(r);
        if (level == Risk::Dangerous ? r != "oui" : (r != "o" && r != "oui")) { print("Annulé.\n"); return 0; }
    }
    if (c.no_guard) { print("> " + cmd.text + "\n"); shown = true; }
    const bool keepIt = !question.empty() && level != Risk::Dangerous;    // jamais de commande destructrice en base
    if (cmd.powershell) {
        int code = runPowerShell(cmd.text);
        if (!code && keepIt) learn(question, "ps", cmd.text);
        return code;
    }
    if (interactive && changeDirectory(cmd.text)) return 0;
    if (!interactive && changesShell(cmd.text)) {
        if (typeInParent(cmd.text)) return 0;
        info("Cette commande doit être tapée dans votre fenêtre (mj n'a été lancé depuis cmd) :\n" + cmd.text + "\n");
        return 0;
    }
    if (!shown) print("> " + cmd.text + "\n");
    int code = runCommand(cmd.text);
    if (!code && keepIt) learn(question, "cmd", cmd.text);
    return code;
}

int perform(const std::string & answer, const Config & c, bool fromPipe, bool interactive, const std::string & question) {
    Command cmd = extractCommand(answer);
    return cmd.text.empty() ? 0 : execute(cmd, c, fromPipe, interactive, fromPipe ? "" : question);
}

// Demandes comprises sans le modèle, puis demandes déjà réussies. Renvoie false sinon.
bool handleLocally(const std::string & question, const Config & c, bool interactive) {
    if (!isConsole(STD_INPUT_HANDLE) || !isConsole(STD_OUTPUT_HANDLE)) return false;
    std::string lookQuestion;
    if (c.webcam && isLookRequest(question, lookQuestion)) { look(lookQuestion, c); return true; }
    Intent in = parseIntent(question);
    if (in.kind == Intent::Web && c.web) { searchInBrowser(narrow(in.target), true); return true; }
    if (in.kind == Intent::Cd) {
        std::wstring dir = resolveFolder(in.target);
        if (!dir.empty()) {
            std::string cmd = dir == L".." ? "cd .." : "cd /d \"" + narrow(dir) + "\"";
            if (interactive) changeDirectory(cmd);
            else if (!typeInParent(cmd)) print("Tapez dans votre fenêtre : " + cmd + "\n");
            return true;
        }
    }
    if (in.kind == Intent::Open) {
        Target t = resolveOpen(in.target);
        if (!t.path.empty()) {
            print("> ouverture : " + narrow(t.label) + "\n");
            if (!openShell(t.path)) print("Ouverture impossible.\n");
            return true;
        }
        if (t.choices.size() > 1) { launchApp(narrow(in.target), true); return true; }
    }
    std::string type, value;
    if (!recall(question, type, value)) return false;
    info("(depuis la base ; \"mj --faux " + narrow(normalize(question)) + "\" pour l'oublier)\n");
    if (type == "app") launchApp(value, true);
    else if (type == "cmd" || type == "ps") execute({value, type == "ps"}, c, false, interactive, "");
    else return false;
    return true;
}

// Dictée : renvoie le texte compris, ou false (message déjà affiché).
bool dictate(const Config & c, std::string & text) {
    if (!c.voice) { print("Saisie vocale désactivée : cochez-la dans mj --config.\n"); return false; }
    info("Parlez maintenant...\n");
    std::string err;
    if (!listen(text, err)) { print("TermChat : " + err + "\n"); return false; }
    print("Vous : " + text + "\n");
    return true;
}

// Photo avec la webcam, puis description par le modèle de vision.
int look(const std::string & question, const Config & c) {
    if (!c.webcam) { print("Webcam désactivée : cochez-la dans mj --config.\n"); return 1; }
    info("Photo en cours...\n");
    Photo p; std::string err;
    if (!takePhoto(p, err)) { print("TermChat : " + err + "\n"); return 1; }
    saveBmp(p, photoPath());
    if (c.mmproj.empty()) {
        print("Photo enregistrée : " + narrow(photoPath()) + "\nPour la faire décrire, indiquez un modèle de vision et son fichier mmproj dans mj --config.\n");
        return 0;
    }
    bool failed = false;
    askVision(question, p.w, p.h, p.rgb, [&](char t, const std::string & s) {
        if (t == 'T') print(sanitize(s));
        else if (t == 'S') info(s + "\n");
        else if (t == 'E') { failed = true; info("\nTermChat : " + s + "\n"); }
        return true;
    });
    print("\n");
    return failed ? 1 : 0;
}

// "prends une photo", "regarde ...", "que vois-tu", "qu'est-ce que tu vois"
bool isLookRequest(const std::string & question, std::string & ask) {
    std::wstring s = normalize(question);
    ask.clear();
    for (const wchar_t * w : {L"prends une photo", L"prends-moi en photo", L"prend une photo", L"fais une photo", L"prends la webcam"})
        if (s.compare(0, wcslen(w), w) == 0) return true;
    for (const wchar_t * w : {L"que vois-tu", L"que vois tu", L"qu'est-ce que tu vois", L"qu'est ce que tu vois", L"qu'est-ce que tu vois",
                              L"décris ce que tu vois", L"decris ce que tu vois", L"décris l'image", L"regarde la webcam", L"regarde par la webcam",
                              L"regarde avec la webcam", L"regarde-moi", L"regarde moi", L"regarde ceci", L"regarde ça", L"regarde ca"})
        if (s.compare(0, wcslen(w), w) == 0) { ask = question; return true; }
    return false;
}

int control(char type) {
    std::string err;
    HANDLE h = connectServer(false, err);
    if (h == INVALID_HANDLE_VALUE) { print("TermChat : " + err + "\n"); return 0; }
    sendFrame(h, type);
    char t; std::string s;
    while (recvFrame(h, t, s) && t != 'D') print(s + "\n");
    CloseHandle(h);
    if (type == 'X') print("Modèle déchargé.\n");
    return 0;
}

// Ouvre la fenêtre dans un processus séparé : l'invite de commandes reste disponible.
int openGui() {
    std::wstring exe = exePath(), cmd = L"\"" + exe + L"\" --gui";
    STARTUPINFOW si = {}; si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) return 1;
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return 0;
}

// Double-clic : la console a été créée pour nous seuls.
bool doubleClicked() {
    DWORD pids[2];
    return GetConsoleProcessList(pids, 2) == 1;
}

void help() {
    print(std::string("TermChat ") + VERSION + " - assistant local (GGUF) pour l'invite de commandes\n\n"
        "  mj <question ou demande>   réponse du modèle, commande proposée si besoin\n"
        "  mj                         conversation (\"exit\" pour quitter)\n"
        "  type journal.txt | mj explique ces erreurs\n\n"
        "  mj --voix      dicter la demande au micro (option à cocher dans mj --config)\n"
        "  mj --photo [q] photo avec la webcam, décrite par un modèle de vision\n"
        "  mj --config    réglages, test et mises à jour\n"
        "  mj --oubli     effacer la mémoire de conversation\n"
        "  mj --status    état du modèle en mémoire\n"
        "  mj --stop      décharger le modèle\n"
        "  mj --base      ouvrir la base des demandes apprises\n"
        "  mj --faux      oublier la dernière demande apprise\n"
        "  mj --help      cette aide\n\n"
        "Mettez la phrase entre guillemets si elle contient  | & < > ^\n");
}

// Ligne de commande brute, sans le nom du programme (les guillemets internes sont conservés).
std::string rawArguments() {
    const wchar_t * p = GetCommandLineW();
    bool quoted = false;
    for (; *p && (quoted || !iswspace(*p)); ++p)
        if (*p == L'"') quoted = !quoted;
    std::string s = trim(narrow(p));
    if (s.size() > 1 && s.front() == '"' && s.find('"', 1) == s.size() - 1) s = s.substr(1, s.size() - 2);
    return s;
}

} // namespace

int wmain() {
    std::string args = rawArguments();
    if (args == "--serve") return runServer();
    if (args == "--gui") return runGui();
    if (args.empty() && doubleClicked()) { FreeConsole(); return runGui(); }
    if (args == "--help" || args == "-h" || args == "/?") { help(); return 0; }
    if (args == "--config") return openGui();
    if (args == "--stop") return control('X');
    if (args == "--preload") { FreeConsole(); preloadModel(); return 0; }
    if (args == "--base") return openShell(basePath()) ? 0 : 1;
    if (args == "--faux" || args.compare(0, 7, "--faux ") == 0) {
        std::string key = forget(args.size() > 7 ? args.substr(7) : "");
        print(key.empty() ? "Rien à oublier.\n" : "Oublié : " + key + "\n");
        return 0;
    }
    if (args == "--status") return control('I');
    if (args == "--version") { print(std::string(VERSION) + "\n"); return 0; }
    if (args == "--oubli") { saveMemory({}, 0); print("Mémoire effacée.\n"); return 0; }

    std::string piped;
    if (!isConsole(STD_INPUT_HANDLE)) {
        char buf[4096]; DWORD n = 0;
        while (piped.size() < 200000 && ReadFile(GetStdHandle(STD_INPUT_HANDLE), buf, sizeof buf, &n, nullptr) && n)
            piped.append(buf, n);
        if (!piped.empty() && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, piped.data(), (int) piped.size(), nullptr, 0)) {
            // sortie d'un programme en page de code OEM : conversion en UTF-8
            int len = MultiByteToWideChar(CP_OEMCP, 0, piped.data(), (int) piped.size(), nullptr, 0);
            std::wstring w(len, 0);
            MultiByteToWideChar(CP_OEMCP, 0, piped.data(), (int) piped.size(), &w[0], len);
            piped = narrow(w);
        }
    }

    const Config config = loadConfig();
    if (args == "--voix" || args == "-v") { if (!dictate(config, args)) return 1; }
    if (args == "--photo" || args.compare(0, 8, "--photo ") == 0) return look(args.size() > 8 ? args.substr(8) : "", config);
    const int keep = config.memory;
    std::vector<Message> history = keep > 0 ? loadMemory() : std::vector<Message>();
    std::string answer;
    if (!args.empty() || !piped.empty()) {
        std::string q = args;
        if (!piped.empty()) q += "\n\nContenu fourni :\n" + piped;
        if (piped.empty() && handleLocally(args, config, false)) return 0;
        history.push_back({"user", q});
        if (!chat(history, answer)) return 1;
        history.back().content = args;          // le texte redirigé n'est jamais mémorisé
        history.push_back({"assistant", answer});
        if (piped.empty()) saveMemory(history, keep);
        if (useTool(args, answer, config, !piped.empty())) return 0;
        return perform(answer, config, !piped.empty(), false, args);
    }
    if (!isConsole(STD_INPUT_HANDLE)) { help(); return 0; }

    const std::string startDir = currentDir();
    print("TermChat - conversation (\"exit\" pour quitter, \"cls\" pour tout oublier)\n");
    for (;;) {
        print("\nmj> ");
        std::string q;
        if (!readLine(q) || q == "exit" || q == "quit") break;
        if (q == "/voix") { if (!dictate(config, q)) continue; }
        if (q == "/photo" || q.compare(0, 7, "/photo ") == 0) { look(q.size() > 7 ? q.substr(7) : "", config); continue; }
        if (q == "cls") { system("cls"); history.clear(); saveMemory(history, 0); continue; }
        if (q.empty()) continue;
        if (handleLocally(q, config, true)) continue;
        history.push_back({"user", q});
        if (!chat(history, answer)) { history.pop_back(); continue; }
        history.push_back({"assistant", answer});
        saveMemory(history, keep);
        if (useTool(q, answer, config, false)) continue;
        int code = perform(answer, config, false, true, q);
        if (code) print("(code de retour " + std::to_string(code) + ")\n");
    }
    if (currentDir() != startDir) typeInParent("cd /d \"" + currentDir() + "\"");
    return 0;
}
