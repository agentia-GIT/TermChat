// Partie "paramètres" : réglage du modèle, options, test, service et mise à jour.
// Interface dessinée à la main (cartes, interrupteurs, boutons arrondis) avec thème clair ou sombre.
#include "common.h"
#include "devices.h"
#include "gui.h"
#include "update.h"

#include <commctrl.h>
#include <commdlg.h>
#include <atomic>
#include <cstdio>
#include <map>

namespace tc {
namespace {

std::wstring g_exe;      // chemin au démarrage : une mise à jour renomme le fichier en cours

enum { ID_MODEL = 100, ID_BROWSE, ID_GPU, ID_CTX, ID_MAX, ID_TEMP, ID_KEEP, ID_SYSTEM, ID_SAVE, ID_UNLOAD,
       ID_LOG, ID_INPUT, ID_SEND, ID_STOP, ID_CLEAR,
       ID_MEM, ID_FORGET, ID_UPDATE, ID_UPDATE_EXE, ID_THEME, ID_CMDS, ID_AUTO, ID_GO, ID_WEB, ID_NOGUARD, ID_PRELOAD,
       ID_VOICE, ID_MIC, ID_SVC, ID_KILL, ID_OPTIMIZE };
const UINT WM_FRAME = WM_APP + 1, WM_FINISHED = WM_APP + 2, WM_UPDATE = WM_APP + 3, WM_VOICE = WM_APP + 4,
           WM_SERVICE = WM_APP + 5;
bool g_updating = false;

HWND g_win;
int g_dpi = 96;
std::atomic<bool> g_cancel{false};
bool g_busy = false, g_listening = false, g_svcOn = false;
HWND g_tip = nullptr;
std::vector<Message> g_history;
std::string g_answer;
std::wstring g_status;
int g_hover = 0;

int S(int v) { return MulDiv(v, g_dpi, 96); }
HWND item(int id) { return GetDlgItem(g_win, id); }

// ---------------------------------------------------------------- thème ----
struct Theme {
    bool dark;
    COLORREF bg, card, field, border, text, subtle, accent, accentHover, btn, btnHover, danger, green, trackOff;
};
Theme g_t;
int g_themePref = 0;   // 0 = suit Windows, 1 = sombre, 2 = clair
HBRUSH g_brField;
HFONT g_font, g_bold, g_title, g_small;

bool systemIsDark() {
    if (g_themePref == 1) return true;
    if (g_themePref == 2) return false;
    if (const wchar_t * e = _wgetenv(L"TERMCHAT_THEME")) return wcscmp(e, L"dark") == 0;
    DWORD v = 1, n = sizeof v;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &n);
    return v == 0;
}
void initTheme() {
    if (systemIsDark())
        g_t = {true, RGB(0x14, 0x16, 0x1B), RGB(0x1D, 0x20, 0x27), RGB(0x12, 0x14, 0x19), RGB(0x2C, 0x30, 0x3A), RGB(0xE6, 0xE8, 0xEC),
               RGB(0x8E, 0x94, 0xA3), RGB(0x4C, 0x8D, 0xFF), RGB(0x6A, 0xA1, 0xFF), RGB(0x2A, 0x2E, 0x38), RGB(0x36, 0x3B, 0x47),
               RGB(0xE5, 0x53, 0x4B), RGB(0x3F, 0xB9, 0x50), RGB(0x40, 0x45, 0x52)};
    else
        g_t = {false, RGB(0xF3, 0xF5, 0xF9), RGB(0xFF, 0xFF, 0xFF), RGB(0xF3, 0xF5, 0xF9), RGB(0xE1, 0xE5, 0xEC), RGB(0x1B, 0x1F, 0x29),
               RGB(0x6B, 0x72, 0x80), RGB(0x2F, 0x6B, 0xFF), RGB(0x1F, 0x5A, 0xEE), RGB(0xE8, 0xEC, 0xF3), RGB(0xDA, 0xE0, 0xEA),
               RGB(0xD6, 0x42, 0x3A), RGB(0x1F, 0x9D, 0x55), RGB(0xC7, 0xCD, 0xD8)};
    if (g_brField) DeleteObject(g_brField);
    g_brField = CreateSolidBrush(g_t.field);
}
HFONT makeFont(int pt, int weight, const wchar_t * face = L"Segoe UI") {
    return CreateFontW(-MulDiv(pt, g_dpi, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
}
void applyWindowTheme(HWND h, bool scroll) {
    typedef HRESULT (WINAPI * SetWinTheme)(HWND, LPCWSTR, LPCWSTR);
    typedef HRESULT (WINAPI * DwmSet)(HWND, DWORD, LPCVOID, DWORD);
    if (HMODULE ux = LoadLibraryW(L"uxtheme.dll"))
        if (auto f = (SetWinTheme) GetProcAddress(ux, "SetWindowTheme"))
            if (scroll) f(h, g_t.dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    if (!scroll)
        if (HMODULE dw = LoadLibraryW(L"dwmapi.dll"))
            if (auto f = (DwmSet) GetProcAddress(dw, "DwmSetWindowAttribute")) {
                BOOL dark = g_t.dark; int round = 2;           // 20 = barre de titre sombre, 33 = coins arrondis
                f(h, 20, &dark, sizeof dark);
                f(h, 33, &round, sizeof round);
            }
}

// -------------------------------------------------------------- dessin ----
void roundBox(HDC dc, const RECT & r, int radius, COLORREF fill, COLORREF line) {
    HPEN pen = CreatePen(PS_SOLID, 1, line);
    HBRUSH br = CreateSolidBrush(fill);
    HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, br);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius * 2, radius * 2);
    SelectObject(dc, op); SelectObject(dc, ob);
    DeleteObject(pen); DeleteObject(br);
}
void text(HDC dc, const std::wstring & s, RECT r, COLORREF c, HFONT f, UINT flags = DT_LEFT | DT_SINGLELINE | DT_VCENTER) {
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c);
    HGDIOBJ of = SelectObject(dc, f);
    DrawTextW(dc, s.c_str(), -1, &r, flags | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(dc, of);
}

struct Label { RECT r; std::wstring s; int kind; };    // 0 = petit libellé, 1 = titre de carte, 2 = texte explicatif sur plusieurs lignes
std::vector<Label> g_labels;
std::vector<RECT> g_cards, g_fields;
RECT g_titleR, g_subR, g_pillR, g_statusR;
std::map<int, bool> g_on;                              // interrupteurs

bool isToggle(int id) { return id == ID_AUTO || id == ID_WEB || id == ID_NOGUARD || id == ID_PRELOAD || id == ID_VOICE; }
bool onCard(int id) { return id != ID_SVC && id != ID_KILL; }
bool isOn(int id) { return g_on[id]; }
void setOn(int id, bool v) { g_on[id] = v; if (item(id)) InvalidateRect(item(id), nullptr, TRUE); }

void drawButton(const DRAWITEMSTRUCT * d) {
    const int id = (int) d->CtlID;
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    const bool disabled = (d->itemState & ODS_DISABLED) != 0, pressed = (d->itemState & ODS_SELECTED) != 0;
    const bool hover = g_hover == id, focus = (d->itemState & ODS_FOCUS) != 0;
    HBRUSH back = CreateSolidBrush(onCard(id) ? g_t.card : g_t.bg);
    FillRect(dc, &r, back);
    DeleteObject(back);
    wchar_t label[128]; GetWindowTextW(d->hwndItem, label, 128);

    if (isToggle(id)) {
        const bool on = isOn(id);
        int th = S(20), tw = S(38), ty = (r.bottom - r.top - th) / 2;
        RECT tr = {r.left + S(2), ty, r.left + S(2) + tw, ty + th};
        COLORREF track = disabled ? g_t.trackOff : (on ? (hover ? g_t.accentHover : g_t.accent) : g_t.trackOff);
        roundBox(dc, tr, th / 2, track, track);
        int kd = th - S(6), kx = on ? tr.right - kd - S(3) : tr.left + S(3);
        RECT k = {kx, tr.top + S(3), kx + kd, tr.top + S(3) + kd};
        HBRUSH kb = CreateSolidBrush(RGB(255, 255, 255)); HPEN kp = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
        HGDIOBJ ob = SelectObject(dc, kb), op = SelectObject(dc, kp);
        Ellipse(dc, k.left, k.top, k.right, k.bottom);
        SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(kb); DeleteObject(kp);
        RECT tx = {tr.right + S(10), r.top, r.right, r.bottom};
        text(dc, label, tx, disabled ? g_t.subtle : g_t.text, g_font);
        if (focus) { RECT f = {r.left, r.top + S(1), r.right, r.bottom - S(1)}; DrawFocusRect(dc, &f); }
        return;
    }
    const bool primary = id == ID_SAVE || id == ID_SEND, danger = id == ID_KILL;
    COLORREF fill, line, fg;
    if (primary) { fill = line = pressed || hover ? g_t.accentHover : g_t.accent; fg = RGB(255, 255, 255); }
    else if (danger) { fill = g_t.btn; line = hover ? g_t.danger : g_t.btn; fg = g_t.danger; if (hover) fill = g_t.btnHover; }
    else { fill = pressed || hover ? g_t.btnHover : g_t.btn; line = fill; fg = g_t.text; }
    if (id == ID_SVC) { fg = g_svcOn ? g_t.danger : g_t.green; }
    if (disabled) { fill = line = g_t.btn; fg = g_t.subtle; }
    if (focus && !disabled) line = g_t.accent;
    roundBox(dc, r, S(8), fill, line);
    text(dc, label, r, fg, id == ID_SAVE || id == ID_SEND ? g_bold : g_font, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
}

LRESULT CALLBACK buttonProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_MOUSEMOVE && g_hover != (int) id) {
        g_hover = (int) id;
        TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0};
        TrackMouseEvent(&t);
        InvalidateRect(h, nullptr, FALSE);
    } else if (msg == WM_MOUSELEAVE) {
        g_hover = 0;
        InvalidateRect(h, nullptr, FALSE);
    } else if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(h, buttonProc, id);
    }
    return DefSubclassProc(h, msg, wp, lp);
}

// ----------------------------------------------------------- utilitaires ----
HWND add(const wchar_t * cls, const wchar_t * label, DWORD style, int id, HFONT font = nullptr) {
    HWND h = CreateWindowExW(0, cls, label, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, g_win,
                             (HMENU) (INT_PTR) id, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(h, WM_SETFONT, (WPARAM) (font ? font : g_font), TRUE);
    return h;
}
HWND addButton(const wchar_t * label, int id) {
    HWND h = add(L"BUTTON", label, BS_OWNERDRAW | WS_TABSTOP, id);
    SetWindowSubclass(h, buttonProc, id, 0);
    return h;
}
HWND addEdit(int id, DWORD extra = 0) {
    HWND h = add(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP | extra, id);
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
void status(const std::string & s) {
    g_status = widen(s);
    if (g_win) InvalidateRect(g_win, &g_statusR, FALSE);
}

void append(const std::string & s) {
    std::string crlf;
    for (char c : s) { if (c == '\n') crlf += "\r\n"; else crlf += c; }
    int end = GetWindowTextLengthW(item(ID_LOG));
    SendMessageW(item(ID_LOG), EM_SETSEL, end, end);
    SendMessageW(item(ID_LOG), EM_REPLACESEL, FALSE, (LPARAM) widen(crlf).c_str());
}

std::string unquote(std::string s) {
    s = trim(s);
    if (s.size() > 1 && s.front() == '"' && s.back() == '"') s = s.substr(1, s.size() - 2);
    return s;
}

bool save() {
    Config c;
    c.model = unquote(narrow(getText(ID_MODEL)));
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
    c.auto_run = isOn(ID_AUTO);
    c.web = isOn(ID_WEB);
    c.no_guard = isOn(ID_NOGUARD);
    c.preload = isOn(ID_PRELOAD);
    c.voice = isOn(ID_VOICE);
    c.system = narrow(getText(ID_SYSTEM));
    for (auto & ch : c.system) if (ch == '\r' || ch == '\n') ch = ' ';
    if (!saveConfig(c)) { status("Impossible d'enregistrer la configuration."); return false; }
    status("Configuration enregistrée : " + narrow(configPath()));
    return true;
}

void browseFor(int target, const wchar_t * filter) {
    wchar_t file[32768] = L"";
    OPENFILENAMEW o = {};
    o.lStructSize = sizeof o;
    o.hwndOwner = g_win;
    o.lpstrFilter = filter;
    o.lpstrFile = file;
    o.nMaxFile = 32768;
    o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&o)) SetWindowTextW(item(target), file);
}

// Les boutons d'action dépendent de l'état courant.
void refreshButtons() {
    const bool idle = !g_busy && !g_updating && !g_listening;
    EnableWindow(item(ID_SEND), idle);
    EnableWindow(item(ID_CLEAR), !g_busy);
    EnableWindow(item(ID_STOP), g_busy);
    EnableWindow(item(ID_MIC), idle && isOn(ID_VOICE));
    SetWindowTextW(item(ID_SVC), g_svcOn ? L"Arrêter le service" : L"Démarrer le service");
    for (int id : {ID_SEND, ID_CLEAR, ID_STOP, ID_MIC, ID_SVC}) InvalidateRect(item(id), nullptr, TRUE);
}

void busy(bool b) { g_busy = b; refreshButtons(); }

// ------------------------------------------------------------ conversation ----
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

DWORD WINAPI micWorker(void *) {
    std::string t, err;
    bool ok = listen(t, err);
    PostMessageW(g_win, WM_VOICE, ok, (LPARAM) new std::string(ok ? t : err));
    return 0;
}

void send() {
    if (g_busy || g_updating || g_listening) return;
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

void dictate() {
    if (g_busy || g_updating || g_listening || !save()) return;
    g_listening = true;
    refreshButtons();
    status("Parlez maintenant...");
    CloseHandle(CreateThread(nullptr, 0, micWorker, nullptr, 0, nullptr));
}

// ----------------------------------------------------------------- service ----
DWORD WINAPI startWorker(void *) { preloadModel(); PostMessageW(g_win, WM_SERVICE, 0, 0); return 0; }

void refreshService() {
    bool on = serviceRunning();
    if (on == g_svcOn) return;
    g_svcOn = on;
    refreshButtons();
    InvalidateRect(g_win, &g_pillR, FALSE);
}

void toggleService() {
    if (g_busy) { status("Arrêtez d'abord la réponse en cours."); return; }
    if (g_svcOn) {
        std::string err;
        HANDLE h = connectServer(false, err);
        if (h != INVALID_HANDLE_VALUE) {
            sendFrame(h, 'X');
            char t; std::string s;
            recvFrame(h, t, s);
            CloseHandle(h);
        }
        status("Service arrêté, modèle déchargé.");
        Sleep(200);
        refreshService();
    } else {
        if (!save()) return;
        status("Démarrage du service et chargement du modèle...");
        CloseHandle(CreateThread(nullptr, 0, startWorker, nullptr, 0, nullptr));
    }
}

void killAll() {
    if (MessageBoxW(g_win, L"Terminer tous les autres processus mj.exe et TermChat.exe de votre session ?\n"
                           L"(Cette fenêtre reste ouverte. Une réponse en cours dans une console sera interrompue.)",
                    L"TermChat", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    int n = killOthers();
    status(n ? std::to_string(n) + " processus fermé(s)." : "Aucun autre processus mj.exe à fermer.");
    Sleep(300);
    refreshService();
}

bool g_updFull = true;      // mode choisi pour la mise à jour en cours
struct UpdateJob { bool install; bool full; upd::Release release; std::string message; bool ok = false; };

DWORD WINAPI updateWorker(void * p) {
    UpdateJob * j = (UpdateJob *) p;
    try {
        if (j->install) j->ok = upd::install(j->release, j->full, j->message);
        else {
            j->ok = upd::check(j->release, j->message);
            if (j->ok && j->full) j->message += "\n" + upd::componentsReport();
        }
    } catch (const std::exception & e) { j->ok = false; j->message = e.what(); }
    PostMessageW(g_win, WM_UPDATE, 0, (LPARAM) j);
    return 0;
}
void startUpdate(bool install, const upd::Release & r = {}) {
    EnableWindow(item(ID_UPDATE_EXE), FALSE);
    g_updating = true;
    refreshButtons();
    EnableWindow(item(ID_UPDATE), FALSE);
    status(install ? "Téléchargement et installation..." : "Recherche d'une mise à jour...");
    CloseHandle(CreateThread(nullptr, 0, updateWorker, new UpdateJob{install, g_updFull, r, ""}, 0, nullptr));
}
void checkUpdate(bool full) {
    if (g_busy || g_updating) return;
    g_updFull = full;
    startUpdate(false);
}
void updateDone(UpdateJob * j) {
    g_updating = false;
    refreshButtons();
    EnableWindow(item(ID_UPDATE), TRUE);
    EnableWindow(item(ID_UPDATE_EXE), TRUE);
    status(j->message);
    if (!j->ok) {
        MessageBoxW(g_win, widen(j->message).c_str(), L"TermChat - mise à jour", MB_ICONWARNING);
    } else if (j->install) {
        MessageBoxW(g_win, L"Mise à jour installée. TermChat va redémarrer.", L"TermChat", MB_ICONINFORMATION);
        upd::restart(g_exe);
        DestroyWindow(g_win);
    } else if (j->release.version.empty()) {
        if (j->full) MessageBoxW(g_win, widen(j->message).c_str(), L"TermChat - mise à jour", MB_ICONINFORMATION);
    } else {
        std::wstring q = widen(j->message) + L"\n(version installée : " + widen(VERSION) + L")\n\n" +
                         (g_updFull ? L"Installer la mise à jour complète (exécutable + fichiers) ?" : L"Installer l'exécutable seulement ?");
        if (MessageBoxW(g_win, q.c_str(), L"TermChat - mise à jour", MB_YESNO | MB_ICONQUESTION) == IDYES)
            startUpdate(true, j->release);
    }
    delete j;
}

DWORD WINAPI preloadWorker(void *) { preloadModel(); PostMessageW(g_win, WM_SERVICE, 0, 0); return 0; }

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

// -------------------------------------------------------------- disposition ----
void layout() {
    RECT cr; GetClientRect(g_win, &cr);
    const int W = cr.right, H = cr.bottom, m = S(20), pad = S(16), gap = S(10), FH = S(34), LH = S(18);
    g_cards.clear(); g_fields.clear(); g_labels.clear();

    auto label = [&](int x, int y, int w, const wchar_t * s, int kind = 0, int h = 0) {
        g_labels.push_back({{x, y, x + w, y + (h ? h : kind == 1 ? S(22) : LH)}, s, kind});
    };
    auto field = [&](int id, int x, int y, int w) {
        g_fields.push_back({x, y, x + w, y + FH});
        place(id, x + S(10), y + (FH - S(20)) / 2, w - S(20), S(20));
    };

    int y = m;
    g_titleR = {m, y, m + S(320), y + S(30)};
    g_subR = {m, y + S(30), m + S(640), y + S(50)};
    const int bh = S(36), killW = S(190), svcW = S(176), pillW = S(150);
    place(ID_KILL, W - m - killW, y + S(6), killW, bh);
    place(ID_SVC, W - m - killW - S(8) - svcW, y + S(6), svcW, bh);
    g_pillR = {W - m - killW - S(8) - svcW - S(10) - pillW, y + S(6), W - m - killW - S(8) - svcW - S(10), y + S(6) + bh};
    y += S(62);

    const int colGap = S(12), leftW = (W - 2 * m - colGap) * 56 / 100, rightW = W - 2 * m - colGap - leftW, rx = m + leftW + colGap;
    const int topY = y;

    // ---------- colonne de gauche : Modèle
    int x0 = m + pad, iw = leftW - 2 * pad, top = y, cy = y + pad;
    label(x0, cy, S(200), L"Modèle", 1);
    place(ID_OPTIMIZE, m + leftW - pad - S(130), cy - S(4), S(130), S(30));
    cy += S(28);
    label(x0, cy, iw, L"Choisissez le modèle d'IA, puis « Optimiser » règle le reste selon votre ordinateur.", 2);
    cy += LH + S(6);
    label(x0, cy, S(300), L"Fichier du modèle (.gguf)");
    field(ID_MODEL, x0, cy + LH, iw - S(120));
    place(ID_BROWSE, x0 + iw - S(110), cy + LH, S(110), FH);
    cy += LH + FH + gap;
    const wchar_t * labels[6] = {L"Couches GPU (0 = CPU)", L"Contexte (tokens)", L"Réponse max (tokens)",
                                 L"Température", L"Chargé (min, 0 = toujours)", L"Mémoire (échanges)"};
    const int ids[6] = {ID_GPU, ID_CTX, ID_MAX, ID_TEMP, ID_KEEP, ID_MEM};
    const int col3 = (iw - 2 * gap) / 3;
    for (int i = 0; i < 6; ++i) {
        int x = x0 + (i % 3) * (col3 + gap), yy = cy + (i / 3) * (LH + FH + gap);
        label(x, yy, col3, labels[i]);
        field(ids[i], x, yy + LH, col3);
    }
    cy += 2 * (LH + FH + gap);
    label(x0, cy, S(300), L"Consignes supplémentaires (facultatif)");
    field(ID_SYSTEM, x0, cy + LH, iw);
    cy += LH + FH + pad;
    g_cards.push_back({m, top, m + leftW, cy});
    y = cy + S(12);

    // ---------- colonne de gauche : Options
    top = y; cy = y + pad;
    label(x0, cy, S(200), L"Options", 1);
    place(ID_THEME, m + leftW - pad - S(150), cy - S(4), S(150), S(30));
    cy += S(28);
    label(x0, cy, iw, L"Cochez ce que mj a le droit de faire sans vous redemander.", 2);
    cy += LH + S(6);
    const int optIds[5] = {ID_AUTO, ID_NOGUARD, ID_WEB, ID_PRELOAD, ID_VOICE};
    for (int i = 0; i < 5; ++i) place(optIds[i], x0, cy + i * S(30), iw, S(30));
    cy += 5 * S(30) + pad;
    g_cards.push_back({m, top, m + leftW, cy});
    const int leftBottom = cy;

    // ---------- colonne de droite : Console
    x0 = rx + pad; iw = rightW - 2 * pad;
    y = topY; top = y; cy = y + pad;
    label(x0, cy, S(300), L"Console : votre assistant", 1);
    cy += S(28);
    label(x0, cy, iw, L"Dans la console, tapez mj suivi d'une phrase : TermChat la comprend et exécute l'action, sans explication. "
                      L"Exemples : mj ouvre word, mj va dans mes documents, mj quelle est mon adresse IP. "
                      L"Go mj installe la commande si besoin puis ouvre la console ; « Commandes mj » liste toutes les commandes.", 2, S(78));
    cy += S(82);
    place(ID_GO, x0, cy, S(160), FH);
    place(ID_CMDS, x0 + S(170), cy, S(190), FH);
    cy += FH + pad;
    g_cards.push_back({rx, top, W - m, cy});
    y = cy + S(12);

    // ---------- colonne de droite : Gestion du modèle
    top = y; cy = y + pad;
    label(x0, cy, S(300), L"Gestion du modèle", 1);
    cy += S(30);
    struct Row { int id; const wchar_t * text; };
    const Row rows[3] = {
        {ID_SAVE, L"Sauvegarde tous les réglages de cette fenêtre. À faire après chaque modification pour qu'ils soient pris en compte."},
        {ID_UNLOAD, L"Retire le modèle de la mémoire de l'ordinateur pour la libérer. Il se recharge tout seul à la prochaine demande."},
        {ID_FORGET, L"Oublie les échanges précédents que mj garde en tête. Utile après un changement de modèle ou si les réponses dérapent."}};
    const int btnW = S(160);
    for (const Row & r : rows) {
        place(r.id, x0, cy, btnW, FH);
        label(x0 + btnW + gap, cy - S(2), iw - btnW - gap, r.text, 2, S(52));
        cy += S(56);
    }
    cy += pad - S(4);
    g_cards.push_back({rx, top, W - m, cy});
    y = cy + S(12);

    // ---------- colonne de droite : Mises à jour
    top = y; cy = y + pad;
    label(x0, cy, S(300), L"Mises à jour", 1);
    cy += S(28);
    label(x0, cy, iw, L"Cherche sur GitHub une nouvelle version de TermChat (dépôt public, aucun identifiant nécessaire). « Complète » remplace l'exécutable et ajoute les fichiers du paquet ; « Exécutable seulement » ne remplace que le programme.", 2, S(58));
    cy += S(62);
    const int upW = S(180);
    place(ID_UPDATE, x0, cy, upW, FH);
    place(ID_UPDATE_EXE, x0 + upW + gap, cy, upW, FH);
    cy += FH + pad;
    g_cards.push_back({rx, top, W - m, cy});
    const int rightBottom = cy;

    // ---------- conversation de test
    y = std::max(leftBottom, rightBottom) + S(12);
    x0 = m + pad; iw = W - 2 * m - 2 * pad;
    g_statusR = {m, H - S(30), W - m, H - S(8)};
    top = y;
    const int bottom = H - S(36);
    cy = y + pad;
    label(x0, cy, S(200), L"Test de conversation", 1);
    label(x0 + S(210), cy + S(3), iw - S(210), L"Pour vérifier que le modèle répond. Les commandes proposées ne sont pas exécutées ici : utilisez la console mj.", 2, LH);
    cy += S(28);
    const int inputY = bottom - pad - FH;
    const int logTop = cy, logBottom = inputY - gap;
    g_fields.push_back({x0, logTop, x0 + iw, std::max(logTop + S(40), logBottom)});
    place(ID_LOG, x0 + S(10), logTop + S(8), iw - S(20), std::max(S(24), logBottom - logTop - S(16)));
    const int bw[4] = {S(100), S(100), S(88), S(84)};
    const int ids2[4] = {ID_MIC, ID_SEND, ID_STOP, ID_CLEAR};
    int total = 0;
    for (int w : bw) total += w + gap;
    field(ID_INPUT, x0, inputY, iw - total);
    int bx = x0 + iw - total + gap;
    for (int i = 0; i < 4; ++i) { place(ids2[i], bx, inputY, bw[i], FH); bx += bw[i] + gap; }
    g_cards.push_back({m, top, W - m, bottom});
    InvalidateRect(g_win, nullptr, TRUE);
}

void addTip(int id, const wchar_t * text) {
    if (!g_tip || !item(id)) return;
    TOOLINFOW ti = {};
    ti.cbSize = sizeof ti;
    ti.uFlags = TTF_IDISHWND;
    ti.hwnd = g_win;
    ti.uId = (UINT_PTR) item(id);
    ti.lpszText = (LPWSTR) text;
    SendMessageW(g_tip, TTM_ADDTOOLW, 0, (LPARAM) &ti);
}

void makeTips() {
    g_tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
                            0, 0, 0, 0, g_win, nullptr, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(g_tip, TTM_SETMAXTIPWIDTH, 0, S(380));
    SendMessageW(g_tip, TTM_SETDELAYTIME, TTDT_INITIAL, 350);
    SendMessageW(g_tip, TTM_SETDELAYTIME, TTDT_AUTOPOP, 20000);
    struct Tip { int id; const wchar_t * text; };
    const Tip tips[] = {
        {ID_MODEL, L"Fichier du modèle d'intelligence artificielle (.gguf) qui comprend vos phrases. Choisissez un modèle « Instruct » : les autres comprennent mal les demandes."},
        {ID_BROWSE, L"Ouvre l'explorateur pour choisir le fichier .gguf sur votre disque."},
        {ID_OPTIMIZE, L"Analyse votre ordinateur (processeur, mémoire, carte graphique) et le modèle choisi, puis règle automatiquement les couches GPU, le contexte et la longueur des réponses. Rien n'est sauvegardé tant que vous ne cliquez pas sur Enregistrer."},
        {ID_GPU, L"Nombre de couches du modèle calculées par la carte graphique. 99 = tout sur la carte (le plus rapide), 0 = processeur seul. Si le modèle est trop gros pour la carte, baissez cette valeur."},
        {ID_CTX, L"Taille de la mémoire de travail du modèle, en tokens (un token vaut environ trois quarts de mot). Plus c'est grand, plus il retient de texte, mais plus il consomme de mémoire."},
        {ID_MAX, L"Longueur maximale d'une réponse, en tokens. Une commande est courte : 512 à 1024 suffisent."},
        {ID_TEMP, L"Créativité du modèle. 0 = réponses stables et précises (conseillé pour exécuter des commandes), 1 = réponses plus variées."},
        {ID_KEEP, L"Minutes pendant lesquelles le modèle reste en mémoire sans être utilisé. 0 = toujours chargé : les réponses sont immédiates, mais la mémoire reste occupée."},
        {ID_MEM, L"Nombre d'échanges récents que mj garde en tête pour comprendre des demandes comme « refais la même chose »."},
        {ID_SYSTEM, L"Consignes ajoutées au comportement de l'assistant, par exemple : « Réponds toujours en français »."},
        {ID_AUTO, L"Les commandes sans risque (afficher, lister, ouvrir un dossier...) s'exécutent aussitôt. Les autres demandent toujours une confirmation, sauf si « Sans garde-fou » est coché."},
        {ID_NOGUARD, L"ATTENTION : toutes les commandes s'exécutent sans confirmation, y compris celles qui modifient ou suppriment des fichiers. Décochez pour retrouver la demande de confirmation."},
        {ID_WEB, L"Autorise mj à chercher sur internet (duck.ai dans votre navigateur) et dans la documentation officielle Microsoft pour les questions techniques."},
        {ID_PRELOAD, L"Charge le modèle en arrière-plan à l'ouverture de Windows, pour que la première demande soit immédiate. Utilise de la mémoire en permanence."},
        {ID_VOICE, L"Active la saisie vocale avec le micro de cet ordinateur : bouton Dicter ici, ou « mj --voix » dans la console. Demande la reconnaissance vocale de Windows."},
        {ID_SAVE, L"Enregistre tous les réglages de la fenêtre. À faire après chaque modification."},
        {ID_UNLOAD, L"Retire le modèle de la mémoire pour la libérer. Il sera rechargé automatiquement à la prochaine demande."},
        {ID_FORGET, L"Efface l'historique des échanges que mj garde en mémoire. Utile après un changement de modèle."},
        {ID_GO, L"Installe la commande mj si ce n'est pas déjà fait, puis ouvre directement la console. Tapez-y « mj » suivi de votre demande."},
        {ID_THEME, L"Bascule l'apparence de la fenêtre entre le mode sombre et le mode clair. Le choix est conservé."},
        {ID_CMDS, L"Affiche la liste des commandes de base de mj, avec une phrase qui explique ce que fait chacune."},
        {ID_UPDATE, L"Mise à jour totale : télécharge le paquet complet de la dernière version (exécutable et fichiers d'accompagnement), supprime les anciens fichiers devenus inutiles et compare les composants tiers (moteur llama.cpp) à la dernière version de leur fournisseur."},
        {ID_UPDATE_EXE, L"Mise à jour légère : ne remplace que l'exécutable TermChat.exe par celui de la dernière version. Vos réglages sont conservés."},
        {ID_SVC, L"Démarre ou arrête le service mj en arrière-plan. Démarré, il garde le modèle chargé pour répondre vite ; arrêté, la mémoire est libérée."},
        {ID_KILL, L"Termine tous les autres processus mj.exe et TermChat.exe de votre session. À utiliser si mj se bloque (message « tube détenu par un autre programme »)."},
        {ID_LOG, L"Conversation de test : sert uniquement à vérifier que le modèle répond. Aucune commande n'est exécutée ici."},
        {ID_INPUT, L"Écrivez ici une demande de test, puis Entrée."},
        {ID_MIC, L"Dicter votre demande au micro (nécessite d'activer « Saisie vocale » dans les options)."},
        {ID_SEND, L"Envoie la demande au modèle."},
        {ID_STOP, L"Interrompt la réponse en cours."},
        {ID_CLEAR, L"Efface la conversation de test affichée."},
    };
    for (const Tip & t : tips) addTip(t.id, t.text);
}

// "Optimiser" : lit la machine et règle les champs numériques (sans enregistrer).
void optimizeNow() {
    Config c;
    c.model = unquote(narrow(getText(ID_MODEL)));
    Machine m = probeMachine();
    std::string report = optimize(c, m);
    if (!c.model.empty() && GetFileAttributesW(widen(c.model).c_str()) != INVALID_FILE_ATTRIBUTES) {
        setText(ID_GPU, std::to_string(c.gpu_layers));
        setText(ID_CTX, std::to_string(c.ctx));
        setText(ID_MAX, std::to_string(c.max_tokens));
        setText(ID_KEEP, std::to_string(c.keep_minutes));
        setText(ID_MEM, std::to_string(c.memory));
        char t[16]; snprintf(t, sizeof t, "%.2f", c.temperature);
        setText(ID_TEMP, t);
        status("Réglages optimisés pour cet ordinateur : cliquez sur Enregistrer pour les garder.");
    } else if (!c.model.empty()) {
        report = "Fichier du modèle introuvable : " + c.model;
    }
    MessageBoxW(g_win, widen(report).c_str(), L"TermChat - Optimiser", MB_ICONINFORMATION);
}

// "Go mj" : installe la commande si besoin, puis ouvre la console prête à l'emploi.
void goMj() {
    if (g_busy || g_updating || !save()) return;
    std::string message;
    if (!upd::installCommand(message)) { status(message); MessageBoxW(g_win, widen(message).c_str(), L"TermChat", MB_ICONWARNING); return; }
    applyLoading();
    wchar_t sys[MAX_PATH], prof[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH);
    DWORD pn = GetEnvironmentVariableW(L"USERPROFILE", prof, MAX_PATH);
    std::wstring cmd = std::wstring(sys) + L"\\cmd.exe";
    std::wstring line = L"cmd.exe /d /s /k \"title TermChat & echo. & echo   TermChat est pret. Tapez mj suivi de votre demande, par exemple : mj ouvre word & echo.\"";
    // le PATH de la nouvelle console doit contenir tout de suite le dossier de mj
    std::wstring oldPath(32768, 0);
    oldPath.resize(GetEnvironmentVariableW(L"PATH", &oldPath[0], 32768));
    SetEnvironmentVariableW(L"PATH", (installDir() + L";" + oldPath).c_str());
    STARTUPINFOW si = {}; si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    bool ok = CreateProcessW(cmd.c_str(), &line[0], nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr,
                             pn && pn < MAX_PATH ? prof : nullptr, &si, &pi) != 0;
    SetEnvironmentVariableW(L"PATH", oldPath.c_str());
    if (ok) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); status("Console ouverte : tapez mj suivi de votre demande."); }
    else status("Impossible d'ouvrir la console.");
}

void toggleTheme() {
    g_themePref = g_t.dark ? 2 : 1;
    Config c = loadConfig();
    c.theme = g_themePref;
    saveConfig(c);
    initTheme();
    applyWindowTheme(g_win, false);
    applyWindowTheme(item(ID_LOG), true);
    setText(ID_THEME, g_t.dark ? "Mode clair" : "Mode sombre");
    RedrawWindow(g_win, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

void showCommands() {
    MessageBoxW(g_win,
        L"Tapez ces commandes dans la console (invite de commandes) :\n\n"
        L"mj <phrase>\n    Exécute votre demande : ouvre une application, lance une commande, répond à une question.\n\n"
        L"mj\n    Ouvre une conversation continue (tapez exit pour quitter).\n\n"
        L"mj --voix\n    Vous dictez la demande au micro (option « Saisie vocale » à cocher).\n\n"
        L"mj --oubli\n    Efface la mémoire de conversation. À faire après un changement de modèle ou si les réponses dérapent.\n\n"
        L"mj --status\n    Indique quel modèle est chargé en mémoire.\n\n"
        L"mj --stop\n    Décharge le modèle de la mémoire pour la libérer.\n\n"
        L"mj --faux\n    Oublie la dernière demande apprise, si mj l'a mal comprise.\n\n"
        L"mj --base\n    Ouvre la base des demandes apprises (fichier JSON).\n\n"
        L"mj --config\n    Ouvre cette fenêtre de réglages.\n\n"
        L"mj --version / mj --help\n    Affiche la version / l'aide.",
        L"TermChat - commandes de base", MB_OK | MB_ICONINFORMATION);
}

void create() {
    Config c = loadConfig();
    addEdit(ID_MODEL);
    addButton(L"Parcourir...", ID_BROWSE);
    addButton(L"Optimiser", ID_OPTIMIZE);
    for (int id : {ID_GPU, ID_CTX, ID_MAX, ID_KEEP, ID_MEM}) addEdit(id, ES_NUMBER);
    addEdit(ID_TEMP);
    addEdit(ID_SYSTEM);

    struct T { int id; const wchar_t * text; bool on; };
    const T toggles[] = {
        {ID_AUTO, L"Exécuter aussitôt les commandes sans risque", c.auto_run != 0},
        {ID_NOGUARD, L"Sans garde-fou (aucune confirmation)", c.no_guard != 0},
        {ID_WEB, L"Autoriser la recherche web (duck.ai, documentation Microsoft)", c.web != 0},
        {ID_PRELOAD, L"Précharger le modèle à l'ouverture de Windows", c.preload != 0},
        {ID_VOICE, L"Saisie vocale (micro de cet ordinateur)", c.voice != 0},
    };
    for (auto & t : toggles) { addButton(t.text, t.id); g_on[t.id] = t.on; }

    addButton(L"Enregistrer", ID_SAVE);
    addButton(L"Décharger le modèle", ID_UNLOAD);
    addButton(L"Effacer la mémoire", ID_FORGET);
    addButton(L"Go mj", ID_GO);
    addButton(L"Commandes mj", ID_CMDS);
    addButton(g_t.dark ? L"Mode clair" : L"Mode sombre", ID_THEME);
    addButton(L"Mise à jour complète", ID_UPDATE);
    addButton(L"Exécutable seulement", ID_UPDATE_EXE);
    addButton(L"Démarrer le service", ID_SVC);
    addButton(L"Fermer tous les mj.exe", ID_KILL);

    add(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, ID_LOG);
    SendMessageW(item(ID_LOG), EM_SETLIMITTEXT, 0x100000, 0);
    addEdit(ID_INPUT);
    SendMessageW(item(ID_INPUT), 0x1501, TRUE, (LPARAM) L"Écrivez une demande...");
    addButton(L"Dicter", ID_MIC);
    addButton(L"Envoyer", ID_SEND);
    addButton(L"Arrêter", ID_STOP);
    addButton(L"Effacer", ID_CLEAR);
    applyWindowTheme(item(ID_LOG), true);

    setText(ID_MODEL, c.model);
    setText(ID_GPU, std::to_string(c.gpu_layers));
    setText(ID_CTX, std::to_string(c.ctx));
    setText(ID_MAX, std::to_string(c.max_tokens));
    char t[16]; snprintf(t, sizeof t, "%.2f", c.temperature);
    setText(ID_TEMP, t);
    setText(ID_KEEP, std::to_string(c.keep_minutes));
    setText(ID_MEM, std::to_string(c.memory));
    setText(ID_SYSTEM, c.system);
    makeTips();
    g_svcOn = serviceRunning();
    refreshButtons();
    status("Passez la souris sur un élément pour en savoir plus.");
}

void paint(HWND h) {
    PAINTSTRUCT ps;
    HDC dc0 = BeginPaint(h, &ps);
    RECT cr; GetClientRect(h, &cr);
    HDC dc = CreateCompatibleDC(dc0);
    HBITMAP bmp = CreateCompatibleBitmap(dc0, cr.right, cr.bottom);
    HGDIOBJ old = SelectObject(dc, bmp);
    HBRUSH bg = CreateSolidBrush(g_t.bg);
    FillRect(dc, &cr, bg);
    DeleteObject(bg);

    text(dc, L"TermChat", g_titleR, g_t.text, g_title);
    text(dc, std::wstring(L"Votre assistant en console : tapez mj suivi d'une phrase, l'action est exécutée · version ") + widen(VERSION), g_subR, g_t.subtle, g_small);

    // pastille d'état du service
    roundBox(dc, g_pillR, (g_pillR.bottom - g_pillR.top) / 2, g_t.card, g_t.border);
    int d = S(10), cy = (g_pillR.top + g_pillR.bottom) / 2;
    HBRUSH dot = CreateSolidBrush(g_svcOn ? g_t.green : g_t.subtle);
    HPEN dp = CreatePen(PS_SOLID, 1, g_svcOn ? g_t.green : g_t.subtle);
    HGDIOBJ ob = SelectObject(dc, dot), op = SelectObject(dc, dp);
    Ellipse(dc, g_pillR.left + S(14), cy - d / 2, g_pillR.left + S(14) + d, cy + d / 2);
    SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(dot); DeleteObject(dp);
    RECT pt = {g_pillR.left + S(32), g_pillR.top, g_pillR.right - S(8), g_pillR.bottom};
    text(dc, g_svcOn ? L"Service actif" : L"Service arrêté", pt, g_t.text, g_font);

    for (auto & r : g_cards) roundBox(dc, r, S(12), g_t.card, g_t.border);
    for (auto & r : g_fields) roundBox(dc, r, S(8), g_t.field, g_t.border);
    for (auto & l : g_labels) {
        if (l.kind == 2) text(dc, l.s, l.r, g_t.subtle, g_small, DT_LEFT | DT_WORDBREAK);
        else text(dc, l.s, l.r, l.kind ? g_t.text : g_t.subtle, l.kind ? g_bold : g_small);
    }
    text(dc, g_status, g_statusR, g_t.subtle, g_small);

    BitBlt(dc0, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);
    EndPaint(h, &ps);
}

LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: g_win = h; create(); SetTimer(h, 1, 1500, nullptr); return 0;
        case WM_SIZE: if (item(ID_MODEL)) layout(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: paint(h); return 0;
        case WM_TIMER: refreshService(); return 0;
        case WM_SERVICE: refreshService(); status("Service prêt."); return 0;
        case WM_GETMINMAXINFO: ((MINMAXINFO *) lp)->ptMinTrackSize = {S(1080), S(740)}; return 0;
        case WM_DRAWITEM: drawButton((const DRAWITEMSTRUCT *) lp); return TRUE;
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC:
            SetTextColor((HDC) wp, g_t.text);
            SetBkColor((HDC) wp, g_t.field);
            return (LRESULT) g_brField;
        case WM_COMMAND: {
            const int id = LOWORD(wp);
            if (isToggle(id) && HIWORD(wp) == BN_CLICKED) {
                setOn(id, !isOn(id));
                refreshButtons();
                return 0;
            }
            switch (id) {
                case ID_BROWSE: browseFor(ID_MODEL, L"Modèles GGUF (*.gguf)\0*.gguf\0Tous les fichiers\0*.*\0"); break;
                case ID_OPTIMIZE: optimizeNow(); break;
                case ID_SAVE: if (save() && !g_busy) applyLoading(); break;
                case ID_UNLOAD: {
                    std::string err;
                    if (g_busy) { status("Arrêtez d'abord la réponse en cours."); break; }
                    HANDLE s = connectServer(false, err);
                    if (s == INVALID_HANDLE_VALUE) { status("Aucun modèle en mémoire."); break; }
                    sendFrame(s, 'X');
                    char t; std::string r;
                    recvFrame(s, t, r);
                    CloseHandle(s);
                    status("Modèle déchargé.");
                    Sleep(200);
                    refreshService();
                    break;
                }
                case ID_GO: goMj(); break;
                case ID_FORGET: saveMemory({}, 0); status("Mémoire de conversation effacée."); break;
                case ID_UPDATE: checkUpdate(true); break;
                case ID_UPDATE_EXE: checkUpdate(false); break;
                case ID_THEME: toggleTheme(); break;
                case ID_CMDS: showCommands(); break;
                case ID_SVC: toggleService(); break;
                case ID_KILL: killAll(); break;
                case ID_MIC: dictate(); break;
                case ID_SEND: send(); break;
                case IDOK: if (GetFocus() == item(ID_INPUT)) send(); break;
                case ID_STOP: g_cancel = true; status("Arrêt demandé..."); break;
                case ID_CLEAR: g_history.clear(); setText(ID_LOG, ""); break;
            }
            return 0;
        }
        case WM_FRAME: {
            Frame * f = (Frame *) lp;
            if (f->type == 'T') { std::string c = sanitize(f->text); g_answer += c; append(c); }
            else if (f->type == 'S') status(f->text);
            else if (f->type == 'E') { status("Erreur"); append("[erreur] " + f->text); }
            delete f;
            return 0;
        }
        case WM_VOICE: {
            std::string * s = (std::string *) lp;
            g_listening = false;
            refreshButtons();
            if (wp) { setText(ID_INPUT, *s); status("Dicté : " + *s); send(); }
            else status(*s);
            delete s;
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
            refreshService();
            SetFocus(item(ID_INPUT));
            return 0;
        case WM_DESTROY: g_cancel = true; KillTimer(h, 1); PostQuitMessage(0); return 0;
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
    g_themePref = loadConfig().theme;
    initTheme();
    g_font = makeFont(10, FW_NORMAL);
    g_small = makeFont(9, FW_NORMAL);
    g_bold = makeFont(10, FW_SEMIBOLD);
    g_title = makeFont(18, FW_SEMIBOLD);

    WNDCLASSW wc = {};
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.lpszClassName = L"TermChatWindow";
    RegisterClassW(&wc);
    RECT work; SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int w = std::min<int>(S(1180), work.right - work.left), hgt = std::min<int>(S(900), work.bottom - work.top);
    HWND win = CreateWindowExW(0, wc.lpszClassName, L"TermChat", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                               CW_USEDEFAULT, CW_USEDEFAULT, w, hgt, nullptr, nullptr, inst, nullptr);
    applyWindowTheme(win, false);
    ShowWindow(win, SW_SHOWNORMAL);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (g_tip && m.message >= WM_MOUSEFIRST && m.message <= WM_MOUSELAST) SendMessageW(g_tip, TTM_RELAYEVENT, 0, (LPARAM) &m);
        if (!IsDialogMessageW(win, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }
    return 0;
}

} // namespace tc
