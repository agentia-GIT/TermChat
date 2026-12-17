// Analyse des réponses du modèle : extraction et niveau de risque des commandes.
#pragma once
#include "common.h"

#include <cwctype>

namespace tc {

struct Command { std::string text; bool powershell = false; };

inline std::string lower(std::string s) {
    for (auto & c : s) c = (char) tolower((unsigned char) c);
    return s;
}

// Dernier bloc de code complet exécutable (cmd, PowerShell ou sans langage).
inline Command extractCommand(const std::string & text) {
    Command cmd;
    size_t pos = 0;
    while ((pos = text.find("```", pos)) != std::string::npos) {
        size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) break;
        size_t end = text.find("```", eol + 1);
        if (end == std::string::npos) break;          // bloc incomplet : jamais exécuté
        std::string lang = lower(trim(text.substr(pos + 3, eol - pos - 3)));
        std::string body = trim(text.substr(eol + 1, end - eol - 1));
        bool ps = lang == "powershell" || lang == "ps1" || lang == "pwsh";
        if (!body.empty() && (ps || lang.empty() || lang == "cmd" || lang == "bat" || lang == "batch" ||
                              lang == "shell" || lang == "dos")) cmd = {body, ps};
        pos = end + 3;
    }
    return cmd;
}

enum class Risk { Safe, Unknown, Dangerous };

inline bool isDirectory(std::string path) {
    path.erase(std::remove(path.begin(), path.end(), '"'), path.end());
    wchar_t out[32768];
    DWORD n = ExpandEnvironmentStringsW(widen(trim(path)).c_str(), out, 32768);
    if (!n || n > 32768) return false;
    DWORD a = GetFileAttributesW(out);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

// Seules les commandes d'une liste connue, sans redirection, partent sans confirmation.
inline Risk risk(const Command & c) {
    std::string s = lower(c.text);
    static const char * danger[] = {"del ", "del/", "erase ", "rmdir", "rd ", "rd/", "format ", "diskpart", "shutdown",
        "reg ", "remove-item", "bcdedit", "cipher", "takeown", "icacls", "net user", "net localgroup", "taskkill",
        "curl ", "bitsadmin", "certutil", "vssadmin", "wmic", "schtasks", "sc ", "move ", "robocopy", "invoke-",
        "iex ", "downloadstring", "encodedcommand"};
    for (auto w : danger)
        for (size_t at = s.find(w); at != std::string::npos; at = s.find(w, at + 1))
            if (at == 0 || !isalnum((unsigned char) s[at - 1])) return Risk::Dangerous;
    // redirections, enchaînements, échappements et chemins réseau : toujours confirmer
    if (c.powershell || s.find_first_of("<>|&^\n()") != std::string::npos || s.find("\\\\") != std::string::npos)
        return Risk::Unknown;

    size_t sp = s.find_first_of(" \t/\\.");
    std::string verb = s.substr(0, sp);
    std::string rest = sp == std::string::npos ? "" : trim(s.substr(sp));
    if (verb == "cd" && s.compare(0, 3, "cd\\") == 0) return Risk::Safe;
    static const char * safe[] = {"cd", "chdir", "pushd", "popd", "dir", "tree", "echo", "type", "more", "find",
        "findstr", "where", "whoami", "hostname", "ver", "vol", "ipconfig", "ping", "tracert", "nslookup", "netstat",
        "getmac", "systeminfo", "tasklist", "driverquery", "cls", "title", "color", "mkdir", "md"};
    // ipconfig /release coupe le réseau
    if (verb == "ipconfig" && (rest.find("/release") != std::string::npos || rest.find("/renew") != std::string::npos))
        return Risk::Unknown;
    for (auto w : safe)
        if (verb == w) return Risk::Safe;
    if (s.size() == 2 && isalpha((unsigned char) s[0]) && s[1] == ':') return Risk::Safe;
    if (s == "set" || s == "date /t" || s == "time /t") return Risk::Safe;
    // ouverture d'applications courantes ou d'un dossier
    static const char * apps[] = {"notepad", "calc", "mspaint", "explorer", "taskmgr", "control"};
    if (verb == "start" || verb == "explorer") {
        std::string target = verb == "start" && rest.compare(0, 2, "\"\"") == 0 ? trim(rest.substr(2)) : rest;
        for (auto a : apps)
            if (target == a || (verb == "start" && target == std::string(a) + ".exe")) return Risk::Safe;
        return isDirectory(c.text.substr(c.text.size() - target.size())) ? Risk::Safe : Risk::Unknown;
    }
    for (auto a : apps)
        if (s == a) return Risk::Safe;
    return Risk::Unknown;
}

// Commandes qui modifient la fenêtre elle-même : elles doivent s'exécuter dans le cmd appelant.
inline bool changesShell(const std::string & command) {
    std::string s = lower(command);
    if (s.find('\n') != std::string::npos) return false;
    if (s.size() == 2 && s[1] == ':') return true;
    for (const char * v : {"cd ", "cd/", "cd\\", "cd..", "chdir ", "pushd ", "set ", "title ", "color "})
        if (s.compare(0, strlen(v), v) == 0) return true;
    return s == "popd" || s == "cls";
}

// "cd X" devient "cd /d X" pour changer aussi de lecteur.
inline std::string withDriveSwitch(const std::string & cmd) {
    std::string s = lower(cmd);
    if (s.compare(0, 3, "cd ") == 0 && s.compare(3, 2, "/d") != 0) return "cd /d " + cmd.substr(3);
    return cmd;
}

} // namespace tc
