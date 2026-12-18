#include "devices.h"

#include <dxgi.h>
#include <tlhelp32.h>
#include <cstring>
#include "gguf.h"

namespace tc {
namespace {

std::string base64Utf16(const std::wstring & w) {
    static const char * t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char * p = (const unsigned char *) w.data();
    size_t n = w.size() * sizeof(wchar_t);
    std::string out;
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = p[i] << 16 | (i + 1 < n ? p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        out += t[v >> 18]; out += t[v >> 12 & 63];
        out += i + 1 < n ? t[v >> 6 & 63] : '=';
        out += i + 2 < n ? t[v & 63] : '=';
    }
    return out;
}

// Script de dictée : System.Speech est fourni avec Windows PowerShell 5.1.
const wchar_t * const SPEECH_SCRIPT =
    L"$ErrorActionPreference='Stop'\n"
    L"try {\n"
    L" [Console]::OutputEncoding=[Text.Encoding]::UTF8\n"
    L" Add-Type -AssemblyName System.Speech\n"
    L" $rs=@([System.Speech.Recognition.SpeechRecognitionEngine]::InstalledRecognizers())\n"
    L" if($rs.Count -eq 0){ [Console]::Error.WriteLine('NORECOGNIZER'); exit 3 }\n"
    L" $pick=$null\n"
    L" foreach($r in $rs){ if($r.Culture.TwoLetterISOLanguageName -eq 'fr'){ $pick=$r; break } }\n"
    L" if(-not $pick){ $pick=$rs[0] }\n"
    L" $e=New-Object System.Speech.Recognition.SpeechRecognitionEngine($pick)\n"
    L" $e.LoadGrammar((New-Object System.Speech.Recognition.DictationGrammar))\n"
    L" try { $e.SetInputToDefaultAudioDevice() } catch { [Console]::Error.WriteLine('NOMIC'); exit 4 }\n"
    L" $e.EndSilenceTimeout=[TimeSpan]::FromSeconds(1.2)\n"
    L" $r=$e.Recognize([TimeSpan]::FromSeconds(8))\n"
    L" if($r -and $r.Text){ [Console]::Out.Write($r.Text); exit 0 }\n"
    L" exit 5\n"
    L"} catch { [Console]::Error.WriteLine($_.Exception.Message); exit 1 }\n";

std::string readPipe(HANDLE h) {
    std::string out;
    char buf[4096]; DWORD n = 0;
    while (ReadFile(h, buf, sizeof buf, &n, nullptr) && n && out.size() < 65536) out.append(buf, n);
    return out;
}

} // namespace

bool listen(std::string & text, std::string & err) {
    wchar_t win[MAX_PATH];
    GetWindowsDirectoryW(win, MAX_PATH);
    std::wstring ps = std::wstring(win) + L"\\System32\\WindowsPowerShell\\v1.0\\powershell.exe";
    if (GetFileAttributesW(ps.c_str()) == INVALID_FILE_ATTRIBUTES) { err = "Windows PowerShell introuvable."; return false; }
    std::wstring cmd = L"\"" + ps + L"\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -EncodedCommand " +
                       widen(base64Utf16(SPEECH_SCRIPT));

    SECURITY_ATTRIBUTES sa = {sizeof sa, nullptr, TRUE};
    HANDLE outR = nullptr, outW = nullptr, errR = nullptr, errW = nullptr;
    if (!CreatePipe(&outR, &outW, &sa, 0) || !CreatePipe(&errR, &errW, &sa, 0)) { err = "tube indisponible."; return false; }
    SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(errR, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si = {}; si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul; si.hStdOutput = outW; si.hStdError = errW;
    PROCESS_INFORMATION pi = {};
    bool started = CreateProcessW(ps.c_str(), &cmd[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi) != 0;
    CloseHandle(outW); CloseHandle(errW);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!started) { CloseHandle(outR); CloseHandle(errR); err = "impossible de lancer la reconnaissance vocale."; return false; }
    CloseHandle(pi.hThread);

    struct R { HANDLE h; std::string s; } o = {outR, ""}, e = {errR, ""};
    auto reader = [](void * p) -> DWORD { R * r = (R *) p; r->s = readPipe(r->h); return 0; };
    HANDLE th[2] = {CreateThread(nullptr, 0, reader, &o, 0, nullptr), CreateThread(nullptr, 0, reader, &e, 0, nullptr)};
    DWORD wait = WaitForSingleObject(pi.hProcess, 40000);
    if (wait != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 1);
    WaitForMultipleObjects(2, th, TRUE, 5000);
    CloseHandle(th[0]); CloseHandle(th[1]);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess); CloseHandle(outR); CloseHandle(errR);

    std::string s = o.s;
    if (s.compare(0, 3, "\xEF\xBB\xBF") == 0) s.erase(0, 3);
    text = trim(s);
    if (code == 0 && !text.empty()) return true;
    if (wait != WAIT_OBJECT_0) err = "la reconnaissance vocale ne répond pas.";
    else if (code == 3) err = "aucune reconnaissance vocale installée dans Windows (Paramètres > Heure et langue > Voix).";
    else if (code == 4) err = "aucun micro disponible ou accès refusé (Paramètres > Confidentialité > Microphone).";
    else if (code == 5) err = "je n'ai rien entendu.";
    else err = "reconnaissance vocale en échec : " + trim(e.s);
    return false;
}

// ------------------------------------------------------------- machine ----
Machine probeMachine() {
    Machine m;
    SYSTEM_INFO si; GetSystemInfo(&si);
    m.cores = (int) si.dwNumberOfProcessors;
    MEMORYSTATUSEX ms = {sizeof ms};
    if (GlobalMemoryStatusEx(&ms)) { m.ramMB = ms.ullTotalPhys >> 20; m.freeRamMB = ms.ullAvailPhys >> 20; }
    // Carte graphique : la mémoire dédiée la plus grande (hors pilote logiciel).
    typedef HRESULT (WINAPI * CreateFactory)(REFIID, void **);
    if (HMODULE dxgi = LoadLibraryW(L"dxgi.dll")) {
        if (auto create = (CreateFactory) (void *) GetProcAddress(dxgi, "CreateDXGIFactory1")) {
            IDXGIFactory1 * f = nullptr;
            if (SUCCEEDED(create(__uuidof(IDXGIFactory1), (void **) &f)) && f) {
                IDXGIAdapter1 * a = nullptr;
                for (UINT i = 0; f->EnumAdapters1(i, &a) == S_OK; ++i) {
                    DXGI_ADAPTER_DESC1 d;
                    if (SUCCEEDED(a->GetDesc1(&d)) && !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && (d.DedicatedVideoMemory >> 20) > m.vramMB) {
                        m.vramMB = d.DedicatedVideoMemory >> 20;
                        m.gpu = narrow(d.Description);
                    }
                    a->Release();
                }
                f->Release();
            }
        }
    }
    return m;
}

namespace {
// Lit dans le fichier GGUF le nombre de couches et le contexte d'entraînement.
void modelFacts(const std::string & path, int & layers, int & trainCtx) {
    layers = 0; trainCtx = 0;
    gguf_init_params ip = {true, nullptr};
    gguf_context * g = gguf_init_from_file(path.c_str(), ip);
    if (!g) return;
    int64_t a = gguf_find_key(g, "general.architecture");
    if (a >= 0) {
        std::string arch = gguf_get_val_str(g, a);
        int64_t k = gguf_find_key(g, (arch + ".block_count").c_str());
        if (k >= 0) layers = (int) gguf_get_val_u32(g, k);
        k = gguf_find_key(g, (arch + ".context_length").c_str());
        if (k >= 0) trainCtx = (int) gguf_get_val_u32(g, k);
    }
    gguf_free(g);
}
} // namespace

std::string optimize(Config & c, const Machine & m) {
    std::string out = "Machine : " + std::to_string(m.cores) + " cœurs, " + std::to_string(m.ramMB / 1024) + " Go de mémoire";
    out += m.vramMB >= 1024 ? ", carte graphique " + m.gpu + " (" + std::to_string(m.vramMB / 1024) + " Go)\n" : ", pas de carte graphique dédiée\n";

    WIN32_FILE_ATTRIBUTE_DATA fa = {};
    unsigned long long modelMB = 0;
    if (!c.model.empty() && GetFileAttributesExW(widen(c.model).c_str(), GetFileExInfoStandard, &fa))
        modelMB = ((unsigned long long) fa.nFileSizeHigh << 32 | fa.nFileSizeLow) >> 20;
    if (!modelMB) {
        // Aucun modèle choisi : conseil de taille.
        unsigned long long budget = m.vramMB >= 1536 ? m.vramMB : m.freeRamMB / 2;
        const char * advice = budget >= 9000 ? "jusqu'à 13 milliards de paramètres (Q4_K_M)"
                            : budget >= 5000 ? "7 à 8 milliards de paramètres (Q4_K_M)"
                            : budget >= 2800 ? "3 à 4 milliards de paramètres (Q4_K_M)"
                                             : "1 à 2 milliards de paramètres (Q4_K_M)";
        return out + "Aucun modèle choisi. Pour cette machine, prenez un modèle « Instruct » de " + advice + ".\n";
    }

    int layers = 0, trainCtx = 0;
    modelFacts(c.model, layers, trainCtx);
    const bool gpu = m.vramMB >= 1536;
    unsigned long long budget = gpu ? m.vramMB : (m.freeRamMB * 6 / 10);   // mémoire utilisable pour le modèle et le contexte
    const unsigned long long reserve = 500;                                // tampons de calcul

    // Contexte : le plus grand de 2048 / 4096 / 8192 qui tient (≈ 0,12 Mo par jeton), sans dépasser celui du modèle.
    int ctx = 2048;
    for (int cand : {4096, 8192}) {
        if (trainCtx && cand > trainCtx) break;
        if (modelMB + reserve + (unsigned long long) (cand * 0.12) <= budget) ctx = cand;
    }
    if (trainCtx && ctx > trainCtx) ctx = trainCtx;
    c.ctx = ctx;
    const unsigned long long kv = (unsigned long long) (ctx * 0.12);

    if (!gpu) {
        c.gpu_layers = 0;
        out += "Calcul sur le processeur (pas de carte graphique dédiée).\n";
    } else if (modelMB + reserve + kv <= budget) {
        c.gpu_layers = 99;
        out += "Le modèle (" + std::to_string(modelMB) + " Mo) tient entièrement sur la carte graphique.\n";
    } else {
        int total = layers > 0 ? layers : 32;
        double perLayer = (double) modelMB / (total + 1);
        long long room = (long long) budget - (long long) reserve - (long long) kv;
        c.gpu_layers = room > 0 ? std::min(total, (int) (room / perLayer)) : 0;
        out += "Modèle trop gros pour la carte seule : " + std::to_string(c.gpu_layers) + " couches sur " + std::to_string(total) +
               " sur la carte, le reste sur le processeur (plus lent).\n";
    }
    c.max_tokens = ctx >= 4096 ? 1024 : 512;
    c.memory = ctx >= 4096 ? 10 : 5;
    c.keep_minutes = m.freeRamMB >= 6144 ? 0 : 10;
    if (c.temperature > 0.5f) c.temperature = 0.3f;
    out += "Réglages appliqués : couches GPU " + std::to_string(c.gpu_layers) + ", contexte " + std::to_string(c.ctx) +
           ", réponse max " + std::to_string(c.max_tokens) + ", mémoire " + std::to_string(c.memory) + " échanges, " +
           (c.keep_minutes ? "déchargé après " + std::to_string(c.keep_minutes) + " min d'inactivité" : std::string("modèle toujours chargé")) +
           ".\nPensez à cliquer sur « Enregistrer ».\n";
    return out;
}

// ----------------------------------------------------------------- service ----
bool serviceRunning() {
    if (WaitNamedPipeW(pipeName().c_str(), 0)) return true;
    return GetLastError() != ERROR_FILE_NOT_FOUND;
}

int killOthers() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W e = {}; e.dwSize = sizeof e;
    const DWORD me = GetCurrentProcessId();
    int killed = 0;
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) {
        if (e.th32ProcessID == me) continue;
        if (CompareStringOrdinal(e.szExeFile, -1, L"mj.exe", -1, TRUE) != CSTR_EQUAL &&
            CompareStringOrdinal(e.szExeFile, -1, L"TermChat.exe", -1, TRUE) != CSTR_EQUAL) continue;
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE, FALSE, e.th32ProcessID);
        if (!p) continue;
        if (sameUserSid(p) && TerminateProcess(p, 0)) ++killed;
        CloseHandle(p);
    }
    CloseHandle(snap);
    return killed;
}

} // namespace tc
