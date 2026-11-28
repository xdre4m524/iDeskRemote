#include "screenshot.h"

#include <windows.h>
#include <shlobj.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace idesk {

using Microsoft::WRL::ComPtr;

bool save_png(const std::wstring& path, std::uint32_t width, std::uint32_t height,
              std::span<const std::uint8_t> pixels) {
    if (!width || !height || pixels.size() < static_cast<std::size_t>(width) * height * 4) return false;
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool saved = false;
    {
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> frame;
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        saved = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                    IID_PPV_ARGS(&factory))) &&
            SUCCEEDED(factory->CreateStream(&stream)) &&
            SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
            SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
            SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
            SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) &&
            SUCCEEDED(frame->Initialize(nullptr)) &&
            SUCCEEDED(frame->SetSize(width, height)) &&
            SUCCEEDED(frame->SetPixelFormat(&format)) &&
            SUCCEEDED(frame->WritePixels(height, width * 4, static_cast<UINT>(width * height * 4),
                const_cast<BYTE*>(pixels.data()))) &&
            SUCCEEDED(frame->Commit()) &&
            SUCCEEDED(encoder->Commit());
    }
    if (SUCCEEDED(initialized)) CoUninitialize();
    if (!saved) DeleteFileW(path.c_str());
    return saved;
}

std::wstring screenshot_directory() {
    PWSTR pictures = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Pictures, 0, nullptr, &pictures))) return {};
    std::wstring directory = std::wstring(pictures) + L"\\iDeskRemote";
    CoTaskMemFree(pictures);
    CreateDirectoryW(directory.c_str(), nullptr);
    return directory;
}

} // namespace idesk
