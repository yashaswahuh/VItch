#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <windows.h>
#include <objbase.h>
#include <wincodec.h>

#include "main.h"

namespace vitch::assets {

constexpr int kResHeaderPng = 101;
constexpr int kResIconPng = 102;

inline std::filesystem::path GetModuleDir(HMODULE mod) {
    wchar_t buf[MAX_PATH] = {};
    if (mod && GetModuleFileNameW(mod, buf, MAX_PATH) > 0) {
        return std::filesystem::path(buf).parent_path();
    }
    return {};
}

inline std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

inline int CreateTextureFromEmbeddedPng(HMODULE mod, int rcId) {
    if (!mod) return -1;
    HRSRC res = FindResourceW(mod, MAKEINTRESOURCEW(rcId), RT_RCDATA);
    if (!res) return -1;
    HGLOBAL loaded = LoadResource(mod, res);
    if (!loaded) return -1;
    const DWORD size = SizeofResource(mod, res);
    const void* data = LockResource(loaded);
    if (!data || size == 0) return -1;

    const HRESULT hrCo = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool didCoInit = SUCCEEDED(hrCo);
    if (FAILED(hrCo) && hrCo != RPC_E_CHANGED_MODE) return -1;

    int texId = -1;
    IWICImagingFactory* factory = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;

    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&factory))) && factory) {
        if (SUCCEEDED(factory->CreateStream(&stream)) && stream &&
            SUCCEEDED(stream->InitializeFromMemory(reinterpret_cast<WICInProcPointer>(const_cast<void*>(data)), size)) &&
            SUCCEEDED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) && decoder &&
            SUCCEEDED(decoder->GetFrame(0, &frame)) && frame &&
            SUCCEEDED(factory->CreateFormatConverter(&converter)) && converter &&
            SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA,
                                            WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
            UINT w = 0, h = 0;
            if (SUCCEEDED(converter->GetSize(&w, &h)) && w > 0 && h > 0 && w <= 4096 && h <= 4096) {
                std::vector<uint32_t> pixels(static_cast<size_t>(w) * static_cast<size_t>(h));
                const UINT stride = w * 4;
                if (SUCCEEDED(converter->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size() * 4),
                                                    reinterpret_cast<BYTE*>(pixels.data())))) {
                    texId = createTextureFromPixels(pixels.data(), static_cast<int>(w), static_cast<int>(h));
                }
            }
        }
    }

    if (converter) converter->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (stream) stream->Release();
    if (factory) factory->Release();
    if (didCoInit) CoUninitialize();
    return texId;
}

// Loads a PNG texture reliably regardless of where ViceHook.dll vs VItch.asi is mounted:
// 1. Absolute path next to VItch.asi (<asi_dir>\VItch\<file>)
// 2. Relative paths (VItch\<file>, mods\VItch\<file>, assets\<file>)
// 3. Embedded Win32 RCDATA PNG decoded via WIC into premultiplied BGRA (createTextureFromPixels)
inline int LoadBrandTexture(HMODULE mod, const char* fileName, int rcId) {
    int tex = -1;
    std::error_code ec;
    const auto modDir = GetModuleDir(mod);
    if (!modDir.empty()) {
        const auto absPath = modDir / "VItch" / fileName;
        if (std::filesystem::exists(absPath, ec)) {
            const std::string utf8 = WideToUtf8(absPath.wstring());
            if (!utf8.empty()) {
                tex = createTexture(utf8.c_str());
            }
        }
    }
    if (tex < 0) {
        std::string p1 = std::string("VItch\\") + fileName;
        if (std::filesystem::exists(p1, ec)) tex = createTexture(p1.c_str());
    }
    if (tex < 0) {
        std::string p2 = std::string("mods\\VItch\\") + fileName;
        if (std::filesystem::exists(p2, ec)) tex = createTexture(p2.c_str());
    }
    if (tex < 0) {
        std::string p3 = std::string("assets\\") + fileName;
        if (std::filesystem::exists(p3, ec)) tex = createTexture(p3.c_str());
    }
    if (tex < 0) {
        tex = CreateTextureFromEmbeddedPng(mod, rcId);
    }
    if (tex >= 0) {
        preloadTextures(&tex, 1);
    }
    return tex;
}

}  // namespace vitch::assets
