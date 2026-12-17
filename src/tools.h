// Outils de l'assistant : applications installées, Wikipédia, recherche dans le navigateur.
#pragma once
#include "command.h"
#include "update.h"

#include <shellapi.h>
#include <shlobj.h>

namespace tc {

// Contenu (première ligne) du bloc ```<nom> de la réponse, ou chaîne vide.
inline std::string toolBlock(const std::string & text, const std::string & name) {
    for (size_t a = text.find("```"); a != std::string::npos; a = text.find("```", a + 3)) {
        size_t eol = text.find('\n', a);
        if (eol == std::string::npos) break;
        size_t b = text.find("```", eol + 1);
        if (b == std::string::npos) break;
        if (lower(trim(text.substr(a + 3, eol - a - 3))) == name) {
            std::string body = trim(text.substr(eol + 1, b - eol - 1));
            return trim(body.substr(0, body.find('\n')));
        }
        a = b;
    }
    return "";
}

inline std::wstring lowerW(std::wstring s) {
    if (!s.empty()) CharLowerBuffW(&s[0], (DWORD) s.size());
    return s;
}

struct App { std::wstring name, path; };

inline void scanShortcuts(const std::wstring & dir, std::vector<App> & out, int depth = 0) {
    WIN32_FIND_DATAW d;
    HANDLE f = FindFirstFileW((dir + L"\\*").c_str(), &d);
    if (f == INVALID_HANDLE_VALUE) return;
    do {
        std::wstring n = d.cFileName;
        if (n == L"." || n == L"..") continue;
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth < 4 && !(d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) scanShortcuts(dir + L"\\" + n, out, depth + 1);
        } else if (n.size() > 4 && lowerW(n.substr(n.size() - 4)) == L".lnk") {
            out.push_back({n.substr(0, n.size() - 4), dir + L"\\" + n});
        }
    } while (FindNextFileW(f, &d));
    FindClose(f);
}

// Raccourcis du menu Démarrer : nom exact en priorité, sinon noms contenant la demande.
inline std::vector<App> findApps(const std::string & query) {
    std::vector<App> all, found;
    for (const KNOWNFOLDERID * id : {&FOLDERID_Programs, &FOLDERID_CommonPrograms}) {
        PWSTR p = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(*id, 0, nullptr, &p))) scanShortcuts(p, all);
        CoTaskMemFree(p);
    }
    std::wstring q = lowerW(widen(trim(query)));
    if (q.empty()) return found;
    for (auto & a : all) {
        std::wstring n = lowerW(a.name);
        if (n.find(L"uninstall") != std::wstring::npos || n.find(L"désinstall") != std::wstring::npos) continue;
        if (n == q) return {a};
        bool same = false;
        for (auto & x : found) same = same || lowerW(x.name) == n;
        if (!same && n.find(q) != std::wstring::npos) found.push_back(a);
    }
    return found;
}

inline bool openShell(const std::wstring & target) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    return (INT_PTR) ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL) > 32;
}

inline std::string urlEncode(const std::string & s) {
    static const char * hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.') out += (char) c;
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

// Extraits d'introduction des articles les plus proches. sources : titres et liens.
inline bool wikiExtracts(const std::string & query, std::string & extracts, std::string & sources) {
    std::string path = "/w/api.php?action=query&format=json&generator=search&gsrlimit=3&prop=extracts&exintro=1&explaintext=1"
                       "&exlimit=3&gsrsearch=" + urlEncode(query.substr(0, 250)), body;
    if (upd::httpGet(L"fr.wikipedia.org", widen(path), "", L"application/json", body, 2u << 20) != 200) return false;
    try {
        for (auto & page : nlohmann::json::parse(body).at("query").at("pages")) {
            std::string title = page.value("title", ""), text = page.value("extract", "");
            if (text.size() > 1500) {
                size_t n = 1500;
                while (n && (text[n] & 0xC0) == 0x80) --n;
                text.resize(n);
            }
            if (text.empty()) continue;
            extracts += "## " + title + "\n" + text + "\n";
            std::string link = title;
            std::replace(link.begin(), link.end(), ' ', '_');
            sources += "  https://fr.wikipedia.org/wiki/" + urlEncode(link) + "\n";
        }
    } catch (const std::exception &) { return false; }
    return !extracts.empty();
}

} // namespace tc
