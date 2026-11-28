#include "image.h"

#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>

namespace idesk {

using Microsoft::WRL::ComPtr;

HBITMAP load_png_resource(HINSTANCE instance, int id, int max_width, int max_height, SIZE& size,
                          COLORREF dark_ink) {
    size = {};
    const HRSRC resource = FindResourceW(instance, MAKEINTRESOURCEW(id), RT_RCDATA);
    const HGLOBAL loaded = resource ? LoadResource(instance, resource) : nullptr;
    auto* bytes = loaded ? static_cast<BYTE*>(LockResource(loaded)) : nullptr;
    const DWORD length = resource ? SizeofResource(instance, resource) : 0;
    if (!bytes || !length || max_width <= 0 || max_height <= 0) return nullptr;

    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICFormatConverter> converter;
    UINT width = 0, height = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(bytes, length)) ||
        FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) ||
        FAILED(frame->GetSize(&width, &height)) || !width || !height)
        return nullptr;

    const double fit = std::min(static_cast<double>(max_width) / width, static_cast<double>(max_height) / height);
    const UINT target_width = std::max<UINT>(1, static_cast<UINT>(width * fit));
    const UINT target_height = std::max<UINT>(1, static_cast<UINT>(height * fit));
    if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(frame.Get(), target_width, target_height, WICBitmapInterpolationModeFant)) ||
        FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(scaler.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
            nullptr, 0.0, WICBitmapPaletteTypeCustom)))
        return nullptr;

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = static_cast<LONG>(target_width);
    info.bmiHeader.biHeight = -static_cast<LONG>(target_height); // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* pixels = nullptr;
    const HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!bitmap) return nullptr;
    if (FAILED(converter->CopyPixels(nullptr, target_width * 4, target_width * target_height * 4,
            static_cast<BYTE*>(pixels)))) {
        DeleteObject(bitmap);
        return nullptr;
    }
    if (dark_ink != CLR_INVALID) {
        auto* pixel = static_cast<BYTE*>(pixels); // premultiplied B, G, R, A
        for (UINT index = 0; index < target_width * target_height; ++index, pixel += 4) {
            const unsigned alpha = pixel[3];
            if (!alpha) continue;
            // Un-premultiply to judge the colour itself, not its coverage.
            const unsigned blue = pixel[0] * 255U / alpha, green = pixel[1] * 255U / alpha;
            if (blue > 170 && green > 110) continue; // the light-blue initial stays
            pixel[0] = static_cast<BYTE>(GetBValue(dark_ink) * alpha / 255U);
            pixel[1] = static_cast<BYTE>(GetGValue(dark_ink) * alpha / 255U);
            pixel[2] = static_cast<BYTE>(GetRValue(dark_ink) * alpha / 255U);
        }
    }
    size = {static_cast<LONG>(target_width), static_cast<LONG>(target_height)};
    return bitmap;
}

} // namespace idesk
