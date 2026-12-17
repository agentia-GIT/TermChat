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
       ID_MEM, ID_FORGET, ID_TOKEN, ID_UPDATE, ID_AUTO, ID_INSTALL, ID_WEB, ID_NOGUARD, ID_PRELOAD,
       ID_VOICE, ID_WEBCAM, ID_MMPROJ, ID_MMBROWSE, ID_MIC, ID_PHOTO, ID_SVC, ID_KILL };
const UINT WM_FRAME = WM_APP + 1, WM_FINISHED = WM_APP + 2, WM_UPDATE = WM_APP + 3, WM_VOICE = WM_APP + 4,
           WM_SERVICE = WM_APP + 5;
bool g_updating = false;

HWND g_win;
int g_dpi = 96;
std::atomic<bool> g_cancel{false};
bool g_busy = false, g_listening = false, g_visionTurn = false, g_svcOn = false;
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
HBRUSH g_brField;
HFONT g_font, g_bold, g_title, g_small;

bool systemIsDark() {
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

struct Label { RECT r; std::wstring s; int kind; };    // 0 = petit libellé, 1 = titre de carte
std::vector<Label> g_labels;
std::vector<RECT> g_cards, g_fields;
RECT g_titleR, g_subR, g_pillR, g_statusR;
std::map<int, bool> g_on;                              // interrupteurs

bool isToggle(int id) { return id == ID_AUTO || id == ID_WEB || id == ID_NOGUARD || id == ID_PRELOAD || id == ID_VOICE || id == ID_WEBCAM; }
bool onCard(int id) {
    switch (id) {
        case ID_SAVE: case ID_UNLOAD: case ID_FORGET: case ID_INSTALL: case ID_UPDATE: case ID_SVC: case ID_KILL: return false;
        default: return true;
    }
}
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
    c.mmproj = unquote(narrow(getText(ID_MMPROJ)));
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
    c.webcam = isOn(ID_WEBCAM);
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
    EnableWindow(item(ID_PHOTO), idle && isOn(ID_WEBCAM));
    EnableWindow(item(ID_MMPROJ), isOn(ID_WEBCAM));
    EnableWindow(item(ID_MMBROWSE), isOn(ID_WEBCAM));
    SetWindowTextW(item(ID_SVC), g_svcOn ? L"Arrêter le service" : L"Démarrer le service");
    for (int id : {ID_SEND, ID_CLEAR, ID_STOP, ID_MIC, ID_PHOTO, ID_MMBROWSE, ID_SVC}) InvalidateRect(item(id), nullptr, TRUE);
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

struct PhotoJob { std::string question; };

DWORD WINAPI photoWorker(void * p) {
    PhotoJob * job = (PhotoJob *) p;
    auto post = [](char t, const std::string & s) { PostMessageW(g_win, WM_FRAME, 0, (LPARAM) new Frame{t, s}); };
    Config c = loadConfig();
    Photo photo; std::string err;
    bool ok = false;
    if (!takePhoto(photo, err)) {
        post('E', err);
    } else {
        saveBmp(photo, photoPath());
        if (c.mmproj.empty()) {
            post('T', "Photo enregistrée : " + narrow(photoPath()) + "\nIndiquez un modèle de vision et son fichier mmproj pour la faire décrire.");
            ok = true;
        } else {
            ok = askVision(job->question, photo.w, photo.h, photo.rgb, [&](char t, const std::string & s) {
                if (g_cancel) return false;
                if (t != 'K') post(t, s);
                return true;
            });
        }
    }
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
    g_visionTurn = false;
    busy(true);
    status("Génération en cours...");
    CloseHandle(CreateThread(nullptr, 0, worker, new Job{g_history}, 0, nullptr));
}

void takeAndDescribe() {
    if (g_busy || g_updating || g_listening || !save()) return;
    std::string q = trim(narrow(getText(ID_INPUT)));
    setText(ID_INPUT, "");
    append("Vous : [photo webcam] " + q + "\nTermChat : ");
    g_answer.clear();
    g_cancel = false;
    g_visionTurn = true;
    busy(true);
    status("Photo en cours...");
    CloseHandle(CreateThread(nullptr, 0, photoWorker, new PhotoJob{q}, 0, nullptr));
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
    refreshButtons();
    EnableWindow(item(ID_UPDATE), FALSE);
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
    refreshButtons();
    EnableWindow(item(ID_UPDATE), TRUE);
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

void installMj() {
    if (g_busy || g_updating || !save()) return;
    std::string message;
    bool ok = upd::installCommand(message);
    status(message);
    if (ok) applyLoading();
    MessageBoxW(g_win, widen(message).c_str(), L"TermChat", ok ? MB_ICONINFORMATION : MB_ICONWARNING);
}

// -------------------------------------------------------------- disposition ----
void layout() {
    RECT cr; GetClientRect(g_win, &cr);
    const int W = cr.right, H = cr.bottom, m = S(20), pad = S(16), gap = S(10), FH = S(34), LH = S(18);
    g_cards.clear(); g_fields.clear(); g_labels.clear();

    auto label = [&](int x, int y, int w, const wchar_t * s, int kind = 0) {
        g_labels.push_back({{x, y, x + w, y + (kind ? S(22) : LH)}, s, kind});
    };
    auto field = [&](int id, int x, int y, int w) {
        g_fields.push_back({x, y, x + w, y + FH});
        place(id, x + S(10), y + (FH - S(20)) / 2, w - S(20), S(20));
    };

    int y = m;
    g_titleR = {m, y, m + S(320), y + S(30)};
    g_subR = {m, y + S(30), m + S(520), y + S(50)};
    const int bh = S(36), killW = S(190), svcW = S(176), pillW = S(150);
    place(ID_KILL, W - m - killW, y + S(6), killW, bh);
    place(ID_SVC, W - m - killW - S(8) - svcW, y + S(6), svcW, bh);
    g_pillR = {W - m - killW - S(8) - svcW - S(10) - pillW, y + S(6), W - m - killW - S(8) - svcW - S(10), y + S(6) + bh};
    y += S(62);

    const int x0 = m + pad, iw = W - 2 * m - 2 * pad;

    // --- Modèle
    int top = y, cy = y + pad;
    label(x0, cy, S(300), L"Modèle", 1);
    cy += S(28);
    label(x0, cy, S(300), L"Fichier du modèle (.gguf)");
    field(ID_MODEL, x0, cy + LH, iw - S(120));
    place(ID_BROWSE, x0 + iw - S(110), cy + LH, S(110), FH);
    cy += LH + FH + gap;
    const wchar_t * labels[6] = {L"Couches GPU (0 = CPU)", L"Contexte (tokens)", L"Réponse max (tokens)",
                                 L"Température", L"Chargé (min, 0 = toujours)", L"Mémoire (échanges)"};
    const int ids[6] = {ID_GPU, ID_CTX, ID_MAX, ID_TEMP, ID_KEEP, ID_MEM};
    const int col = (iw - 5 * gap) / 6;
    for (int i = 0; i < 6; ++i) {
        int x = x0 + i * (col + gap);
        label(x, cy, col, labels[i]);
        field(ids[i], x, cy + LH, col);
    }
    cy += LH + FH + gap;
    label(x0, cy, S(300), L"Consignes supplémentaires (facultatif)");
    field(ID_SYSTEM, x0, cy + LH, iw);
    cy += LH + FH + pad;
    g_cards.push_back({m, top, W - m, cy});
    y = cy + S(12);

    // --- Options
    top = y; cy = y + pad;
    label(x0, cy, S(300), L"Options", 1);
    cy += S(28);
    const int colW = iw / 2, rowH = S(32);
    const int left[3] = {ID_AUTO, ID_WEB, ID_PRELOAD}, right[3] = {ID_NOGUARD, ID_VOICE, ID_WEBCAM};
    for (int i = 0; i < 3; ++i) {
        place(left[i], x0, cy + i * rowH, colW - gap, rowH);
        place(right[i], x0 + colW, cy + i * rowH, colW, rowH);
    }
    cy += 3 * rowH + gap;
    label(x0, cy, S(500), L"Modèle de vision pour la webcam (fichier mmproj .gguf)");
    field(ID_MMPROJ, x0, cy + LH, iw - S(120));
    place(ID_MMBROWSE, x0 + iw - S(110), cy + LH, S(110), FH);
    cy += LH + FH + pad;
    g_cards.push_back({m, top, W - m, cy});
    y = cy + S(12);

    // --- Actions
    int ax = m;
    place(ID_SAVE, ax, y, S(120), FH); ax += S(130);
    place(ID_UNLOAD, ax, y, S(160), FH); ax += S(170);
    place(ID_FORGET, ax, y, S(150), FH); ax += S(160);
    place(ID_INSTALL, ax, y, S(200), FH);
    const int upW = S(170), tokW = S(130);
    place(ID_UPDATE, W - m - upW, y, upW, FH);
    field(ID_TOKEN, W - m - upW - S(8) - tokW, y, tokW);
    y += FH + S(12);

    // --- Conversation
    g_statusR = {m, H - S(30), W - m, H - S(8)};
    top = y;
    const int bottom = H - S(36);
    cy = y + pad;
    const int inputY = bottom - pad - FH;
    const int logTop = cy, logBottom = inputY - gap;
    g_fields.push_back({x0, logTop, x0 + iw, std::max(logTop + S(60), logBottom)});
    place(ID_LOG, x0 + S(10), logTop + S(8), iw - S(20), std::max(S(44), logBottom - logTop - S(16)));
    const int bw[5] = {S(100), S(94), S(100), S(88), S(84)};
    const int ids2[5] = {ID_MIC, ID_PHOTO, ID_SEND, ID_STOP, ID_CLEAR};
    int total = 0;
    for (int w : bw) total += w + gap;
    field(ID_INPUT, x0, inputY, iw - total);
    int bx = x0 + iw - total + gap;
    for (int i = 0; i < 5; ++i) { place(ids2[i], bx, inputY, bw[i], FH); bx += bw[i] + gap; }
    g_cards.push_back({m, top, W - m, bottom});
    InvalidateRect(g_win, nullptr, TRUE);
}

void create() {
    Config c = loadConfig();
    addEdit(ID_MODEL);
    addButton(L"Parcourir...", ID_BROWSE);
    for (int id : {ID_GPU, ID_CTX, ID_MAX, ID_KEEP, ID_MEM}) addEdit(id, ES_NUMBER);
    addEdit(ID_TEMP);
    addEdit(ID_SYSTEM);
    addEdit(ID_MMPROJ);
    addButton(L"Parcourir...", ID_MMBROWSE);

    struct T { int id; const wchar_t * text; bool on; };
    const T toggles[] = {
        {ID_AUTO, L"Exécuter aussitôt les commandes sans risque", c.auto_run != 0},
        {ID_WEB, L"Autoriser la recherche web (duck.ai, Wikipédia)", c.web != 0},
        {ID_PRELOAD, L"Précharger le modèle à l'ouverture de Windows", c.preload != 0},
        {ID_NOGUARD, L"Sans garde-fou (aucune confirmation)", c.no_guard != 0},
        {ID_VOICE, L"Saisie vocale (micro de cet ordinateur)", c.voice != 0},
        {ID_WEBCAM, L"Webcam (photo décrite par le modèle)", c.webcam != 0},
    };
    for (auto & t : toggles) { addButton(t.text, t.id); g_on[t.id] = t.on; }

    addButton(L"Enregistrer", ID_SAVE);
    addButton(L"Décharger le modèle", ID_UNLOAD);
    addButton(L"Effacer la mémoire", ID_FORGET);
    addButton(L"Installer la commande mj", ID_INSTALL);
    addEdit(ID_TOKEN, ES_PASSWORD);
    SendMessageW(item(ID_TOKEN), 0x1501 /*EM_SETCUEBANNER*/, TRUE, (LPARAM) (upd::hasToken() ? L"jeton enregistré" : L"jeton GitHub"));
    addButton(L"Vérifier / Mettre à jour", ID_UPDATE);
    addButton(L"Démarrer le service", ID_SVC);
    addButton(L"Fermer tous les mj.exe", ID_KILL);

    add(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, ID_LOG);
    SendMessageW(item(ID_LOG), EM_SETLIMITTEXT, 0x100000, 0);
    addEdit(ID_INPUT);
    SendMessageW(item(ID_INPUT), 0x1501, TRUE, (LPARAM) L"Écrivez une demande...");
    addButton(L"Dicter", ID_MIC);
    addButton(L"Photo", ID_PHOTO);
    addButton(L"Envoyer", ID_SEND);
    addButton(L"Arrêter", ID_STOP);
    addButton(L"Effacer", ID_CLEAR);
    applyWindowTheme(item(ID_LOG), true);

    setText(ID_MODEL, c.model);
    setText(ID_MMPROJ, c.mmproj);
    setText(ID_GPU, std::to_string(c.gpu_layers));
    setText(ID_CTX, std::to_string(c.ctx));
    setText(ID_MAX, std::to_string(c.max_tokens));
    char t[16]; snprintf(t, sizeof t, "%.2f", c.temperature);
    setText(ID_TEMP, t);
    setText(ID_KEEP, std::to_string(c.keep_minutes));
    setText(ID_MEM, std::to_string(c.memory));
    setText(ID_SYSTEM, c.system);
    g_svcOn = serviceRunning();
    refreshButtons();
    status("Les commandes proposées ne sont pas exécutées dans cette fenêtre.");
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
    text(dc, std::wstring(L"Assistant local en ligne de commande · version ") + widen(VERSION), g_subR, g_t.subtle, g_small);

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
    for (auto & l : g_labels) text(dc, l.s, l.r, l.kind ? g_t.text : g_t.subtle, l.kind ? g_bold : g_small);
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
        case WM_GETMINMAXINFO: ((MINMAXINFO *) lp)->ptMinTrackSize = {S(1030), S(700)}; return 0;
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
                case ID_MMBROWSE: browseFor(ID_MMPROJ, L"Projecteurs de vision (*.gguf)\0*.gguf\0Tous les fichiers\0*.*\0"); break;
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
                case ID_INSTALL: installMj(); break;
                case ID_FORGET: saveMemory({}, 0); status("Mémoire de conversation effacée."); break;
                case ID_UPDATE: checkUpdate(); break;
                case ID_SVC: toggleService(); break;
                case ID_KILL: killAll(); break;
                case ID_MIC: dictate(); break;
                case ID_PHOTO: takeAndDescribe(); break;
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
            if (g_visionTurn) {
                status(wp ? "Prêt." : "Erreur");
            } else {
                if (wp && !g_answer.empty()) { g_history.push_back({"assistant", g_answer}); status("Prêt."); }
                else if (!g_history.empty()) g_history.pop_back();
            }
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
    int w = std::min<int>(S(1060), work.right - work.left), hgt = std::min<int>(S(900), work.bottom - work.top);
    HWND win = CreateWindowExW(0, wc.lpszClassName, L"TermChat", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                               CW_USEDEFAULT, CW_USEDEFAULT, w, hgt, nullptr, nullptr, inst, nullptr);
    applyWindowTheme(win, false);
    ShowWindow(win, SW_SHOWNORMAL);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(win, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }
    return 0;
}

} // namespace tc
