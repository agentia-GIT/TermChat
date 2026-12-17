// mj : TermChat en ligne de commande.
#include "common.h"
#include "engine.h"

#include <shellapi.h>
#include <cstdio>
#include <cwctype>

using namespace tc;

namespace {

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

// Envoie la conversation, affiche la réponse au fil de l'eau et la renvoie.
bool chat(std::vector<Message> & history, std::string & answer) {
    answer.clear();
    bool failed = false;
    bool ok = ask(currentDir(), history, [&](char t, const std::string & s) {
        if (t == 'T') { std::string c = sanitize(s); answer += c; print(c); }
        else if (t == 'S') info(s + "\n");
        else if (t == 'E') { failed = true; info("\nTermChat : " + s + "\n"); }
        return true;
    });
    if (!answer.empty()) print("\n");
    return ok && !failed;
}

// Contenu du dernier bloc ```cmd / ```bat de la réponse.
std::string extractCommand(const std::string & text) {
    std::string cmd;
    size_t pos = 0;
    while ((pos = text.find("```", pos)) != std::string::npos) {
        size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) break;
        size_t end = text.find("```", eol + 1);
        if (end == std::string::npos) break;     // bloc incomplet : jamais exécuté
        std::string lang = trim(text.substr(pos + 3, eol - pos - 3));
        for (auto & ch : lang) ch = (char) tolower((unsigned char) ch);
        if (lang == "cmd" || lang == "bat" || lang == "batch") cmd = trim(text.substr(eol + 1, end - eol - 1));
        pos = end + 3;
    }
    return cmd;
}

bool looksDangerous(std::string c) {
    for (auto & ch : c) ch = (char) tolower((unsigned char) ch);
    static const char * words[] = {"del ", "del/", "erase ", "rmdir", "rd ", "rd/", "format", "diskpart", "shutdown",
        "reg ", "remove-item", "bcdedit", "cipher", "takeown", "icacls", "net user", "net localgroup", "taskkill",
        "powershell", "curl ", "bitsadmin", "certutil", "vssadmin", "wmic", "schtasks", "sc ", "move ", "robocopy", ">"};
    for (auto w : words)
        if (c.find(w) != std::string::npos) return true;
    return false;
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

// Rien n'est exécuté sans accord explicite saisi au clavier.
int offerCommand(const std::string & answer) {
    std::string cmd = extractCommand(answer);
    if (cmd.empty()) return 0;
    if (!isConsole(STD_INPUT_HANDLE) || !isConsole(STD_OUTPUT_HANDLE)) {
        info("(commande non exécutée : entrée ou sortie redirigée)\n");
        return 0;
    }
    bool danger = looksDangerous(cmd);
    print("\n--- Commande proposée ---\n" + cmd + "\n-------------------------\n");
    print(danger ? "ATTENTION : cette commande peut modifier le système ou des fichiers.\nTapez \"oui\" pour l'exécuter : "
                 : "Exécuter ? [o/N] ");
    FlushConsoleInputBuffer(GetStdHandle(STD_INPUT_HANDLE));    // ignore les frappes anticipées
    std::string r;
    if (!readLine(r)) return 0;
    for (auto & ch : r) ch = (char) tolower((unsigned char) ch);
    if (danger ? r != "oui" : (r != "o" && r != "oui")) { print("Annulé.\n"); return 0; }
    return runCommand(cmd);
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

int openGui() {
    std::wstring gui = exeDir() + L"\\TermChat.exe";
    return (INT_PTR) ShellExecuteW(nullptr, L"open", gui.c_str(), nullptr, nullptr, SW_SHOWNORMAL) > 32 ? 0 : 1;
}

void help() {
    print(std::string("TermChat ") + VERSION + " - assistant local (GGUF) pour l'invite de commandes\n\n"
        "  mj <question ou demande>   réponse du modèle, commande proposée si besoin\n"
        "  mj                         conversation (\"exit\" pour quitter)\n"
        "  type journal.txt | mj explique ces erreurs\n\n"
        "  mj --config    réglages, test et mises à jour\n"
        "  mj --oubli     effacer la mémoire de conversation\n"
        "  mj --status    état du modèle en mémoire\n"
        "  mj --stop      décharger le modèle\n"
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
    if (args == "--help" || args == "-h" || args == "/?") { help(); return 0; }
    if (args == "--config") return openGui();
    if (args == "--stop") return control('X');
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

    const int keep = loadConfig().memory;
    std::vector<Message> history = keep > 0 ? loadMemory() : std::vector<Message>();
    std::string answer;
    if (!args.empty() || !piped.empty()) {
        std::string q = args;
        if (!piped.empty()) q += "\n\nContenu fourni :\n" + piped;
        history.push_back({"user", q});
        if (!chat(history, answer)) return 1;
        history.push_back({"assistant", answer});
        saveMemory(history, keep);
        return offerCommand(answer);
    }
    if (!isConsole(STD_INPUT_HANDLE)) { help(); return 0; }

    print("TermChat - conversation (\"exit\" pour quitter, \"cls\" pour tout oublier)\n");
    for (;;) {
        print("\nmj> ");
        std::string q;
        if (!readLine(q) || q == "exit" || q == "quit") break;
        if (q == "cls") { system("cls"); history.clear(); saveMemory(history, 0); continue; }
        if (q.empty()) continue;
        history.push_back({"user", q});
        if (!chat(history, answer)) { history.pop_back(); continue; }
        history.push_back({"assistant", answer});
        saveMemory(history, keep);
        if (!extractCommand(answer).empty()) {
            int code = offerCommand(answer);
            if (code) print("(code de retour " + std::to_string(code) + ")\n");
        }
    }
    return 0;
}
