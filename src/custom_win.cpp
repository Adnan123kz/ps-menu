// Personalización (parte de Windows): carpetas, LEEME y lectura de audio.
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>  // solo aquí: crea los GUID de Media Foundation
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <string>
#include <vector>

#include "custom.h"
#include "lang.h"
#include "system.h"

namespace custom {

std::wstring Folder() { return sys::DataDir() + L"\\Personalizar"; }
std::wstring SoundsFolder() { return Folder() + L"\\Sonidos"; }
std::wstring IconsFolder() { return Folder() + L"\\Iconos"; }

void EnsureFolders() {
    CreateDirectoryW(sys::DataDir().c_str(), nullptr);
    CreateDirectoryW(Folder().c_str(), nullptr);
    CreateDirectoryW(SoundsFolder().c_str(), nullptr);
    CreateDirectoryW(IconsFolder().c_str(), nullptr);
    std::wstring readme = Folder() + L"\\LEEME.txt";
    HANDLE f = CreateFileW(readme.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD w = 0;
    const char* readme_text = lang::Utf8(lang::S_README);
    WriteFile(f, readme_text, static_cast<DWORD>(strlen(readme_text)), &w, nullptr);
    CloseHandle(f);
}

// --------------------------------------------------------------- audio
// Media Foundation se carga a mano: las ediciones "N" de Windows no la traen
// y así el programa sigue arrancando (solo leería WAV).
typedef HRESULT(WINAPI* MFStartupFn)(ULONG, DWORD);
typedef HRESULT(WINAPI* MFCreateMediaTypeFn)(IMFMediaType**);
typedef HRESULT(WINAPI* MFCreateSourceReaderFromURLFn)(LPCWSTR, IMFAttributes*, IMFSourceReader**);

static bool g_mfTried = false, g_mfOk = false;
static MFCreateMediaTypeFn g_createType = nullptr;
static MFCreateSourceReaderFromURLFn g_createReader = nullptr;

static bool LoadMF() {
    if (g_mfTried) return g_mfOk;
    g_mfTried = true;
    HMODULE plat = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    HMODULE rw = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!plat || !rw) return false;
    auto startup = reinterpret_cast<MFStartupFn>(reinterpret_cast<void*>(GetProcAddress(plat, "MFStartup")));
    g_createType =
        reinterpret_cast<MFCreateMediaTypeFn>(reinterpret_cast<void*>(GetProcAddress(plat, "MFCreateMediaType")));
    g_createReader = reinterpret_cast<MFCreateSourceReaderFromURLFn>(
        reinterpret_cast<void*>(GetProcAddress(rw, "MFCreateSourceReaderFromURL")));
    if (!startup || !g_createType || !g_createReader) return false;
    g_mfOk = SUCCEEDED(startup(MF_VERSION, MFSTARTUP_LITE));
    return g_mfOk;
}

static bool DecodeWithMF(const std::wstring& path, std::vector<short>& pcm, int& channels, int& rate,
                         std::wstring& why) {
    IMFSourceReader* reader = nullptr;
    if (FAILED(g_createReader(path.c_str(), nullptr, &reader)) || !reader) {
        why = L"Windows no sabe abrir este archivo";
        return false;
    }
    bool ok = false;
    IMFMediaType* want = nullptr;
    IMFMediaType* got = nullptr;
    do {
        reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);
        if (FAILED(g_createType(&want)) || !want) break;
        want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        want->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        if (FAILED(reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, want))) {
            why = L"no tiene audio que Windows sepa leer";
            break;
        }
        if (FAILED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &got)) || !got)
            break;
        UINT32 ch = 0, sr = 0, bits = 0;
        got->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
        got->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &sr);
        got->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits);
        if (ch == 0 || sr == 0 || bits != 16) {
            why = L"formato de audio raro";
            break;
        }
        channels = static_cast<int>(ch);
        rate = static_cast<int>(sr);
        const size_t limit = static_cast<size_t>(sr) * ch * 11;  // algo más de 10 s
        for (;;) {
            DWORD flags = 0;
            IMFSample* sample = nullptr;
            HRESULT hr = reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr, &flags,
                                            nullptr, &sample);
            if (FAILED(hr)) {
                if (sample) sample->Release();
                break;
            }
            if (sample) {
                IMFMediaBuffer* buf = nullptr;
                if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf)) && buf) {
                    BYTE* p = nullptr;
                    DWORD len = 0;
                    if (SUCCEEDED(buf->Lock(&p, nullptr, &len)) && p) {
                        const short* s = reinterpret_cast<const short*>(p);
                        pcm.insert(pcm.end(), s, s + len / 2);
                        buf->Unlock();
                    }
                    buf->Release();
                }
                sample->Release();
            }
            if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) || pcm.size() > limit) break;
        }
        ok = !pcm.empty();
        if (!ok) why = L"el archivo está vacío";
    } while (false);
    if (got) got->Release();
    if (want) want->Release();
    reader->Release();
    return ok;
}

static bool ReadFileBytes(const std::wstring& path, std::vector<uint8_t>& out) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size;
    bool ok = GetFileSizeEx(f, &size) && size.QuadPart > 0 && size.QuadPart < 64LL * 1024 * 1024;
    if (ok) {
        out.resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        ok = ReadFile(f, out.data(), static_cast<DWORD>(out.size()), &read, nullptr) && read == out.size();
    }
    CloseHandle(f);
    return ok;
}

bool DecodeAudio(const std::wstring& path, std::vector<short>& out, std::wstring& why) {
    out.clear();
    std::vector<short> pcm;
    int channels = 0, rate = 0;
    bool ok = false;
    if (LoadMF()) {
        ok = DecodeWithMF(path, pcm, channels, rate, why);
    }
    if (!ok) {  // sin Media Foundation (o si falló): probar como WAV
        std::vector<uint8_t> bytes;
        std::string w;
        pcm.clear();
        if (ReadFileBytes(path, bytes) && ParseWav(bytes, pcm, channels, rate, w)) {
            ok = true;
        } else if (why.empty()) {
            why = g_mfOk ? L"no se pudo leer" : L"este Windows solo deja usar .wav";
        }
    }
    if (!ok) return false;
    out = ToStereo48k(pcm, channels, rate, 10.0);
    if (out.empty()) {
        why = L"el archivo está vacío";
        return false;
    }
    return true;
}

}  // namespace custom
