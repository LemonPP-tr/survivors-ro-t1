// 本地透明覆蓋層：自己的置頂點擊穿透視窗，畫在遊戲畫面上方，不進遊戲頁面。
#pragma once
#include <windows.h>
#include <string>

struct OverlayState {
    bool visible = false;
    RECT clientScreen{};      // 遊戲 client 區螢幕座標
    double mvpRatio = -1;     // 0~1，-1 不顯示
    int grapeX = -1, grapeY = -1; // client 座標，-1 不顯示
    std::wstring label;       // 左上小字（職業/次數）
};

class Overlay {
public:
    bool Create(HINSTANCE inst) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = inst;
        wc.lpszClassName = L"SurvivorsROOverlay";
        RegisterClassW(&wc);
        hwnd_ = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE |
                WS_EX_TOOLWINDOW,
            wc.lpszClassName, L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, inst,
            nullptr);
        return hwnd_ != nullptr;
    }

    void Update(const OverlayState& st) {
        if (!hwnd_) return;
        if (!st.visible) {
            if (shown_) { ShowWindow(hwnd_, SW_HIDE); shown_ = false; }
            return;
        }
        int w = st.clientScreen.right - st.clientScreen.left;
        int h = st.clientScreen.bottom - st.clientScreen.top;
        if (w <= 0 || h <= 0) return;

        HDC screen = GetDC(nullptr);
        HDC mem = CreateCompatibleDC(screen);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bmp) { DeleteDC(mem); ReleaseDC(nullptr, screen); return; }
        HGDIOBJ old = SelectObject(mem, bmp);
        memset(bits, 0, (size_t)w * h * 4);

        auto px = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
            if (x < 0 || y < 0 || x >= w || y >= h) return;
            uint8_t* p = (uint8_t*)bits + ((size_t)y * w + x) * 4;
            p[0] = (uint8_t)(b * a / 255); p[1] = (uint8_t)(g * a / 255);
            p[2] = (uint8_t)(r * a / 255); p[3] = a;
        };
        auto fillRect = [&](int x, int y, int rw, int rh, uint8_t r, uint8_t g,
                            uint8_t b, uint8_t a) {
            for (int yy = y; yy < y + rh; ++yy)
                for (int xx = x; xx < x + rw; ++xx) px(xx, yy, r, g, b, a);
        };

        HFONT font = CreateFontW(-16, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                                 DEFAULT_PITCH, L"Microsoft JhengHei");
        HGDIOBJ oldFont = SelectObject(mem, font);
        SetBkMode(mem, TRANSPARENT);

        // MVP 血條：時間膠囊下方置中（同插件位置概念，本地繪製）
        if (st.mvpRatio >= 0) {
            int barW = (int)(w * 0.18), barH = 8;
            int barX = (w - barW) / 2, barY = (int)(h * 0.175);
            fillRect(barX - 2, barY - 2, barW + 4, barH + 4, 0, 0, 0, 160);
            fillRect(barX, barY, barW, barH, 60, 10, 10, 220);
            fillRect(barX, barY, (int)(barW * st.mvpRatio), barH, 229, 72, 77, 255);
            wchar_t text[64];
            swprintf_s(text, L"MVP %.1f%%", st.mvpRatio * 100.0);
            SetTextColor(mem, RGB(255, 143, 163));
            TextOutW(mem, barX + barW + 8, barY - 5, text, (int)wcslen(text));
        }
        // 葡萄標記：小地圖橘色點外加圈
        if (st.grapeX >= 0) {
            int cx = st.grapeX, cy = st.grapeY, radius = 16;
            for (int t = 0; t < 360; ++t) {
                double rad = t * 3.14159265 / 180.0;
                for (int rr = radius - 1; rr <= radius + 1; ++rr)
                    px(cx + (int)(rr * cos(rad)), cy + (int)(rr * sin(rad)),
                       255, 165, 0, 255);
            }
            SetTextColor(mem, RGB(255, 165, 0));
            TextOutW(mem, cx + radius + 4, cy - 8, L"葡萄", 2);
        }
        if (!st.label.empty()) {
            SetTextColor(mem, RGB(255, 215, 94));
            TextOutW(mem, 12, h - 28, st.label.c_str(), (int)st.label.size());
        }

        POINT dst{st.clientScreen.left, st.clientScreen.top};
        SIZE size{w, h};
        POINT src{0, 0};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(hwnd_, screen, &dst, &size, mem, &src, 0, &blend,
                            ULW_ALPHA);
        SelectObject(mem, oldFont);
        DeleteObject(font);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        ReleaseDC(nullptr, screen);
        if (!shown_) { ShowWindow(hwnd_, SW_SHOWNOACTIVATE); shown_ = true; }
    }

private:
    HWND hwnd_ = nullptr;
    bool shown_ = false;
};
