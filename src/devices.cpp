#include "devices.h"

#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <tlhelp32.h>
#include <cstring>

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

// ----------------------------------------------------------------- webcam ----
namespace {
template <class T> void release(T *& p) { if (p) { p->Release(); p = nullptr; } }
} // namespace

bool takePhoto(Photo & photo, std::string & err) {
    bool coInit = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    bool mf = false, ok = false;
    IMFAttributes * attr = nullptr, * rattr = nullptr;
    IMFActivate ** devs = nullptr;
    UINT32 count = 0;
    IMFMediaSource * source = nullptr;
    IMFSourceReader * reader = nullptr;
    IMFMediaType * want = nullptr, * cur = nullptr;
    IMFSample * sample = nullptr;

    do {
        if (FAILED(MFStartup(MF_VERSION))) { err = "Media Foundation indisponible."; break; }
        mf = true;
        if (FAILED(MFCreateAttributes(&attr, 1)) ||
            FAILED(attr->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID)) ||
            FAILED(MFEnumDeviceSources(attr, &devs, &count)) || count == 0) {
            err = "aucune webcam détectée (ou accès refusé : Paramètres > Confidentialité > Caméra).";
            break;
        }
        if (FAILED(devs[0]->ActivateObject(IID_PPV_ARGS(&source)))) { err = "webcam occupée ou inaccessible."; break; }
        if (FAILED(MFCreateAttributes(&rattr, 1)) || FAILED(rattr->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE)) ||
            FAILED(MFCreateSourceReaderFromMediaSource(source, rattr, &reader))) { err = "lecture de la webcam impossible."; break; }
        if (FAILED(MFCreateMediaType(&want)) || FAILED(want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video)) ||
            FAILED(want->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32)) ||
            FAILED(reader->SetCurrentMediaType((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, want))) {
            err = "format d'image de la webcam non pris en charge."; break;
        }
        if (FAILED(reader->GetCurrentMediaType((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur))) { err = "format inconnu."; break; }
        UINT64 fs = 0;
        cur->GetUINT64(MF_MT_FRAME_SIZE, &fs);
        const int w = (int) (fs >> 32), h = (int) (fs & 0xFFFFFFFF);
        if (w < 8 || h < 8 || w > 8192 || h > 8192) { err = "taille d'image invalide."; break; }
        LONG stride = (LONG) MFGetAttributeUINT32(cur, MF_MT_DEFAULT_STRIDE, 0);
        const bool bottomUp = stride < 0;
        if (stride == 0) stride = w * 4;
        const LONG rowBytes = stride < 0 ? -stride : stride;

        // Les premières images sont sombres (exposition automatique) : on garde la dernière après ~1,5 s.
        ULONGLONG start = GetTickCount64();
        int good = 0;
        IMFSample * last = nullptr;
        while (GetTickCount64() - start < 4000 && good < 12) {
            DWORD idx = 0, flags = 0; LONGLONG ts = 0;
            IMFSample * s = nullptr;
            HRESULT hr = reader->ReadSample((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &idx, &flags, &ts, &s);
            if (FAILED(hr) || (flags & MF_SOURCE_READERF_ERROR) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) { release(s); break; }
            if (!s) continue;
            release(last); last = s; ++good;
        }
        sample = last;
        if (!sample) { err = "la webcam n'a fourni aucune image."; break; }

        IMFMediaBuffer * buf = nullptr;
        if (FAILED(sample->ConvertToContiguousBuffer(&buf))) { err = "image illisible."; break; }
        BYTE * data = nullptr; DWORD maxLen = 0, curLen = 0;
        if (SUCCEEDED(buf->Lock(&data, &maxLen, &curLen)) && curLen >= (DWORD) rowBytes * h) {
            // Réduction (≤ 800 pixels de large) : l'image part dans une trame du tube.
            int step = 1;
            while (w / step > 800) ++step;
            const int ow = w / step, oh = h / step;
            photo.w = ow; photo.h = oh;
            photo.rgb.assign((size_t) ow * oh * 3, 0);
            for (int y = 0; y < oh; ++y) {
                int sy = y * step;
                const BYTE * row = data + (size_t) (bottomUp ? h - 1 - sy : sy) * rowBytes;
                for (int x = 0; x < ow; ++x) {
                    const BYTE * px = row + (size_t) x * step * 4;          // B, G, R, X
                    char * o = &photo.rgb[((size_t) y * ow + x) * 3];
                    o[0] = (char) px[2]; o[1] = (char) px[1]; o[2] = (char) px[0];
                }
            }
            ok = true;
        } else {
            err = "image de la webcam incomplète.";
        }
        if (data) buf->Unlock();
        release(buf);
    } while (false);

    release(sample); release(cur); release(want); release(reader); release(rattr);
    if (source) { source->Shutdown(); release(source); }
    for (UINT32 i = 0; i < count; ++i) devs[i]->Release();
    if (devs) CoTaskMemFree(devs);
    release(attr);
    if (mf) MFShutdown();
    if (coInit) CoUninitialize();
    return ok;
}

std::wstring photoPath() { return dataPath(L"photo.bmp"); }

bool saveBmp(const Photo & p, const std::wstring & path) {
    const uint32_t rowSize = (uint32_t) ((p.w * 3 + 3) & ~3), imgSize = rowSize * p.h, total = 54 + imgSize;
    std::string f(total, 0);
    auto put32 = [&](size_t at, uint32_t v) { memcpy(&f[at], &v, 4); };
    f[0] = 'B'; f[1] = 'M';
    put32(2, total); put32(10, 54); put32(14, 40); put32(18, p.w); put32(22, p.h);
    f[26] = 1; f[28] = 24; put32(34, imgSize);
    for (int y = 0; y < p.h; ++y) {                      // BMP : du bas vers le haut, en B,G,R
        char * dst = &f[54 + (size_t) (p.h - 1 - y) * rowSize];
        const char * src = &p.rgb[(size_t) y * p.w * 3];
        for (int x = 0; x < p.w; ++x) { dst[x * 3] = src[x * 3 + 2]; dst[x * 3 + 1] = src[x * 3 + 1]; dst[x * 3 + 2] = src[x * 3]; }
    }
    return writeFile(path, f);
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
