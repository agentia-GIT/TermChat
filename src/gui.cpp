// Partie "paramètres" : réglage du modèle, test, installation et mise à jour.
#include "common.h"
#include "gui.h"
#include "update.h"

#include <commctrl.h>
#include <commdlg.h>
#include <atomic>
#include <cstdio>

namespace tc {
namespace {

std::wstring g_exe;      // chemin au démarrage : une mise à jour renomme le fichier en cours

enum { ID_MODEL = 100, ID_BROWSE, ID_GPU, ID_CTX, ID_MAX, ID_TEMP, ID_KEEP, ID_SYSTEM, ID_SAVE, ID_UNLOAD,
       ID_LOG, ID_INPUT, ID_SEND, ID_STOP, ID_CLEAR, ID_STATUS,
       ID_MEM, ID_FORGET, ID_TOKEN, ID_UPDATE, ID_AUTO, ID_INSTALL, ID_WEB, ID_NOGUARD, ID_PRELOAD };
const UINT WM_FRAME = WM_APP + 1, WM_FINISHED = WM_APP + 2, WM_UPDATE = WM_APP + 3;
bool g_updating = false;

HWND g_win;
HFONT g_font;
int g_dpi = 96;
std::atomic<bool> g_cancel{false};
bool g_busy = false;
std::vector<Message> g_history;
std::string g_answer;

int S(int v) { return MulDiv(v, g_dpi, 96); }
HWND item(int id) { return GetDlgItem(g_win, id); }

HWND add(const wchar_t * cls, const wchar_t * text, DWORD style, int id, DWORD ex = 0) {
    HWND h = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, g_win,
                             (HMENU) (INT_PTR) id, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(h, WM_SETFONT, (WPARAM) g_font, TRUE);
    return h;
}
void place(int id, int x, int y, int w, int h) { MoveWindow(item(id), x, y, w, h, TRUE); }

std::wstring getText(int id) {
    int n = GetWindowTextLengthW(item(id));
    std::wstring s(n + 1, 0);
    GetWindowTextW(item(id), &s[0], n + 1);
    s.resize(n);
    return s;
}
void setText(int id, const std::string & s) { SetWindowTextW(item(id), widen(s).c_str()); }
void status(const std::string & s) { setText(ID_STATUS, s); }

void append(const std::string & s) {
    std::string crlf;
    for (char c : s) { if (c == '\n') crlf += "\r\n"; else crlf += c; }
    int end = GetWindowTextLengthW(item(ID_LOG));
    SendMessageW(item(ID_LOG), EM_SETSEL, end, end);
    SendMessageW(item(ID_LOG), EM_REPLACESEL, FALSE, (LPARAM) widen(crlf).c_str());
}

bool save() {
    Config c;
    c.model = trim(narrow(getText(ID_MODEL)));
    if (c.model.size() > 1 && c.model.front() == '"' && c.model.back() == '"') c.model = c.model.substr(1, c.model.size() - 2);
    auto num = [](int id, int lo, int hi, int def) {
        std::wstring t = getText(id);
        if (t.empty()) return def;
        return std::max(lo, std::min(hi, _wtoi(t.c_str())));
    };
    c.gpu_layers = num(ID_GPU, 0, 999, c.gpu_layers);
    c.ctx = num(ID_CTX, 512, 262144, c.ctx);
    c.max_tokens = num(ID_MAX, 16, 65536, c.max_tokens);
    c.keep_minutes = num(ID_KEEP, 0, 1440, c.keep_minutes);
    c.memory = num(ID_MEM, 0, 200, c.memory);
    std::wstring t = getText(ID_TEMP);
    std::replace(t.begin(), t.end(), L',', L'.');
    if (!t.empty()) c.temperature = std::max(0.0f, std::min(2.0f, (float) _wtof(t.c_str())));
    c.auto_run = SendMessageW(item(ID_AUTO), BM_GETCHECK, 0, 0) == BST_CHECKED;
    c.web = SendMessageW(item(ID_WEB), BM_GETCHECK, 0, 0) == BST_CHECKED;
    c.no_guard = SendMessageW(item(ID_NOGUARD), BM_GETCHECK, 0, 0) == BST_CHECKED;
    c.preload = SendMessageW(item(ID_PRELOAD), BM_GETCHECK, 0, 0) == BST_CHECKED;
    c.system = narrow(getText(ID_SYSTEM));
    for (auto & ch : c.system) if (ch == '\r' || ch == '\n') ch = ' ';
    if (!saveConfig(c)) { status("Impossible d'enregistrer la configuration."); return false; }
    status("Configuration enregistrée : " + narrow(configPath()));
    return true;
}

void browse() {
    wchar_t file[32768] = L"";
    OPENFILENAMEW o = {};
    o.lStructSize = sizeof o;
    o.hwndOwner = g_win;
    o.lpstrFilter = L"Modèles GGUF (*.gguf)\0*.gguf\0Tous les fichiers\0*.*\0";
    o.lpstrFile = file;
    o.nMaxFile = 32768;
    o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&o)) SetWindowTextW(item(ID_MODEL), file);
}

struct Job { std::vector<Message> history; };
struct Frame { char type; std::string text; };

DWORD WINAPI worker(void * p) {
    Job * job = (Job *) p;
    wchar_t dir[32768];
    DWORD n = GetCurrentDirectoryW(32768, dir);
    bool ok = ask(narrow(std::wstring(dir, n)), job->history, [](char t, const std::string & s) {
        if (g_cancel) return false;
        if (t != 'K') PostMessageW(g_win, WM_FRAME, 0, (LPARAM) new Frame{t, s});
        return true;
    });
    delete job;
    PostMessageW(g_win, WM_FINISHED, ok, 0);
    return 0;
}

void busy(bool b) {
    g_busy = b;
    EnableWindow(item(ID_SEND), !b);
    EnableWindow(item(ID_CLEAR), !b);
    EnableWindow(item(ID_STOP), b);
}

void send() {
    if (g_busy || g_updating) return;
    std::string q = trim(narrow(getText(ID_INPUT)));
    if (q.empty() || !save()) return;
    setText(ID_INPUT, "");
    append("Vous : " + q + "\nTermChat : ");
    g_history.push_back({"user", q});
    g_answer.clear();
    g_cancel = false;
    busy(true);
    status("Génération en cours...");
    CloseHandle(CreateThread(nullptr, 0, worker, new Job{g_history}, 0, nullptr));
}

void unload() {
    std::string err;
    if (g_busy) { status("Arrêtez d'abord la réponse en cours."); return; }
    HANDLE h = connectServer(false, err);
    if (h == INVALID_HANDLE_VALUE) { status("Aucun modèle en mémoire."); return; }
    sendFrame(h, 'X');
    char t; std::string s;
    recvFrame(h, t, s);
    CloseHandle(h);
    status("Modèle déchargé.");
}

struct UpdateJob { bool install; upd::Release release; std::string message; bool ok = false; };

DWORD WINAPI updateWorker(void * p) {
    UpdateJob * j = (UpdateJob *) p;
    try {
        if (j->install) j->ok = upd::install(j->release, j->message);
        else j->ok = upd::check(j->release, j->message);
    } catch (const std::exception & e) { j->ok = false; j->message = e.what(); }
    PostMessageW(g_win, WM_UPDATE, 0, (LPARAM) j);
    return 0;
}
void startUpdate(bool install, const upd::Release & r = {}) {
    g_updating = true;
    EnableWindow(item(ID_UPDATE), FALSE);
    EnableWindow(item(ID_SEND), FALSE);
    status(install ? "Téléchargement et installation..." : "Recherche d'une mise à jour...");
    CloseHandle(CreateThread(nullptr, 0, updateWorker, new UpdateJob{install, r, ""}, 0, nullptr));
}
void checkUpdate() {
    if (g_busy || g_updating) return;
    std::string token = trim(narrow(getText(ID_TOKEN)));
    if (!token.empty()) {
        if (!upd::saveToken(token)) { status("Impossible d'enregistrer le jeton."); return; }
        setText(ID_TOKEN, "");
    }
    startUpdate(false);
}
void updateDone(UpdateJob * j) {
    g_updating = false;
    EnableWindow(item(ID_UPDATE), TRUE);
    EnableWindow(item(ID_SEND), TRUE);
    status(j->message);
    if (!j->ok) {
        MessageBoxW(g_win, widen(j->message).c_str(), L"TermChat - mise à jour", MB_ICONWARNING);
    } else if (j->install) {
        MessageBoxW(g_win, L"Mise à jour installée. TermChat va redémarrer.", L"TermChat", MB_ICONINFORMATION);
        upd::restart(g_exe);
        DestroyWindow(g_win);
    } else if (!j->release.version.empty()) {
        std::wstring q = L"La version " + widen(j->release.version) + L" est disponible (installée : " + widen(VERSION) + L").\nL'installer maintenant ?";
        if (MessageBoxW(g_win, q.c_str(), L"TermChat - mise à jour", MB_YESNO | MB_ICONQUESTION) == IDYES)
            startUpdate(true, j->release);
    }
    delete j;
}

DWORD WINAPI preloadWorker(void *) { preloadModel(); return 0; }

// Démarrage automatique (registre de l'utilisateur) et chargement immédiat du modèle.
void applyLoading() {
    Config c = loadConfig();
    std::wstring exe = installDir() + L"\\mj.exe", run = L"\"" + exe + L"\" --preload";
    HKEY k;
    if (!RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &k)) {
        if (c.preload && GetFileAttributesW(exe.c_str()) != INVALID_FILE_ATTRIBUTES)
            RegSetValueExW(k, L"TermChat", 0, REG_SZ, (const BYTE *) run.c_str(), (DWORD) ((run.size() + 1) * sizeof(wchar_t)));
        else
            RegDeleteValueW(k, L"TermChat");
        RegCloseKey(k);
    }
    if (!c.model.empty()) CloseHandle(CreateThread(nullptr, 0, preloadWorker, nullptr, 0, nullptr));
}

void installMj() {
    if (g_busy || g_updating || !save()) return;
    std::string message;
    bool ok = upd::installCommand(message);
    status(message);
    if (ok) applyLoading();
    MessageBoxW(g_win, widen(message).c_str(), L"TermChat", ok ? MB_ICONINFORMATION : MB_ICONWARNING);
}

void layout() {
    RECT r; GetClientRect(g_win, &r);
    int W = r.right, H = r.bottom, m = S(12), row = S(26), gap = S(8), lab = S(150);
    int y = m;
    place(200, m, y + S(4), lab, row);
    place(ID_MODEL, m + lab, y, W - 2 * m - lab - S(108), row);
    place(ID_BROWSE, W - m - S(100), y, S(100), row);
    y += row + gap;
    const int ids[6] = {ID_GPU, ID_CTX, ID_MAX, ID_TEMP, ID_KEEP, ID_MEM};
    int col = (W - 2 * m - 5 * gap) / 6;
    for (int i = 0; i < 6; ++i) {
        place(210 + i, m + i * (col + gap), y, col, S(18));
        place(ids[i], m + i * (col + gap), y + S(18), col, row);
    }
    y += S(18) + row + gap;
    place(206, m, y + S(4), lab, row);
    place(ID_SYSTEM, m + lab, y, W - 2 * m - lab, row);
    y += row + gap;
    place(ID_SAVE, m, y, S(120), row);
    place(ID_UNLOAD, m + S(128), y, S(160), row);
    place(ID_FORGET, m + S(296), y, S(160), row);
    place(ID_INSTALL, m + S(464), y, S(220), row);
    place(ID_NOGUARD, m + S(696), y, std::max(S(120), W - 2 * m - S(696)), row);
    y += row + gap;
    place(ID_AUTO, m, y, W - 2 * m, row);
    y += row;
    place(ID_WEB, m, y, W - 2 * m, row);
    y += row;
    place(ID_PRELOAD, m, y, W - 2 * m, row);
    y += row + gap;
    place(207, m, y + S(4), lab, row);
    place(ID_TOKEN, m + lab, y, W - 2 * m - lab - S(208), row);
    place(ID_UPDATE, W - m - S(200), y, S(200), row);
    y += row + m;
    int bottom = H - m - S(20);
    int inputY = bottom - row - gap;
    place(ID_LOG, m, y, W - 2 * m, std::max(S(60), inputY - gap - y));
    place(ID_INPUT, m, inputY, W - 2 * m - 3 * S(96), row);
    place(ID_SEND, W - m - 3 * S(96) + gap, inputY, S(88), row);
    place(ID_STOP, W - m - 2 * S(96) + gap, inputY, S(88), row);
    place(ID_CLEAR, W - m - S(96) + gap, inputY, S(88), row);
    place(ID_STATUS, m, bottom, W - 2 * m, S(20));
}

void create() {
    Config c = loadConfig();
    const DWORD E = ES_AUTOHSCROLL | WS_TABSTOP, B = BS_PUSHBUTTON | WS_TABSTOP;
    add(L"STATIC", L"Modèle (.gguf)", 0, 200);
    add(L"EDIT", L"", E, ID_MODEL, WS_EX_CLIENTEDGE);
    add(L"BUTTON", L"Parcourir...", B, ID_BROWSE);
    const wchar_t * labels[6] = {L"Couches GPU (0=CPU)", L"Contexte (tokens)", L"Réponse max (tokens)",
                                 L"Température", L"Chargé (min, 0=toujours)", L"Mémoire (échanges)"};
    const int ids[6] = {ID_GPU, ID_CTX, ID_MAX, ID_TEMP, ID_KEEP, ID_MEM};
    for (int i = 0; i < 6; ++i) {
        add(L"STATIC", labels[i], 0, 210 + i);
        add(L"EDIT", L"", E | (ids[i] == ID_TEMP ? 0 : ES_NUMBER), ids[i], WS_EX_CLIENTEDGE);
    }
    add(L"STATIC", L"Consignes (facultatif)", 0, 206);
    add(L"EDIT", L"", E, ID_SYSTEM, WS_EX_CLIENTEDGE);
    add(L"BUTTON", L"Enregistrer", B, ID_SAVE);
    add(L"BUTTON", L"Décharger le modèle", B, ID_UNLOAD);
    add(L"BUTTON", L"Effacer la mémoire", B, ID_FORGET);
    add(L"BUTTON", L"Installer la commande mj", B, ID_INSTALL);
    add(L"BUTTON", L"Sans garde-fou", BS_AUTOCHECKBOX | WS_TABSTOP, ID_NOGUARD);
    SendMessageW(item(ID_NOGUARD), BM_SETCHECK, c.no_guard ? BST_CHECKED : BST_UNCHECKED, 0);
    add(L"BUTTON", L"Exécuter aussitôt les commandes sans risque (les autres restent à confirmer)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_AUTO);
    SendMessageW(item(ID_AUTO), BM_SETCHECK, c.auto_run ? BST_CHECKED : BST_UNCHECKED, 0);
    add(L"BUTTON", L"Autoriser la recherche sur le web (duck.ai et Wikipédia)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_WEB);
    SendMessageW(item(ID_WEB), BM_SETCHECK, c.web ? BST_CHECKED : BST_UNCHECKED, 0);
    add(L"BUTTON", L"Précharger le modèle à l'ouverture de Windows (après installation)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_PRELOAD);
    SendMessageW(item(ID_PRELOAD), BM_SETCHECK, c.preload ? BST_CHECKED : BST_UNCHECKED, 0);
    add(L"STATIC", L"Jeton GitHub (lecture)", 0, 207);
    add(L"EDIT", L"", E | ES_PASSWORD, ID_TOKEN, WS_EX_CLIENTEDGE);
    SendMessageW(item(ID_TOKEN), 0x1501 /*EM_SETCUEBANNER*/, TRUE,
                 (LPARAM) (upd::hasToken() ? L"jeton enregistré (saisir pour remplacer)" : L"à saisir une fois : dépôt privé"));
    add(L"BUTTON", L"Vérifier / Mettre à jour", B, ID_UPDATE);
    add(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, ID_LOG, WS_EX_CLIENTEDGE);
    SendMessageW(item(ID_LOG), EM_SETLIMITTEXT, 0x100000, 0);
    add(L"EDIT", L"", E, ID_INPUT, WS_EX_CLIENTEDGE);
    add(L"BUTTON", L"Envoyer", BS_DEFPUSHBUTTON | WS_TABSTOP, ID_SEND);
    add(L"BUTTON", L"Arrêter", B, ID_STOP);
    add(L"BUTTON", L"Effacer", B, ID_CLEAR);
    add(L"STATIC", L"", SS_PATHELLIPSIS, ID_STATUS);

    setText(ID_MODEL, c.model);
    setText(ID_GPU, std::to_string(c.gpu_layers));
    setText(ID_CTX, std::to_string(c.ctx));
    setText(ID_MAX, std::to_string(c.max_tokens));
    char t[16]; snprintf(t, sizeof t, "%.2f", c.temperature);
    setText(ID_TEMP, t);
    setText(ID_KEEP, std::to_string(c.keep_minutes));
    setText(ID_MEM, std::to_string(c.memory));
    setText(ID_SYSTEM, c.system);
    busy(false);
    status(std::string("TermChat ") + VERSION + " - les commandes proposées ne sont pas exécutées dans cette fenêtre.");
}

LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: g_win = h; create(); return 0;
        case WM_SIZE: layout(); return 0;
        case WM_GETMINMAXINFO: ((MINMAXINFO *) lp)->ptMinTrackSize = {S(780), S(520)}; return 0;
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case ID_BROWSE: browse(); break;
                case ID_SAVE: if (save() && !g_busy) applyLoading(); break;
                case ID_UNLOAD: unload(); break;
                case ID_INSTALL: installMj(); break;
                case ID_FORGET: saveMemory({}, 0); status("Mémoire de conversation effacée."); break;
                case ID_UPDATE: checkUpdate(); break;
                case ID_SEND: case IDOK: send(); break;
                case ID_STOP: g_cancel = true; status("Arrêt demandé..."); break;
                case ID_CLEAR: g_history.clear(); setText(ID_LOG, ""); break;
            }
            return 0;
        case WM_FRAME: {
            Frame * f = (Frame *) lp;
            if (f->type == 'T') { std::string c = sanitize(f->text); g_answer += c; append(c); }
            else if (f->type == 'S') status(f->text);
            else if (f->type == 'E') { status("Erreur"); append("[erreur] " + f->text); }
            delete f;
            return 0;
        }
        case WM_UPDATE: updateDone((UpdateJob *) lp); return 0;
        case WM_CLOSE:
            if (g_updating) { status("Mise à jour en cours, veuillez patienter..."); return 0; }
            break;
        case WM_FINISHED:
            if (wp && !g_answer.empty()) { g_history.push_back({"assistant", g_answer}); status("Prêt."); }
            else if (!g_history.empty()) g_history.pop_back();
            if (g_cancel) status("Réponse interrompue.");
            append("\n\n");
            busy(false);
            SetFocus(item(ID_INPUT));
            return 0;
        case WM_CTLCOLORSTATIC:
            if ((HWND) lp == item(ID_LOG)) {
                SetBkColor((HDC) wp, GetSysColor(COLOR_WINDOW));
                return (LRESULT) GetSysColorBrush(COLOR_WINDOW);
            }
            break;
        case WM_DESTROY: g_cancel = true; PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

} // namespace

int runGui() {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    g_exe = exePath();
    upd::cleanup();
    INITCOMMONCONTROLSEX icc = {sizeof icc, ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    HDC dc = GetDC(nullptr);
    g_dpi = GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(nullptr, dc);
    NONCLIENTMETRICSW nm = {}; nm.cbSize = sizeof nm;
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof nm, &nm, 0);
    g_font = CreateFontIndirectW(&nm.lfMessageFont);

    WNDCLASSW wc = {};
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hbrBackground = (HBRUSH) (COLOR_BTNFACE + 1);
    wc.lpszClassName = L"TermChatWindow";
    RegisterClassW(&wc);
    HWND w = CreateWindowExW(0, wc.lpszClassName, L"TermChat - réglage et test", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             CW_USEDEFAULT, CW_USEDEFAULT, S(880), S(700), nullptr, nullptr, inst, nullptr);
    ShowWindow(w, SW_SHOWNORMAL);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(w, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }
    return 0;
}

} // namespace tc
