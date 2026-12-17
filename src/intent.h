// Demandes courantes comprises sans le modèle (instantané et fiable), et base JSON portable.
#pragma once
#include "tools.h"

namespace tc {

// Forme comparable d'une demande : minuscules, espaces réduits, sans ponctuation finale.
inline std::wstring normalize(const std::string & question) {
    std::wstring in = lowerW(widen(question)), out;
    for (wchar_t c : in) {
        if (c == L'’') c = L'\'';
        if (iswspace(c)) { if (!out.empty() && out.back() != L' ') out += L' '; }
        else out += c;
    }
    while (!out.empty() && wcschr(L" ?!.", out.back())) {
        if (out.back() == L'.' && out.size() >= 2 && (out[out.size() - 2] == L'.' || out[out.size() - 2] == L' ')) break;
        out.pop_back();
    }
    return out;
}
inline bool eatPrefix(std::wstring & s, std::initializer_list<const wchar_t *> prefixes) {
    for (auto p : prefixes)
        if (s.compare(0, wcslen(p), p) == 0) { s.erase(0, wcslen(p)); return true; }
    return false;
}
inline bool eatSuffix(std::wstring & s, std::initializer_list<const wchar_t *> suffixes) {
    for (auto p : suffixes) {
        size_t n = wcslen(p);
        if (s.size() > n && s.compare(s.size() - n, n, p) == 0) { s.erase(s.size() - n); return true; }
    }
    return false;
}
inline void eatFiller(std::wstring & s) {
    eatSuffix(s, {L" s'il te plait", L" s'il te plaît", L" s'il vous plait", L" s'il vous plaît", L" stp", L" svp"});
    while (eatPrefix(s, {L"le ", L"la ", L"les ", L"l'", L"un ", L"une ", L"mon ", L"ma ", L"mes ", L"application ",
                         L"logiciel ", L"programme ", L"moi "})) {}
}

struct Intent { enum Kind { None, Open, Cd, Web } kind = None; std::wstring target; };

inline Intent parseIntent(const std::string & question) {
    std::wstring s = normalize(question);
    while (eatPrefix(s, {L"peux-tu ", L"peux tu ", L"tu peux ", L"je veux ", L"je voudrais ", L"merci de "})) {}
    if (s == L"remonte" || s == L"dossier parent" || s == L"remonte d'un dossier") return {Intent::Cd, L".."};

    std::wstring t = s;
    if (eatPrefix(t, {L"cherche ", L"recherche ", L"chercher ", L"rechercher ", L"trouve "})) {
        bool web = false;
        for (const wchar_t * w : {L"sur internet", L"sur le web", L"sur la toile", L"sur google", L"sur duck.ai", L"sur duck"}) {
            size_t at = t.find(w);
            if (at != std::wstring::npos) { t.erase(at, wcslen(w)); web = true; break; }
        }
        bool local = false;
        for (const wchar_t * w : {L"fichier", L"dossier", L"disque", L"répertoire", L"ordinateur", L"mon pc", L"*."})
            local = local || t.find(w) != std::wstring::npos;
        if (web || (s.compare(0, 9, L"recherche") == 0 && !local)) {
            while (!t.empty() && t[0] == L' ') t.erase(0, 1);
            while (!t.empty() && t.back() == L' ') t.pop_back();
            if (!t.empty()) return {Intent::Web, t};
        }
    }
    for (const wchar_t * w : {L"météo", L"meteo", L"la météo", L"quel temps", L"actualité", L"les actualités"})
        if (s.compare(0, wcslen(w), w) == 0) return {Intent::Web, s};

    t = s;
    if (eatPrefix(t, {L"va dans ", L"va sur ", L"va au ", L"va à ", L"aller dans ", L"aller sur ", L"entre dans ",
                      L"déplace-toi dans ", L"place-toi dans "})) {
        eatSuffix(t, {L" de la session en cours", L" de la session courante", L" de la session", L" de l'utilisateur",
                      L" de l'utilisateur courant"});
        eatFiller(t);
        eatPrefix(t, {L"dossier ", L"répertoire "});
        eatFiller(t);
        return {Intent::Cd, t};
    }
    t = s;
    if (eatPrefix(t, {L"ouvre-moi ", L"ouvre ", L"ouvrir ", L"lance-moi ", L"lance ", L"lancer ", L"démarre ", L"demarre ",
                      L"démarrer ", L"exécute ", L"execute "})) {
        eatFiller(t);
        eatPrefix(t, {L"dossier ", L"répertoire ", L"fichier "});
        eatFiller(t);
        if (!t.empty()) return {Intent::Open, t};
    }
    return {};
}

inline std::wstring knownFolder(const std::wstring & name) {
    const std::pair<const wchar_t *, const KNOWNFOLDERID *> names[] = {
        {L"documents", &FOLDERID_Documents}, {L"mes documents", &FOLDERID_Documents}, {L"bureau", &FOLDERID_Desktop},
        {L"téléchargements", &FOLDERID_Downloads}, {L"telechargements", &FOLDERID_Downloads}, {L"images", &FOLDERID_Pictures},
        {L"musique", &FOLDERID_Music}, {L"vidéos", &FOLDERID_Videos}, {L"videos", &FOLDERID_Videos},
        {L"profil", &FOLDERID_Profile}, {L"utilisateur", &FOLDERID_Profile}};
    for (auto & n : names)
        if (name == n.first) {
            PWSTR p = nullptr;
            std::wstring out;
            if (SUCCEEDED(SHGetKnownFolderPath(*n.second, 0, nullptr, &p))) out = p;
            CoTaskMemFree(p);
            return out;
        }
    return L"";
}
inline std::wstring expandEnv(const std::wstring & s) {
    wchar_t out[32768];
    DWORD n = ExpandEnvironmentStringsW(s.c_str(), out, 32768);
    return n && n <= 32768 ? std::wstring(out) : s;
}
inline DWORD attributes(const std::wstring & path) { return GetFileAttributesW(path.c_str()); }

// Dossier visé par "va dans ...", ou chaîne vide s'il n'existe pas.
inline std::wstring resolveFolder(std::wstring t) {
    t.erase(std::remove(t.begin(), t.end(), L'"'), t.end());
    if (t == L"..") return t;
    std::wstring k = knownFolder(t);
    if (!k.empty()) return k;
    std::wstring d = t;
    if (eatPrefix(d, {L"disque ", L"lecteur "}) && !d.empty()) d = d.substr(0, 1) + L":\\";
    if (d.size() == 2 && d[1] == L':') d += L'\\';
    d = expandEnv(d);
    DWORD a = attributes(d);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) ? d : L"";
}

inline bool registeredApp(const std::wstring & exe) {
    std::wstring key = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\" + exe + L".exe";
    for (HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        HKEY k;
        if (!RegOpenKeyExW(root, key.c_str(), 0, KEY_QUERY_VALUE, &k)) { RegCloseKey(k); return true; }
    }
    return false;
}

// Ce qu'il faut ouvrir pour "ouvre X". label vide : rien trouvé ; plusieurs candidats : "choices".
struct Target { std::wstring label, path; std::vector<App> choices; };

inline Target resolveOpen(std::wstring t) {
    t.erase(std::remove(t.begin(), t.end(), L'"'), t.end());
    std::wstring folder = knownFolder(t);
    if (!folder.empty()) return {folder, folder, {}};
    if (attributes(expandEnv(t)) != INVALID_FILE_ATTRIBUTES) return {t, expandEnv(t), {}};
    if (t.find(L' ') == std::wstring::npos) {
        if (t.compare(0, 8, L"https://") == 0 || t.compare(0, 7, L"http://") == 0) return {t, t, {}};
        for (const wchar_t * ext : {L".com", L".fr", L".org", L".net", L".ai", L".io"}) {
            std::wstring x = t;
            if (eatSuffix(x, {ext})) return {t, L"https://" + t, {}};
        }
    }
    // outils Windows
    const std::pair<const wchar_t *, const wchar_t *> builtin[] = {
        {L"bloc-notes", L"notepad.exe"}, {L"bloc notes", L"notepad.exe"}, {L"notepad", L"notepad.exe"},
        {L"calculatrice", L"calc.exe"}, {L"explorateur", L"explorer.exe"}, {L"explorateur de fichiers", L"explorer.exe"},
        {L"paint", L"mspaint.exe"}, {L"panneau de configuration", L"control.exe"}, {L"invite de commandes", L"cmd.exe"},
        {L"terminal", L"cmd.exe"}, {L"powershell", L"powershell.exe"}, {L"gestionnaire des tâches", L"taskmgr.exe"},
        {L"gestionnaire de tâches", L"taskmgr.exe"}, {L"paramètres", L"ms-settings:"}, {L"parametres", L"ms-settings:"}};
    for (auto & b : builtin)
        if (t == b.first) return {t, b.second, {}};

    std::vector<App> found = findApps(narrow(t));
    if (found.size() == 1 && lowerW(found[0].name) == t) return {found[0].name, found[0].path, {}};
    const std::pair<const wchar_t *, const wchar_t *> alias[] = {
        {L"word", L"winword"}, {L"excel", L"excel"}, {L"powerpoint", L"powerpnt"}, {L"outlook", L"outlook"},
        {L"access", L"msaccess"}, {L"chrome", L"chrome"}, {L"firefox", L"firefox"}, {L"edge", L"msedge"}};
    std::wstring exe = t;
    for (auto & a : alias)
        if (t == a.first) exe = a.second;
    if (exe.find_first_of(L"\\/ ") == std::wstring::npos && registeredApp(exe)) return {t, exe + L".exe", {}};
    if (found.size() == 1) return {found[0].name, found[0].path, {}};
    return {L"", L"", found};
}

// ------------------------------------------------------ base JSON portable ----
// termchat-base.json à côté de l'exécutable (sinon dans %APPDATA%\TermChat) :
// les demandes déjà réussies sont rejouées sans le modèle. Fichier modifiable à la main.
inline std::wstring basePath() {
    std::wstring p = exeDir() + L"\\termchat-base.json";
    if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) return p;
    HANDLE f = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return dataPath(L"termchat-base.json");
    DWORD n;
    const char * empty = "{\n  \"demandes\": {}\n}\n";
    WriteFile(f, empty, (DWORD) strlen(empty), &n, nullptr);
    CloseHandle(f);
    return p;
}
inline nlohmann::json loadBase() {
    std::string data;
    if (readFile(basePath(), data, 4u << 20)) {
        auto j = nlohmann::json::parse(data, nullptr, false);
        if (j.is_object() && j.contains("demandes") && j["demandes"].is_object()) return j;
    }
    return {{"demandes", nlohmann::json::object()}};
}
inline void saveBase(const nlohmann::json & j) {
    writeFile(basePath(), j.dump(2, ' ', false, nlohmann::json::error_handler_t::replace));
}
inline bool recall(const std::string & question, std::string & type, std::string & value) {
    auto j = loadBase();
    auto & all = j["demandes"];
    auto it = all.find(narrow(normalize(question)));
    if (it == all.end() || !it->is_object()) return false;
    auto t = it->find("type"), v = it->find("valeur");
    if (t == it->end() || v == it->end() || !t->is_string() || !v->is_string()) return false;
    type = t->get<std::string>();
    value = v->get<std::string>();
    return !value.empty();
}
inline void learn(const std::string & question, const std::string & type, const std::string & value) {
    std::wstring key = normalize(question);
    if (key.find(L' ') == std::wstring::npos || key.size() > 200) return;   // trop vague pour être rejoué
    auto j = loadBase();
    if (j["demandes"].size() >= 500) return;
    j["demandes"][narrow(key)] = {{"type", type}, {"valeur", value}};
    j["derniere"] = narrow(key);
    saveBase(j);
}
inline std::string forget(const std::string & question) {
    auto j = loadBase();
    std::string key = question.empty() ? (j.contains("derniere") && j["derniere"].is_string() ? j["derniere"].get<std::string>() : "")
                                       : narrow(normalize(question));
    if (key.empty() || !j["demandes"].erase(key)) return "";
    saveBase(j);
    return key;
}

} // namespace tc
