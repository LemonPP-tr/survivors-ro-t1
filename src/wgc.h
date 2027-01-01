#pragma once
#include "image.h"
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dwmapi.h>

// Clang/MinGW 下 __uuidof 不可用，cppwinrt 的 guid_of 對這兩個 interop 介面
// 會變成全零 GUID，導致 WGC 啟動 E_NOINTERFACE（不支援此介面）。明確給 IID。
namespace winrt::impl {
template <>
inline constexpr guid guid_v<::IGraphicsCaptureItemInterop>{
    0x3628e81b, 0x3cac, 0x4c60, {0xb7, 0xf4, 0x23, 0xce, 0x0e, 0x0c, 0x33, 0x56}};
template <>
inline constexpr guid guid_v<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>{
    0xa9b3d012, 0x3df2, 0x4ee3, {0xb8, 0xd1, 0x86, 0x95, 0xf4, 0x57, 0xd3, 0xc1}};
}  // namespace winrt::impl

// Windows Graphics Capture（WGC）擷取單一視窗：
// - 視窗被其他視窗遮住也能抓到正確畫面（PrintWindow / CopyFromScreen 做不到）
// - 不注入、不讀遊戲記憶體，只拿系統合成器給的視窗畫面
// - 視窗最小化時沒有新畫面（Chrome 停止渲染），呼叫端要提示使用者還原視窗
class WgcCapture {
public:
    ~WgcCapture() { Stop(); }

    static bool IsSupported() {
        try {
            return winrt::Windows::Graphics::Capture::GraphicsCaptureSession::IsSupported();
        } catch (...) { return false; }
    }

    HWND Window() const { return hwnd_; }
    bool Active() const { return session_ != nullptr; }
    std::wstring LastError() const { return lastError_; }

    bool Start(HWND hwnd) {
        Stop();
        lastError_.clear();
        if (!IsSupported()) {
            lastError_ = L"此 Windows 版本不支援 Windows Graphics Capture（需 Windows 10 1903 以上）";
            return false;
        }
        try {
            if (!EnsureDevice()) return false;
            auto factory = winrt::get_activation_factory<
                winrt::Windows::Graphics::Capture::GraphicsCaptureItem,
                ::IGraphicsCaptureItemInterop>();
            winrt::Windows::Graphics::Capture::GraphicsCaptureItem item{nullptr};
            HRESULT hr = factory->CreateForWindow(
                hwnd, winrt::guid_of<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>(),
                winrt::put_abi(item));
            if (FAILED(hr) || !item) {
                lastError_ = L"WGC CreateForWindow 失敗（視窗可能已關閉或最小化）";
                return false;
            }
            item_ = item;
            auto size = item_.Size();
            if (size.Width <= 0 || size.Height <= 0) {
                lastError_ = L"WGC 視窗尺寸為 0（視窗可能最小化）";
                Stop();
                return false;
            }
            pool_ = winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool::
                CreateFreeThreaded(
                    device_,
                    winrt::Windows::Graphics::DirectX::DirectXPixelFormat::
                        B8G8R8A8UIntNormalized,
                    2, size);
            session_ = pool_.CreateCaptureSession(item_);
            // 不擷取滑鼠游標；Win11 起可關閉黃色擷取邊框（Win10 邊框仍會顯示）
            try { session_.IsCursorCaptureEnabled(false); } catch (...) {}
            try { session_.IsBorderRequired(false); } catch (...) {}
            poolSize_ = size;
            hwnd_ = hwnd;
            session_.StartCapture();
            return true;
        } catch (const winrt::hresult_error& e) {
            lastError_ = L"WGC 啟動失敗：" + std::wstring(e.message());
            Stop();
            return false;
        } catch (...) {
            lastError_ = L"WGC 啟動失敗（未知錯誤）";
            Stop();
            return false;
        }
    }

    void Stop() {
        try { if (session_) session_.Close(); } catch (...) {}
        try { if (pool_) pool_.Close(); } catch (...) {}
        session_ = nullptr; pool_ = nullptr; item_ = nullptr;
        hwnd_ = nullptr;
        lastImage_ = Image{};
        staging_ = nullptr;
        stagingW_ = stagingH_ = 0;
    }

    // 取得最新一張畫面（整個視窗含標題列）；timeoutMs 內等不到新畫面回傳 false
    bool GrabLatest(Image& out, int timeoutMs) {
        if (!pool_) return false;
        try {
            winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame frame{nullptr};
            auto deadline = GetTickCount64() + (ULONGLONG)std::max(0, timeoutMs);
            while (true) {
                // 排空佇列，只留最新一張
                while (auto next = pool_.TryGetNextFrame()) frame = next;
                if (frame) break;
                if (GetTickCount64() >= deadline) {
                    // 靜止畫面 Chrome 可能不送新幀：回傳上一張快取，不乾等
                    if (!lastImage_.Empty()) { out = lastImage_; return true; }
                    return false;
                }
                Sleep(15);
            }
            auto contentSize = frame.ContentSize();
            if (contentSize.Width <= 0 || contentSize.Height <= 0) return false;
            // 視窗尺寸改變：重建 frame pool 尺寸（session 繼續）
            if (contentSize.Width != poolSize_.Width || contentSize.Height != poolSize_.Height) {
                pool_.Recreate(device_,
                               winrt::Windows::Graphics::DirectX::DirectXPixelFormat::
                                   B8G8R8A8UIntNormalized,
                               2, contentSize);
                poolSize_ = contentSize;
            }
            auto surface = frame.Surface();
            auto access = surface.as<::Windows::Graphics::DirectX::Direct3D11::
                                         IDirect3DDxgiInterfaceAccess>();
            winrt::com_ptr<ID3D11Texture2D> texture;
            HRESULT hr = access->GetInterface(IID_PPV_ARGS(texture.put()));
            if (FAILED(hr) || !texture) return false;
            if (!CopyTextureToImage(texture.get(), contentSize.Width,
                                    contentSize.Height, out))
                return false;
            lastImage_ = out;
            return true;
        } catch (...) {
            return false;
        }
    }

private:
    HWND hwnd_ = nullptr;
    Image lastImage_;
    std::wstring lastError_;
    winrt::com_ptr<ID3D11Device> d3dDevice_;
    winrt::com_ptr<ID3D11DeviceContext> d3dContext_;
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice device_{nullptr};
    winrt::Windows::Graphics::Capture::GraphicsCaptureItem item_{nullptr};
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool pool_{nullptr};
    winrt::Windows::Graphics::Capture::GraphicsCaptureSession session_{nullptr};
    winrt::Windows::Graphics::SizeInt32 poolSize_{0, 0};
    winrt::com_ptr<ID3D11Texture2D> staging_;
    int stagingW_ = 0, stagingH_ = 0;

    bool EnsureDevice() {
        if (device_) return true;
        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
                                      D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
                                       levels, (UINT)std::size(levels), D3D11_SDK_VERSION,
                                       d3dDevice_.put(), nullptr, d3dContext_.put());
        if (FAILED(hr)) { // 沒獨顯/驅動異常時退回 WARP 軟體裝置
            hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels,
                                   (UINT)std::size(levels), D3D11_SDK_VERSION,
                                   d3dDevice_.put(), nullptr, d3dContext_.put());
        }
        if (FAILED(hr)) {
            lastError_ = L"D3D11 裝置建立失敗";
            return false;
        }
        winrt::com_ptr<IDXGIDevice> dxgi;
        hr = d3dDevice_->QueryInterface(IID_PPV_ARGS(dxgi.put()));
        if (FAILED(hr)) { lastError_ = L"IDXGIDevice 取得失敗"; return false; }
        hr = CreateDirect3D11DeviceFromDXGIDevice(
            dxgi.get(), reinterpret_cast<::IInspectable**>(winrt::put_abi(device_)));
        if (FAILED(hr) || !device_) {
            lastError_ = L"CreateDirect3D11DeviceFromDXGIDevice 失敗";
            return false;
        }
        return true;
    }

    bool CopyTextureToImage(ID3D11Texture2D* texture, int width, int height, Image& out) {
        if (!staging_ || stagingW_ != width || stagingH_ != height) {
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = (UINT)width; desc.Height = (UINT)height;
            desc.MipLevels = 1; desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_STAGING;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            staging_ = nullptr;
            HRESULT hr = d3dDevice_->CreateTexture2D(&desc, nullptr, staging_.put());
            if (FAILED(hr)) return false;
            stagingW_ = width; stagingH_ = height;
        }
        D3D11_BOX box{0, 0, 0, (UINT)width, (UINT)height, 1};
        d3dContext_->CopySubresourceRegion(staging_.get(), 0, 0, 0, 0, texture, 0, &box);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        HRESULT hr = d3dContext_->Map(staging_.get(), 0, D3D11_MAP_READ, 0, &mapped);
        if (FAILED(hr)) return false;
        out.width = width; out.height = height;
        out.pixels.resize((size_t)width * height * 4);
        const uint8_t* src = static_cast<const uint8_t*>(mapped.pData);
        for (int y = 0; y < height; ++y)
            memcpy(out.Px(0, y), src + (size_t)y * mapped.RowPitch, (size_t)width * 4);
        d3dContext_->Unmap(staging_.get(), 0);
        return true;
    }
};

// 把 WGC 的「整個視窗」畫面裁成 client area（卡片區域座標以 client 為準）
inline bool CropToClientArea(HWND hwnd, const Image& windowImage, Image& clientImage) {
    RECT windowRect{}, clientRect{};
    // WGC 擷取的是 DWM 可見邊框範圍，不是 GetWindowRect 的陰影/調整邊框
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &windowRect,
                                     sizeof(windowRect))))
        if (!GetWindowRect(hwnd, &windowRect)) return false;
    if (!GetClientRect(hwnd, &clientRect)) return false;
    POINT clientOrigin{0, 0};
    if (!ClientToScreen(hwnd, &clientOrigin)) return false;
    int windowW = windowRect.right - windowRect.left;
    int windowH = windowRect.bottom - windowRect.top;
    int clientW = clientRect.right - clientRect.left;
    int clientH = clientRect.bottom - clientRect.top;
    if (windowW <= 0 || windowH <= 0 || clientW <= 0 || clientH <= 0) return false;
    double scaleX = (double)windowImage.width / windowW;
    double scaleY = (double)windowImage.height / windowH;
    int x = (int)std::round((clientOrigin.x - windowRect.left) * scaleX);
    int y = (int)std::round((clientOrigin.y - windowRect.top) * scaleY);
    int w = (int)std::round(clientW * scaleX);
    int h = (int)std::round(clientH * scaleY);
    clientImage = CropImage(windowImage, x, y, w, h);
    return !clientImage.Empty();
}
