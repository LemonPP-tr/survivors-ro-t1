#pragma once
#include "util.h"
#include <wincodec.h>
#include <cstring>

// BGRA8 影像（每像素 4 bytes，B,G,R,A；stride = width*4）
struct Image {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels; // BGRA
    bool Empty() const { return width <= 0 || height <= 0 || pixels.empty(); }
    const uint8_t* Px(int x, int y) const { return &pixels[((size_t)y * width + x) * 4]; }
    uint8_t* Px(int x, int y) { return &pixels[((size_t)y * width + x) * 4]; }
};

inline Image CropImage(const Image& src, int x, int y, int w, int h) {
    Image out;
    x = std::clamp(x, 0, std::max(0, src.width - 1));
    y = std::clamp(y, 0, std::max(0, src.height - 1));
    w = std::clamp(w, 1, src.width - x);
    h = std::clamp(h, 1, src.height - y);
    out.width = w; out.height = h;
    out.pixels.resize((size_t)w * h * 4);
    for (int row = 0; row < h; ++row)
        memcpy(out.Px(0, row), src.Px(x, y + row), (size_t)w * 4);
    return out;
}

// 雙線性縮放（OCR 放大 3 倍用；縮小也適用）
inline Image ScaleImage(const Image& src, int newW, int newH) {
    if (src.Empty() || newW <= 0 || newH <= 0) return {};
    Image out; out.width = newW; out.height = newH;
    out.pixels.resize((size_t)newW * newH * 4);
    for (int y = 0; y < newH; ++y) {
        double sy = (y + 0.5) * src.height / newH - 0.5;
        int y0 = std::clamp((int)floor(sy), 0, src.height - 1);
        int y1 = std::min(y0 + 1, src.height - 1);
        double fy = std::clamp(sy - y0, 0.0, 1.0);
        for (int x = 0; x < newW; ++x) {
            double sx = (x + 0.5) * src.width / newW - 0.5;
            int x0 = std::clamp((int)floor(sx), 0, src.width - 1);
            int x1 = std::min(x0 + 1, src.width - 1);
            double fx = std::clamp(sx - x0, 0.0, 1.0);
            const uint8_t* p00 = src.Px(x0, y0); const uint8_t* p10 = src.Px(x1, y0);
            const uint8_t* p01 = src.Px(x0, y1); const uint8_t* p11 = src.Px(x1, y1);
            uint8_t* d = out.Px(x, y);
            for (int c = 0; c < 4; ++c) {
                double v = p00[c] * (1 - fx) * (1 - fy) + p10[c] * fx * (1 - fy) +
                           p01[c] * (1 - fx) * fy + p11[c] * fx * fy;
                d[c] = (uint8_t)std::clamp(v + 0.5, 0.0, 255.0);
            }
        }
    }
    return out;
}

// 最近鄰縮放（圖示模板比對用，同 C# 版）
inline Image ScaleNearest(const Image& src, int newW, int newH) {
    if (src.Empty() || newW <= 0 || newH <= 0) return {};
    Image out; out.width = newW; out.height = newH;
    out.pixels.resize((size_t)newW * newH * 4);
    for (int y = 0; y < newH; ++y) {
        int sy = std::min(src.height - 1, (int)((y + 0.5) * src.height / newH));
        for (int x = 0; x < newW; ++x) {
            int sx = std::min(src.width - 1, (int)((x + 0.5) * src.width / newW));
            memcpy(out.Px(x, y), src.Px(sx, sy), 4);
        }
    }
    return out;
}

// OCR 前處理：灰階＋依背景明暗反轉＋二值化（金字/白字深底卡名用）
inline Image PreprocessForOcr(const Image& src) {
    if (src.Empty()) return {};
    Image out; out.width = src.width; out.height = src.height;
    out.pixels.resize(src.pixels.size());
    double mean = 0;
    for (size_t i = 0; i + 3 < src.pixels.size(); i += 4)
        mean += 0.114 * src.pixels[i] + 0.587 * src.pixels[i + 1] + 0.299 * src.pixels[i + 2];
    mean /= std::max<size_t>(1, src.pixels.size() / 4);
    bool darkBg = mean < 128;
    for (size_t i = 0; i + 3 < src.pixels.size(); i += 4) {
        double gray = 0.114 * src.pixels[i] + 0.587 * src.pixels[i + 1] +
                      0.299 * src.pixels[i + 2];
        uint8_t v = darkBg ? (gray > 110 ? 0 : 255) : (gray < 145 ? 0 : 255);
        out.pixels[i] = out.pixels[i + 1] = out.pixels[i + 2] = v;
        out.pixels[i + 3] = 255;
    }
    return out;
}

// ---- WIC PNG 讀寫 ----
inline IWICImagingFactory* WicFactory() {
    static IWICImagingFactory* factory = nullptr;
    if (!factory) {
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                         IID_PPV_ARGS(&factory));
    }
    return factory;
}

inline bool SavePng(const Image& img, const std::wstring& path) {
    if (img.Empty()) return false;
    IWICImagingFactory* factory = WicFactory();
    if (!factory) return false;
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    bool ok = false;
    if (SUCCEEDED(factory->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
        SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) &&
        SUCCEEDED(frame->Initialize(nullptr))) {
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        frame->SetSize((UINT)img.width, (UINT)img.height);
        frame->SetPixelFormat(&format);
        if (SUCCEEDED(frame->WritePixels((UINT)img.height, (UINT)img.width * 4,
                                         (UINT)img.pixels.size(),
                                         const_cast<BYTE*>(img.pixels.data()))) &&
            SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit()))
            ok = true;
    }
    if (frame) frame->Release();
    if (encoder) encoder->Release();
    if (stream) stream->Release();
    return ok;
}

inline bool LoadPng(const std::wstring& path, Image& out) {
    IWICImagingFactory* factory = WicFactory();
    if (!factory) return false;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    bool ok = false;
    if (SUCCEEDED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                     WICDecodeMetadataCacheOnDemand, &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) &&
        SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
        SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA,
                                        WICBitmapDitherTypeNone, nullptr, 0.0,
                                        WICBitmapPaletteTypeCustom))) {
        UINT w = 0, h = 0;
        converter->GetSize(&w, &h);
        if (w > 0 && h > 0 && w < 8192 && h < 8192) {
            out.width = (int)w; out.height = (int)h;
            out.pixels.resize((size_t)w * h * 4);
            ok = SUCCEEDED(converter->CopyPixels(nullptr, w * 4, (UINT)out.pixels.size(),
                                                 out.pixels.data()));
        }
    }
    if (converter) converter->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    return ok;
}

// ---- ZIP（store，不壓縮；DEBUG 匯出用）----
struct ZipEntry { std::string name; std::vector<uint8_t> data; };
inline bool WriteZipStore(const std::wstring& path, const std::vector<ZipEntry>& entries) {
    std::vector<uint8_t> out;
    auto put16 = [&](uint16_t v) { out.push_back(v & 0xFF); out.push_back(v >> 8); };
    auto put32 = [&](uint32_t v) { put16(v & 0xFFFF); put16(v >> 16); };
    struct Central { std::string name; uint32_t crc, size, offset; };
    std::vector<Central> centrals;
    for (const auto& e : entries) {
        Central c; c.name = e.name; c.size = (uint32_t)e.data.size();
        c.crc = Crc32(e.data.data(), e.data.size());
        c.offset = (uint32_t)out.size();
        put32(0x04034b50); put16(20); put16(0x0800); // UTF-8 檔名旗標
        put16(0); put16(0); put16(0x21);           // store、時間、日期(1980-01-01)
        put32(c.crc); put32(c.size); put32(c.size);
        put16((uint16_t)e.name.size()); put16(0);
        out.insert(out.end(), e.name.begin(), e.name.end());
        out.insert(out.end(), e.data.begin(), e.data.end());
        centrals.push_back(c);
    }
    uint32_t centralStart = (uint32_t)out.size();
    for (const auto& c : centrals) {
        put32(0x02014b50); put16(20); put16(20); put16(0x0800);
        put16(0); put16(0); put16(0x21);
        put32(c.crc); put32(c.size); put32(c.size);
        put16((uint16_t)c.name.size()); put16(0); put16(0); put16(0); put16(0);
        put32(0); put32(c.offset);
        out.insert(out.end(), c.name.begin(), c.name.end());
    }
    uint32_t centralSize = (uint32_t)out.size() - centralStart;
    put32(0x06054b50); put16(0); put16(0);
    put16((uint16_t)centrals.size()); put16((uint16_t)centrals.size());
    put32(centralSize); put32(centralStart); put16(0);
    return WriteFileBytes(path, out.data(), out.size());
}
