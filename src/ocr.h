#pragma once
#include "image.h"
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Security.Cryptography.h>

struct OcrWordBox {
    int x = 0, y = 0, w = 0, h = 0; // 原圖座標
    std::wstring text;
};
struct OcrOutput {
    std::wstring text;              // 去空白全文
    std::vector<OcrWordBox> words;
    bool ok = false;
};

// Windows 內建 OCR（繁體中文），原生呼叫，不再需要 PowerShell 輔助腳本
class OcrEngineWrapper {
public:
    bool Init(std::wstring& error) {
        using namespace winrt::Windows::Media::Ocr;
        const wchar_t* tags[] = {L"zh-Hant-TW", L"zh-TW", L"zh-Hant", L"zh"};
        for (auto tag : tags) {
            try {
                auto lang = winrt::Windows::Globalization::Language(tag);
                if (OcrEngine::IsLanguageSupported(lang)) {
                    engine_ = OcrEngine::TryCreateFromLanguage(lang);
                    if (engine_) { languageTag_ = tag; return true; }
                }
            } catch (...) {}
        }
        error = L"Windows 沒有繁體中文 OCR 語言包，請到「設定 > 時間與語言 > 語言」"
                L"為繁體中文安裝「光學字元辨識」選用功能。";
        return false;
    }
    bool Ready() const { return engine_ != nullptr; }
    std::wstring LanguageTag() const { return languageTag_; }

    // 放大倍率：小裁切圖放大 3 倍辨識率較好（同舊版 ocr.ps1）；全畫面用 1
    OcrOutput Recognize(const Image& img, int upscale) {
        OcrOutput out;
        if (!engine_ || img.Empty()) return out;
        try {
            Image scaled = img;
            double factor = 1.0;
            uint32_t maxDim = winrt::Windows::Media::Ocr::OcrEngine::MaxImageDimension();
            int targetW = img.width * std::max(1, upscale);
            int targetH = img.height * std::max(1, upscale);
            if (maxDim > 0 && (targetW > (int)maxDim || targetH > (int)maxDim)) {
                double s = std::min((double)maxDim / targetW, (double)maxDim / targetH);
                targetW = std::max(1, (int)(targetW * s));
                targetH = std::max(1, (int)(targetH * s));
            }
            if (targetW != img.width || targetH != img.height) {
                scaled = ScaleImage(img, targetW, targetH);
                factor = (double)targetW / img.width;
            }
            auto buffer = winrt::Windows::Security::Cryptography::CryptographicBuffer::
                CreateFromByteArray(winrt::array_view<const uint8_t>(
                    scaled.pixels.data(), scaled.pixels.data() + scaled.pixels.size()));
            auto bitmap = winrt::Windows::Graphics::Imaging::SoftwareBitmap::CreateCopyFromBuffer(
                buffer, winrt::Windows::Graphics::Imaging::BitmapPixelFormat::Bgra8,
                scaled.width, scaled.height,
                winrt::Windows::Graphics::Imaging::BitmapAlphaMode::Ignore);
            auto result = engine_.RecognizeAsync(bitmap).get();
            out.ok = true;
            for (auto line : result.Lines()) {
                for (auto word : line.Words()) {
                    OcrWordBox box;
                    auto rect = word.BoundingRect();
                    box.x = (int)std::round(rect.X / factor);
                    box.y = (int)std::round(rect.Y / factor);
                    box.w = (int)std::round(rect.Width / factor);
                    box.h = (int)std::round(rect.Height / factor);
                    box.text = StripSpaces(std::wstring(word.Text()));
                    if (!box.text.empty()) {
                        out.words.push_back(box);
                        out.text += box.text;
                    }
                }
            }
            if (out.text.empty())
                out.text = StripSpaces(std::wstring(result.Text()));
        } catch (...) {
            out.ok = false;
        }
        return out;
    }

private:
    winrt::Windows::Media::Ocr::OcrEngine engine_{nullptr};
    std::wstring languageTag_;
    static std::wstring StripSpaces(const std::wstring& s) {
        std::wstring out;
        for (wchar_t c : s)
            if (c != L' ' && c != L'\t' && c != L'\r' && c != L'\n' && c != 0x3000)
                out.push_back(c);
        return out;
    }
};
