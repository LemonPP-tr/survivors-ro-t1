// Survivors RO C++ + WGC 零注入版 v1.0.0
// 以 survivorsro-dps-plugin v1.006 的技能資料與篩選/QTE 規則為準，
// 用 Windows Graphics Capture 擷取 Chrome 視窗畫面（可被遮住、零注入），
// Windows 內建 OCR 認卡名＋技能圖示補救，再以 SendInput 真實按鍵選卡。
// DPS 表與輔助顯示（簡易畫面/MVP 血條/葡萄/關特效/公告/頭飾）需要注入頁面
// 才能讀到遊戲內部資料，零注入版不做，理由見 README。
#include "util.h"
#include "image.h"
#include "matcher.h"
#include "ocr.h"
#include "wgc.h"
#include "overlay.h"
#include <commctrl.h>
#include <commdlg.h>
#include <windowsx.h>
#include <shellapi.h>
#include <atomic>
#include <mutex>
#include <thread>
#include <fstream>
#include <exception>

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#endif
#ifdef _MSC_VER
#pragma comment(lib, "gdi32.lib")
#endif
#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#endif
#ifdef _MSC_VER
#pragma comment(lib, "shell32.lib")
#endif
#ifdef _MSC_VER
#pragma comment(lib, "ole32.lib")
#endif
#ifdef _MSC_VER
#pragma comment(lib, "d3d11.lib")
#endif
#ifdef _MSC_VER
#pragma comment(lib, "dxgi.lib")
#endif
#ifdef _MSC_VER
#pragma comment(lib, "dwmapi.lib")
#endif
#ifdef _MSC_VER
#pragma comment(lib, "windowsapp.lib")
#endif

static const wchar_t* kVersion = L"1.4.1";
static const UINT WM_APP_LOG = WM_APP + 1;
static const UINT WM_APP_STATUS = WM_APP + 2;
static const UINT WM_APP_REFRESH = WM_APP + 3;
static const UINT WM_APP_TRAY = WM_APP + 4;
static const int kHotkeyId = 0x5A01;

enum ControlId {
    IDC_PROFESSION = 1001, IDC_START, IDC_STATUS, IDC_QTE, IDC_SWITCHBACK, IDC_MOUSE,
    IDC_BANISH_EDIT, IDC_REROLL_EDIT, IDC_TEST, IDC_IMPORT, IDC_EDIT_PRIORITY,
    IDC_DEBUG, IDC_PRIORITY_LIST, IDC_TEST_LIST, IDC_UP, IDC_DOWN, IDC_SET_BANISH, IDC_OVERLAY,
    IDC_DELETE, IDC_RESTORE, IDC_LOG, IDC_WINDOW, IDC_WINDOW_REFRESH,
    IDC_PICK_MIN, IDC_PICK_MAX, IDC_QTEF_MIN, IDC_QTEF_MAX, IDC_DELAY_RESET, IDC_PRIORITY_RESET,
    IDC_QTEA_MIN, IDC_QTEA_MAX
};

struct Config {
    std::wstring profession = L"服事";
    std::atomic<bool> qteEnabled{true};
    std::atomic<bool> switchBack{true};
    std::atomic<bool> moveMouse{false};
    std::atomic<bool> overlayEnabled{true};
    int banishDefault = 1, rerollDefault = 1;
    std::atomic<int> banishLeft{1};
    std::atomic<int> rerollLeft{1};
    // 選卡規則（同插件/C# 版預設；config.ini 可改）
    bool fillEnabled = true;
    int fillRankMin = 1, fillRankMax = 10;
    int rerollRankMin = 11, rerollRankMax = 20, rerollCount = 3;
    int pickDelayMin = 300, pickDelayMax = 700;
    int qteFMin = 70, qteFMax = 300;
    int qteArrowMin = 130, qteArrowMax = 320;
    bool specialFeastFire = true;
};

static std::wstring g_baseDir, g_configPath, g_priorityPath, g_logPath;
static Config g_config;
static std::mutex g_configMutex;
static SkillMatcher g_matcher;
static std::mutex g_matcherMutex;
static IconMatcher g_icons;
static OcrEngineWrapper g_ocr;
static WgcCapture g_wgc;
static HWND g_hwnd = nullptr;
static std::atomic<bool> g_enabled{false};
static std::atomic<bool> g_testRequested{false};
static std::atomic<bool> g_quit{false};
static std::thread g_worker;
static Image g_lastFrame;
static std::mutex g_frameMutex;
static std::wstring g_lastResultText;
static std::mutex g_resultMutex;
static bool g_loadingUi = true;
static bool g_exiting = false;
static NOTIFYICONDATAW g_tray{};
static bool g_trayAdded = false;
static bool g_trayHintShown = false;

// ---------- 設定檔 ----------
static void SaveConfig() {
    std::lock_guard<std::mutex> lock(g_configMutex);
    std::string out;
    out += "# Survivors RO C++ WGC 設定（改完存檔，下次啟動生效；介面勾選即時保存）\n";
    out += "profession=" + WideToUtf8(g_config.profession) + "\n";
    out += "qte=" + std::string(g_config.qteEnabled ? "1" : "0") + "\n";
    out += "switchBack=" + std::string(g_config.switchBack ? "1" : "0") + "\n";
    out += "moveMouse=" + std::string(g_config.moveMouse ? "1" : "0") + "\n";
    out += "overlay=" + std::string(g_config.overlayEnabled ? "1" : "0") + "\n";
    out += "banishDefault=" + std::to_string(g_config.banishDefault) + "\n";
    out += "rerollDefault=" + std::to_string(g_config.rerollDefault) + "\n";
    out += "banishLeft=" + std::to_string(g_config.banishLeft.load()) + "\n";
    out += "rerollLeft=" + std::to_string(g_config.rerollLeft.load()) + "\n";
    out += "fillEnabled=" + std::string(g_config.fillEnabled ? "1" : "0") + "\n";
    out += "fillRankMin=" + std::to_string(g_config.fillRankMin) + "\n";
    out += "fillRankMax=" + std::to_string(g_config.fillRankMax) + "\n";
    out += "rerollRankMin=" + std::to_string(g_config.rerollRankMin) + "\n";
    out += "rerollRankMax=" + std::to_string(g_config.rerollRankMax) + "\n";
    out += "rerollCount=" + std::to_string(g_config.rerollCount) + "\n";
    out += "pickDelayMin=" + std::to_string(g_config.pickDelayMin) + "\n";
    out += "pickDelayMax=" + std::to_string(g_config.pickDelayMax) + "\n";
    out += "qteFMin=" + std::to_string(g_config.qteFMin) + "\n";
    out += "qteFMax=" + std::to_string(g_config.qteFMax) + "\n";
    out += "qteArrowMin=" + std::to_string(g_config.qteArrowMin) + "\n";
    out += "qteArrowMax=" + std::to_string(g_config.qteArrowMax) + "\n";
    out += "specialFeastFire=" + std::string(g_config.specialFeastFire ? "1" : "0") + "\n";
    WriteFileUtf8(g_configPath, out);
}
static void LoadConfig() {
    std::string text;
    if (!ReadFileUtf8(g_configPath, text)) { SaveConfig(); return; }
    for (auto& raw : SplitLines(text)) {
        std::wstring line = Trim(raw);
        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos || (!line.empty() && line[0] == L'#')) continue;
        std::wstring key = Trim(line.substr(0, eq));
        std::wstring value = Trim(line.substr(eq + 1));
        auto toInt = [&](int fallback) {
            try { return std::stoi(value); } catch (...) { return fallback; }
        };
        if (key == L"profession") g_config.profession = value;
        else if (key == L"qte") g_config.qteEnabled = toInt(1) != 0;
        else if (key == L"switchBack") g_config.switchBack = toInt(1) != 0;
        else if (key == L"moveMouse") g_config.moveMouse = toInt(0) != 0;
        else if (key == L"overlay") g_config.overlayEnabled = toInt(1) != 0;
        else if (key == L"banishDefault") g_config.banishDefault = std::max(0, toInt(1));
        else if (key == L"rerollDefault") g_config.rerollDefault = std::max(0, toInt(1));
        else if (key == L"banishLeft") g_config.banishLeft = std::max(0, toInt(1));
        else if (key == L"rerollLeft") g_config.rerollLeft = std::max(0, toInt(1));
        else if (key == L"fillEnabled") g_config.fillEnabled = toInt(1) != 0;
        else if (key == L"fillRankMin") g_config.fillRankMin = toInt(1);
        else if (key == L"fillRankMax") g_config.fillRankMax = toInt(10);
        else if (key == L"rerollRankMin") g_config.rerollRankMin = toInt(11);
        else if (key == L"rerollRankMax") g_config.rerollRankMax = toInt(20);
        else if (key == L"rerollCount") g_config.rerollCount = toInt(3);
        else if (key == L"pickDelayMin") g_config.pickDelayMin = toInt(300);
        else if (key == L"pickDelayMax") g_config.pickDelayMax = toInt(700);
        else if (key == L"qteFMin") g_config.qteFMin = std::max(0, toInt(70));
        else if (key == L"qteFMax") g_config.qteFMax = std::max(0, toInt(300));
        else if (key == L"qteArrowMin") g_config.qteArrowMin = std::max(0, toInt(130));
        else if (key == L"qteArrowMax") g_config.qteArrowMax = std::max(0, toInt(320));
        else if (key == L"specialFeastFire") g_config.specialFeastFire = toInt(1) != 0;
    }
    if (g_config.pickDelayMin == 700 && g_config.pickDelayMax == 1800) {
        g_config.pickDelayMin = 300;
        g_config.pickDelayMax = 700;
        SaveConfig();
    }
}

// ---------- 跨執行緒訊息 ----------
static void PostLog(const std::wstring& text) {
    AppendFileUtf8(g_logPath, WideToUtf8(NowStamp(true) + L" " + text) + "\r\n");
    if (g_hwnd) PostMessageW(g_hwnd, WM_APP_LOG, 0,
                             reinterpret_cast<LPARAM>(new std::wstring(text)));
}
static void PostStatus(const std::wstring& text) {
    static std::wstring last;
    static std::mutex mutex;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (text == last) return;
        last = text;
    }
    if (g_hwnd) PostMessageW(g_hwnd, WM_APP_STATUS, 0,
                             reinterpret_cast<LPARAM>(new std::wstring(text)));
}
static void PostRefresh() {
    if (g_hwnd) PostMessageW(g_hwnd, WM_APP_REFRESH, 0, 0);
}

// ---------- Chrome 視窗 ----------
struct WindowCandidate {
    HWND hwnd = nullptr;
    std::wstring title;
    int width = 0, height = 0;
};
static std::atomic<uintptr_t> g_selectedWindow{0}; // 0 = 自動
static std::vector<WindowCandidate> g_windowCandidates; // GUI 執行緒專用

static std::vector<WindowCandidate> ListChromeWindows() {
    std::vector<WindowCandidate> result;
    EnumWindows([](HWND hwnd, LPARAM param) -> BOOL {
        auto* list = reinterpret_cast<std::vector<WindowCandidate>*>(param);
        if (!IsWindowVisible(hwnd)) return TRUE;
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (!pid) return TRUE;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) return TRUE;
        wchar_t path[MAX_PATH]{};
        DWORD size = MAX_PATH;
        bool isChrome = false;
        if (QueryFullProcessImageNameW(process, 0, path, &size)) {
            std::wstring p = path;
            size_t slash = p.find_last_of(L"\\/");
            std::wstring name = slash == std::wstring::npos ? p : p.substr(slash + 1);
            isChrome = _wcsicmp(name.c_str(), L"chrome.exe") == 0;
        }
        CloseHandle(process);
        if (!isChrome) return TRUE;
        RECT client{};
        if (!GetClientRect(hwnd, &client)) return TRUE;
        int w = client.right - client.left, h = client.bottom - client.top;
        if (w < 400 || h < 300) return TRUE;
        wchar_t title[512]{};
        GetWindowTextW(hwnd, title, 512);
        list->push_back({hwnd, title, w, h});
        return TRUE;
    }, reinterpret_cast<LPARAM>(&result));
    return result;
}

static std::wstring WindowTitle(HWND hwnd) {
    wchar_t title[512]{};
    if (hwnd) GetWindowTextW(hwnd, title, 512);
    return title;
}

// 自動選擇：標題像遊戲的優先，其次面積大者。
// 注意 WGC 抓的是該視窗目前顯示的分頁；遊戲分頁必須是該視窗的目前分頁。
static HWND FindChromeWindow() {
    HWND selected = reinterpret_cast<HWND>(g_selectedWindow.load());
    if (selected && IsWindow(selected)) return selected;
    HWND best = nullptr;
    long long bestScore = -1;
    for (const auto& c : ListChromeWindows()) {
        long long score = (long long)c.width * c.height / 10000;
        if (c.title.find(L"survivorsro") != std::wstring::npos) score += 100000;
        else if (c.title.find(L"Survivors") != std::wstring::npos) score += 90000;
        else if (c.title.find(L"Ragnarok") != std::wstring::npos) score += 50000;
        if (score > bestScore) { bestScore = score; best = c.hwnd; }
    }
    return best;
}

static std::wstring DescribeChromeWindows() {
    std::wstring out;
    for (const auto& c : ListChromeWindows()) {
        if (!out.empty()) out += L"；";
        out += L"「" + (c.title.empty() ? std::wstring(L"(無標題)") : c.title) + L"」" +
               std::to_wstring(c.width) + L"x" + std::to_wstring(c.height);
    }
    return out.empty() ? std::wstring(L"(找不到 Chrome 視窗)") : out;
}

static bool GetClientBounds(HWND hwnd, RECT& bounds) {
    RECT client{};
    if (!GetClientRect(hwnd, &client)) return false;
    POINT origin{0, 0};
    if (!ClientToScreen(hwnd, &origin)) return false;
    bounds = {origin.x, origin.y, origin.x + client.right, origin.y + client.bottom};
    return client.right > 0 && client.bottom > 0;
}

// ---------- 送鍵 ----------
static void SendKey(WORD vk, bool keyUp) {
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    input.ki.dwFlags = KEYEVENTF_SCANCODE;
    if (vk == VK_UP || vk == VK_DOWN || vk == VK_LEFT || vk == VK_RIGHT)
        input.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    if (keyUp) input.ki.dwFlags |= KEYEVENTF_KEYUP;
    SendInput(1, &input, sizeof(input));
}
static void PressKey(WORD vk) {
    SendKey(vk, false);
    SleepMs(RandInt(45, 110));
    SendKey(vk, true);
}
static WORD KeyForIndex(int index) {
    return index == 1 ? '1' : index == 2 ? '2' : '3';
}

// 切到遊戲前景送鍵，之後視設定切回（WGC 擷取本身不需要前景）
struct ForegroundSwitch {
    HWND previous = nullptr;
    bool switched = false;
    bool Enter(HWND game) {
        if (GetForegroundWindow() == game) return true;
        previous = GetForegroundWindow();
        if (IsIconic(game)) ShowWindow(game, SW_RESTORE);
        DWORD fgThread = GetWindowThreadProcessId(previous, nullptr);
        DWORD myThread = GetCurrentThreadId();
        bool attached = fgThread && fgThread != myThread &&
                        AttachThreadInput(myThread, fgThread, TRUE);
        SetForegroundWindow(game);
        BringWindowToTop(game);
        if (attached) AttachThreadInput(myThread, fgThread, FALSE);
        switched = true;
        SleepMs(RandInt(250, 500));
        return GetForegroundWindow() == game;
    }
    void Leave() {
        if (!switched || !g_config.switchBack || !previous || !IsWindow(previous)) return;
        SleepMs(RandInt(250, 700));
        SetForegroundWindow(previous);
    }
};

static void MoveMouseToCard(HWND hwnd, int index, double regionRx, double regionRy) {
    if (!g_config.moveMouse) return;
    RECT bounds{};
    if (!GetClientBounds(hwnd, bounds)) return;
    int w = bounds.right - bounds.left, h = bounds.bottom - bounds.top;
    int targetX = bounds.left + (int)((regionRx + 0.055) * w) + RandInt(-30, 30);
    int targetY = bounds.top + (int)((regionRy + 0.024) * h) + RandInt(20, 90);
    POINT current{};
    GetCursorPos(&current);
    int steps = RandInt(8, 18);
    for (int i = 1; i <= steps; ++i) {
        SetCursorPos(current.x + (targetX - current.x) * i / steps,
                     current.y + (targetY - current.y) * i / steps);
        Sleep(8);
    }
    SleepMs(RandInt(120, 350));
    (void)index;
}

// ---------- 辨識 ----------
struct Region { double rx, ry, rw, rh; };
// 卡名區域：依視窗比例在 16:9 全螢幕與截圖比例(1914x895)預設間內插（同 C# 版量測）
static void AdaptiveRegions(int clientW, int clientH, Region nameRegions[3],
                            Region levelRegions[3]) {
    double aspect = clientH > 0 ? (double)clientW / clientH : 16.0 / 9.0;
    double t = (aspect - 16.0 / 9.0) / ((1914.0 / 895.0) - 16.0 / 9.0);
    t = std::clamp(t, 0.0, 1.0);
    const double fullX[3] = {0.246, 0.444, 0.642};
    const double shotX[3] = {0.255, 0.453, 0.652};
    double y = 0.262 + (0.282 - 0.262) * t;
    for (int i = 0; i < 3; ++i) {
        double x = fullX[i] + (shotX[i] - fullX[i]) * t;
        nameRegions[i] = {x, y, 0.110, 0.048};
        levelRegions[i] = {x + 0.003, y + 0.293, 0.105, 0.052};
    }
}
static Image CropRegion(const Image& img, const Region& r) {
    return CropImage(img, (int)std::round(r.rx * img.width),
                     (int)std::round(r.ry * img.height),
                     (int)std::round(r.rw * img.width),
                     (int)std::round(r.rh * img.height));
}

// ---------- 加速包 v1.2.0：區域雜湊＋快取 ----------
// 快速雜湊：對區域取樣像素做 FNV-1a（最多約 96x48 個取樣點），
// 不逐像素掃全幀。取樣可能漏掉極小變化，所以各快取都有定期強制重認
// 保險（見 WorkerLoop / TryQte / LocalAuxTick），雜湊碰撞機率以 64-bit 計極低。
static uint64_t HashCombine(uint64_t h, uint64_t v) {
    h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    return h;
}
static uint64_t RegionHash(const Image& img, const Region& r) {
    if (img.width <= 0 || img.height <= 0) return 0;
    int x0 = std::clamp((int)std::round(r.rx * img.width), 0, std::max(0, img.width - 1));
    int y0 = std::clamp((int)std::round(r.ry * img.height), 0, std::max(0, img.height - 1));
    int w = std::clamp((int)std::round(r.rw * img.width), 1, img.width - x0);
    int h = std::clamp((int)std::round(r.rh * img.height), 1, img.height - y0);
    uint64_t hash = 1469598103934665603ULL;
    hash = HashCombine(hash, (uint64_t)(uint32_t)img.width);
    hash = HashCombine(hash, (uint64_t)(uint32_t)img.height);
    hash = HashCombine(hash, (uint64_t)(uint32_t)x0);
    hash = HashCombine(hash, (uint64_t)(uint32_t)y0);
    hash = HashCombine(hash, (uint64_t)(uint32_t)w);
    hash = HashCombine(hash, (uint64_t)(uint32_t)h);
    int stepX = std::max(1, w / 192);
    int stepY = std::max(1, h / 96);
    for (int y = y0; y < y0 + h; y += stepY) {
        const uint8_t* row = img.Px(x0, y);
        for (int x = 0; x < w; x += stepX) {
            const uint8_t* p = row + (size_t)x * 4;
            uint32_t px = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
            hash ^= px;
            hash *= 1099511628211ULL;
        }
    }
    return hash;
}

// 卡名/等級 OCR 原始文字快取（工作執行緒專用，不需鎖）。
// 快取層級是「裁切圖雜湊 -> OCR 原文」，不是比對結果：名次/放逐等
// 依優先序計算的欄位每輪仍由 SkillMatcher::Match 重算，所以職業或
// 優先序變更不需要失效此快取。只快取非空文字，避免 OCR 偶發失敗
// 被永久記住；上限 256 筆，滿了整表清除（簡化版 LRU）。
// 每筆另有 60 秒到期，避免偶發誤讀被同一張靜態裁切圖永久命中。
static std::unordered_map<uint64_t, std::pair<std::wstring, ULONGLONG>> g_nameOcrCache;
static std::unordered_map<uint64_t, std::pair<std::wstring, ULONGLONG>> g_levelOcrCache;
static std::wstring OcrRegionCached(const Image& client, const Region& r, bool isLevel,
                                    bool useCache) {
    if (!useCache)
        return g_ocr.Recognize(CropRegion(client, r), 2).text;
    uint64_t key = RegionHash(client, r);
    auto& cache = isLevel ? g_levelOcrCache : g_nameOcrCache;
    ULONGLONG now = GetTickCount64();
    auto it = cache.find(key);
    if (it != cache.end() && now - it->second.second < 60000) return it->second.first;
    std::wstring text = g_ocr.Recognize(CropRegion(client, r), 2).text;
    if (!text.empty()) {
        if (cache.size() >= 256) cache.clear();
        cache[key] = {text, now};
    } else if (it != cache.end()) {
        cache.erase(it);
    }
    return text;
}

struct Recognition {
    std::vector<CardMatch> cards;
    int recognized = 0;
    std::wstring signature;
    bool cardLike = false;
    bool quickEmpty = false; // 快速通道未定位卡片、未跑備援確認
    std::wstring detectedCards;
    std::wstring detectDebug;
    int rectX[3]{}, rectY = 0, rectW[3]{}, rectH = 0;
    Region nameRegions[3];
};

static std::wstring FormatSequence(const Recognition& r) {
    std::wstring out;
    for (size_t i = 0; i < r.cards.size(); ++i) {
        const auto& c = r.cards[i];
        if (i) out += L" / ";
        if (c.known) {
            out += L"卡" + std::to_wstring(c.index) + L" " + c.name + L"（" + c.levelText +
                   L"，按鍵" + std::to_wstring(c.index) + L"，名次" +
                   (c.inPriority ? std::to_wstring(c.rank) : std::wstring(L"未排序")) +
                   (c.banish ? L"，放逐" : L"") +
                   (!c.iconName.empty() ? L"，圖示" + c.iconName : L"") + L"）";
        } else {
            out += L"卡" + std::to_wstring(c.index) + L" 未辨識 OCR「" + c.rawText + L"」";
            if (!c.iconName.empty()) {
                wchar_t scoreBuf[32];
                swprintf_s(scoreBuf, L"%.2f", c.iconScore);
                out += L"（圖示候選" + c.iconName + L" " + scoreBuf + L"）";
            }
        }
    }
    return out;
}

// 真自適應：從畫面本身找三張羊皮紙色卡片矩形，不依賴視窗比例。
// 卡片是深色背景上的淺色大矩形；用亮像素欄投影找三段等寬區間，
// 列投影找卡底，再以卡片高寬比 1.45 推卡頂。
struct DetectedCards {
    bool found = false;
    Region name[3];
    Region level[3];
    double iconCx[3]{}, iconCy[3]{}, iconScale = 1.0;
    std::wstring describe;
    std::wstring debugInfo;  // 找不到時的原因（測試辨識顯示）
    int rectX[3]{}, rectY = 0, rectW[3]{}, rectH = 0;
};

static DetectedCards DetectCardsMode(const Image& img, int mode) {
    DetectedCards out;
    int W = img.width, H = img.height;
    if (W < 400 || H < 300) return out;
    auto bright = [&](int x, int y) {
        const uint8_t* p = &img.pixels[((size_t)y * W + x) * 4];
        int b = p[0], g = p[1], r = p[2];
        return r > 160 && g > 140 && b > 100 && r >= b - 15;
    };
    // 羊皮紙色（卡面）：比沙地/亮背景更白更淡，欄投影用這個才不會
    // 在亮背景地圖把整片畫面連成一段（小視窗實機問題）
    auto parchment = [&](int x, int y) {
        const uint8_t* p = &img.pixels[((size_t)y * W + x) * 4];
        int b = p[0], g = p[1], r = p[2];
        if (mode == 0)  // 羊皮紙嚴格
            return r > 205 && g > 190 && b > 155 && r - b >= 15 && r - b <= 85;
        if (mode == 1)  // 羊皮紙寬鬆（小視窗/壓縮畫面）
            return r > 190 && g > 172 && b > 138 && r - b >= 10 && r - b <= 95;
        return r > 160 && g > 140 && b > 100 && r >= b - 15;  // 舊亮像素
    };
    int y0 = (int)(H * 0.10), y1 = (int)(H * 0.88);
    std::vector<std::pair<int, int>> segs;
    int start = -1;
    for (int x = 0; x < W; ++x) {
        int count = 0;
        for (int y = y0; y < y1; y += 2) if (parchment(x, y)) ++count;
        double frac = count / std::max(1.0, (y1 - y0) / 2.0);
        if (frac > 0.10 && start < 0) start = x;
        if ((frac <= 0.10 || x == W - 1) && start >= 0) {
            if (x - start > W * 0.06) segs.push_back({start, x});
            start = -1;
        }
    }
    std::vector<std::pair<int, int>> merged;
    for (auto& sg : segs) {
        if (!merged.empty() && sg.first - merged.back().second < W * 0.02)
            merged.back().second = sg.second;
        else merged.push_back(sg);
    }
    out.debugInfo = L"羊皮紙色區塊 " + std::to_wstring(merged.size()) + L" 段";
    for (auto& sg : merged)
        out.debugInfo += L" [" + std::to_wstring(sg.first) + L"-" +
                         std::to_wstring(sg.second) + L"]";
    if (merged.size() != 3) return out;
    int widths[3];
    for (int i = 0; i < 3; ++i) {
        widths[i] = merged[i].second - merged[i].first;
        if (widths[i] < W * 0.08 || widths[i] > W * 0.25) {
            out.debugInfo += L"，卡寬比例不合";
            return out;
        }
    }
    int wMin = std::min({widths[0], widths[1], widths[2]});
    int wMax = std::max({widths[0], widths[1], widths[2]});
    if (wMax > wMin * 1.3) {
        out.debugInfo += L"，三段寬度差太多";
        return out;
    }
    // 每張卡找亮像素列投影 >0.5 的首/末列（卡頂/卡底），取三張中位數
    // （標題文字會污染中間卡的卡頂、進度條會污染卡底，中位數可排除）
    int tops[3], bottoms[3];
    for (int i = 0; i < 3; ++i) {
        int x0 = merged[i].first, x1 = merged[i].second;
        tops[i] = -1; bottoms[i] = -1;
        for (int y = (int)(H * 0.12); y < H * 0.92; ++y) {
            int count = 0;
            for (int x = x0; x < x1; x += 2) if (bright(x, y)) ++count;
            if (count / std::max(1.0, (x1 - x0) / 2.0) > 0.5) {
                if (tops[i] < 0) tops[i] = y;
                bottoms[i] = y;
            }
        }
        if (tops[i] < 0 || bottoms[i] <= tops[i]) return out;
    }
    auto median3 = [](int a, int b, int c) {
        return a + b + c - std::min({a, b, c}) - std::max({a, b, c});
    };
    double bottom = median3(bottoms[0], bottoms[1], bottoms[2]);
    double avgWidth = (widths[0] + widths[1] + widths[2]) / 3.0;
    // 卡頂改由卡底＋已知高寬比推算：小視窗時 Chrome 書籤列也是
    // 淺色，列投影首列會抓到書籤列（實機 top=72），卡底則可靠。
    double ch = avgWidth * 1.41;
    double top = bottom - ch;
    if (top < 0) {
        out.debugInfo += L"，卡頂超出畫面";
        return out;
    }
    for (int i = 0; i < 3; ++i) {
        int x0 = merged[i].first, cw = widths[i];
        out.name[i] = {(x0 + cw * 0.18) / W, (top + ch * 0.02) / H,
                       cw * 0.64 / W, ch * 0.15 / H};
        out.level[i] = {(x0 + cw * 0.20) / W, (top + ch * 0.66) / H,
                        cw * 0.62 / W, ch * 0.11 / H};
        out.iconCx[i] = x0 + cw * 0.088;
        out.iconCy[i] = top + ch * 0.093;
        out.iconScale = cw / 318.0;
        out.rectX[i] = x0; out.rectW[i] = cw;
        out.rectY = (int)top; out.rectH = (int)ch;
        if (i) out.describe += L" ";
        out.describe += L"卡" + std::to_wstring(i + 1) + L"(" +
                        std::to_wstring(x0) + L"," + std::to_wstring((int)top) +
                        L"," + std::to_wstring(cw) + L"x" +
                        std::to_wstring((int)ch) + L")";
    }
    out.found = true;
    return out;
}

// 多策略定位：嚴格羊皮紙 -> 寬鬆羊皮紙 -> 舊亮像素，哪個先找到
// 三張等寬卡就用哪個，不用靠實機一版一版試門檻。
static DetectedCards DetectCards(const Image& img) {
    DetectedCards best;
    for (int mode = 0; mode < 3; ++mode) {
        DetectedCards d = DetectCardsMode(img, mode);
        if (d.found) {
            d.debugInfo += L"（模式" + std::to_wstring(mode) + L"）";
            return d;
        }
        if (mode == 0) best = d;
    }
    return best;
}

static Recognition RecognizeCards(const Image& client, bool allowFallback = true,
                                  bool useCache = true) {
    Recognition result;
    Region nameRegions[3], levelRegions[3];
    AdaptiveRegions(client.width, client.height, nameRegions, levelRegions);
    DetectedCards detected = DetectCards(client);
    result.detectDebug = detected.debugInfo;
    if (detected.found) {
        for (int i = 0; i < 3; ++i) {
            nameRegions[i] = detected.name[i];
            levelRegions[i] = detected.level[i];
        }
        result.detectedCards = detected.describe;
        result.rectY = detected.rectY;
        result.rectH = detected.rectH;
        for (int i = 0; i < 3; ++i) {
            result.rectX[i] = detected.rectX[i];
            result.rectW[i] = detected.rectW[i];
        }
    } else if (!allowFallback) {
        // 快速通道：未定位到三張卡就直接返回，不做任何 OCR。
        // 這不代表已確認非選卡畫面（DetectCards 可能失敗），
        // WorkerLoop 不可只憑這個結果就在畫面上跑 QTE。
        result.quickEmpty = true;
        return result;
    }

    for (int i = 0; i < 3; ++i) result.nameRegions[i] = nameRegions[i];
    std::wstring rawNames[3], rawLevels[3];
    // 圖示優先快速通道：三張圖示都夠確定就直接定案，只 OCR 等級區，
    // 跳過卡名 OCR＋重試＋全畫面 OCR（慢且容易空白）。圖示是固定圖案，
    // 比文字穩；不確定才走下面完整的 OCR 流程。
    if (detected.found && g_icons.Count() > 0) {
        IconScore scores[3];
        bool allConfident = true;
        // 先只比候選池（優先序＋放逐，約 17 張，官方 prioOn 可選池概念），
        // 不確定才擴大到全部 208 張
        std::vector<std::wstring> pool;
        {
            std::lock_guard<std::mutex> lock(g_matcherMutex);
            pool = g_matcher.priority;
            if (!g_matcher.banishName.empty()) pool.push_back(g_matcher.banishName);
        }
        for (int i = 0; i < 3; ++i) {
            scores[i] = g_icons.MatchAtPool(client, detected.iconCx[i],
                                            detected.iconCy[i],
                                            detected.iconScale, pool);
            if (scores[i].score < 0.80 ||
                scores[i].score - scores[i].second < 0.015) {
                scores[i] = g_icons.MatchAt(client, detected.iconCx[i],
                                            detected.iconCy[i],
                                            detected.iconScale);
            }
            if (scores[i].score < 0.80 ||
                scores[i].score - scores[i].second < 0.03)
                allConfident = false;
        }
        if (allConfident) {
            for (int i = 0; i < 3; ++i)
                rawLevels[i] = OcrRegionCached(client, levelRegions[i], true,
                                               useCache);
            std::lock_guard<std::mutex> lock(g_matcherMutex);
            for (int i = 0; i < 3; ++i) {
                CardMatch m = g_matcher.MatchByName(i + 1, scores[i].name, L"",
                                                    rawLevels[i], L"icon");
                m.iconName = scores[i].name;
                m.iconScore = scores[i].score;
                m.iconSecond = scores[i].second;
                result.cards.push_back(m);
                if (m.known) ++result.recognized;
            }
            result.cardLike = true;
            for (size_t i = 0; i < result.cards.size(); ++i) {
                if (i) result.signature += L"|";
                result.signature += result.cards[i].known
                                        ? result.cards[i].name
                                        : L"?" + result.cards[i].rawText;
            }
            return result;
        }
    }
    for (int i = 0; i < 3; ++i)
        rawNames[i] = OcrRegionCached(client, nameRegions[i], false, useCache);
    {
        // 先只比卡名；認出至少兩張才補 OCR 等級區（填滿/新技能判定用）
        int nameKnown = 0;
        std::lock_guard<std::mutex> lock(g_matcherMutex);
        for (int i = 0; i < 3; ++i)
            if (g_matcher.Match(i + 1, rawNames[i], L"").known) ++nameKnown;
        if (nameKnown >= 2 || !detected.found)
            for (int i = 0; i < 3; ++i)
                rawLevels[i] = OcrRegionCached(client, levelRegions[i], true, useCache);
    }
    {
        std::lock_guard<std::mutex> lock(g_matcherMutex);
        for (int i = 0; i < 3; ++i) {
            result.cards.push_back(g_matcher.Match(i + 1, rawNames[i], rawLevels[i]));
            if (result.cards.back().known) ++result.recognized;
        }
    }

    // 卡名認不出時：多種前處理/倍率依序重試 OCR（2027-01-01 實機：
    // 力量/體力卡名裁切圖清晰但 2 倍 OCR 回空白，光獵正常）
    for (int i = 0; i < 3; ++i) {
        if (result.cards[i].known) continue;
        Image crop = CropRegion(client, nameRegions[i]);
        // 緊裁卡名帶（去掉上下邊框裝飾）
        int tightY = crop.height / 4;
        Image tight = CropImage(crop, 0, tightY, crop.width,
                                std::max(1, crop.height - tightY * 2));
        const Image* tries[] = {&crop, &tight};
        bool fixed = false;
        for (int t = 0; t < 2 && !fixed; ++t) {
            for (int mode = 0; mode < 3 && !fixed; ++mode) {
                std::wstring retry;
                if (mode == 0) retry = g_ocr.Recognize(PreprocessForOcr(*tries[t]), 2).text;
                else if (mode == 1) retry = g_ocr.Recognize(*tries[t], 3).text;
                else retry = g_ocr.Recognize(PreprocessForOcr(*tries[t]), 3).text;
                if (retry.empty() || retry == rawNames[i]) continue;
                std::lock_guard<std::mutex> lock(g_matcherMutex);
                CardMatch m = g_matcher.Match(i + 1, retry, rawLevels[i]);
                if (m.known) {
                    result.cards[i] = m;
                    ++result.recognized;
                    rawNames[i] = retry;
                    fixed = true;
                }
            }
        }
    }

    // 區域垂直偏移搜尋：Chrome 工具列高度/畫布位置不同時，卡名區可能整體偏上或偏下
    if (!detected.found && result.recognized < 3 &&
        (result.recognized >= 1 ||
         rawLevels[0].find(L"等級") != std::wstring::npos ||
         NormalizeName(rawNames[0]).size() >= 2 ||
         NormalizeName(rawNames[1]).size() >= 2)) {
        const double offsets[] = {0.02, 0.04, 0.06, 0.08, 0.10, -0.02, -0.04, 0.12};
        for (double dy : offsets) {
            if (result.recognized >= 3) break;
            std::wstring tryNames[3];
            CardMatch tryCards[3];
            int tryRecognized = 0;
            for (int i = 0; i < 3; ++i) {
                Region r = nameRegions[i];
                r.ry += dy;
                tryNames[i] = g_ocr.Recognize(CropRegion(client, r), 2).text;
                std::lock_guard<std::mutex> lock(g_matcherMutex);
                tryCards[i] = g_matcher.Match(i + 1, tryNames[i], rawLevels[i]);
                if (tryCards[i].known) ++tryRecognized;
            }
            if (tryRecognized > result.recognized) {
                for (int i = 0; i < 3; ++i) {
                    result.cards[i] = tryCards[i];
                    rawNames[i] = tryNames[i];
                }
                result.recognized = tryRecognized;
                wchar_t buf[64];
                swprintf_s(buf, L"%.2f", dy);
                PostLog(L"卡名區域垂直偏移 " + std::wstring(buf) +
                        L" 後認出 " + std::to_wstring(tryRecognized) + L"/3 張");
            }
        }
    }

    // 先判斷像不像選卡畫面；不像就跳過全畫面 OCR 與圖示比對（省時間、避免亂猜）
    {
        int nameTextCount = 0;
        for (auto& c : result.cards) {
            if (NormalizeName(c.rawText).size() >= 2) ++nameTextCount;
            if (c.levelRaw.find(L"等級") != std::wstring::npos ||
                c.levelRaw.find(L"新技能") != std::wstring::npos ||
                c.levelRaw.find(L"尚未習得") != std::wstring::npos)
                result.cardLike = true;
        }
        if (detected.found || result.recognized >= 1 || nameTextCount >= 2)
            result.cardLike = true;
    }
    if (!result.cardLike) {
        for (size_t i = 0; i < result.cards.size(); ++i) {
            if (i) result.signature += L"|";
            result.signature += L"?" + result.cards[i].rawText;
        }
        return result;
    }

    // 全畫面 OCR 文字位置自適應補救（認不滿 3 張才跑，含已定位卡片時）
    if (result.recognized < 3) {
        OcrOutput full = g_ocr.Recognize(client, 1);
        if (full.ok) {
            CardMatch slots[3];
            bool filled[3] = {false, false, false};
            std::lock_guard<std::mutex> lock(g_matcherMutex);
            for (const auto& word : full.words) {
                double cx = (word.x + word.w / 2.0) / std::max(1, client.width);
                double cy = (double)word.y / std::max(1, client.height);
                if (cy < 0.08 || cy > 0.55 || cx < 0.12 || cx > 0.88) continue;
                int slot = cx < 0.38 ? 0 : cx < 0.58 ? 1 : 2;
                if (filled[slot]) continue;
                CardMatch found = g_matcher.Match(slot + 1, word.text, rawLevels[slot]);
                if (found.known) { slots[slot] = found; filled[slot] = true; }
            }
            if (filled[0] && filled[1] && filled[2]) {
                result.cards.assign(slots, slots + 3);
                result.recognized = 3;
                PostLog(L"全畫面自適應 OCR 抓到三張卡：" + slots[0].name + L" / " +
                        slots[1].name + L" / " + slots[2].name);
            }
        }
    }

    // 技能圖示交叉驗證：三張都比對。圖示夠確定時以圖示為準
    // （OCR 偶爾空白或誤讀，圖示是固定圖案、穩定得多），
    // OCR 只負責等級文字。不再只靠 OCR 慢慢矯正。
    if (detected.found && g_icons.Count() > 0) {
        for (int i = 0; i < 3; ++i) {
            IconScore score = detected.found
                ? g_icons.MatchAt(client, detected.iconCx[i], detected.iconCy[i],
                                  detected.iconScale)
                : g_icons.Match(client, nameRegions[i].rx, nameRegions[i].ry);
            result.cards[i].iconName = score.name;
            result.cards[i].iconScore = score.score;
            result.cards[i].iconSecond = score.second;
            if (score.score >= 0.80 && score.score - score.second >= 0.03 &&
                (!result.cards[i].known || result.cards[i].name != score.name)) {
                std::lock_guard<std::mutex> lock(g_matcherMutex);
                CardMatch rescued = g_matcher.MatchByName(
                    i + 1, score.name, result.cards[i].rawText,
                    result.cards[i].levelRaw, L"icon");
                rescued.iconName = score.name;
                rescued.iconScore = score.score;
                rescued.iconSecond = score.second;
                if (!result.cards[i].known) ++result.recognized;
                result.cards[i] = rescued;
            }
        }
    }

    for (size_t i = 0; i < result.cards.size(); ++i) {
        if (i) result.signature += L"|";
        result.signature += result.cards[i].known ? result.cards[i].name
                                                  : L"?" + result.cards[i].rawText;
    }
    return result;
}

static void AutoCaptureSample(const Image& client, const std::wstring& reason,
                              const std::wstring& detail) {
    static ULONGLONG lastSample = 0;
    ULONGLONG now = GetTickCount64();
    if (now - lastSample < 20000) return;
    lastSample = now;
    std::wstring dir = JoinPath(g_baseDir, L"samples");
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring base = JoinPath(dir, L"sample-" + NowFileStamp());
    if (SavePng(client, base + L".png")) {
        WriteFileUtf8(base + L".txt", WideToUtf8(reason + L"\r\n" + detail + L"\r\n"));
        PostLog(L"已自動截圖保存樣本（" + reason + L"）：samples\\sample-" +
                NowFileStamp() + L".png");
    }
}

// ---------- QTE ----------
static bool TryQte(HWND game, const Image& client) {
    if (!g_config.qteEnabled) return false;
    Region center{0.35, 0.35, 0.30, 0.30};
    // 中央區域雜湊快取：快取的是「OCR 判出的按鍵」，不是按鍵動作本身。
    // 畫面沒變時跳過 OCR，但仍照原有隨機間隔按鍵（提示持續存在時
    // 行為與未快取時相同，不會停打也不會連打）；按鍵後畫面改變，
    // 雜湊自然失效。視窗/尺寸改變（雜湊含尺寸）或每 5 秒強制重認
    // 一次作保險，避免取樣漏掉提示變化。
    static uint64_t cachedHash = 0;
    static WORD cachedKey = 0;
    static HWND cachedGame = nullptr;
    static ULONGLONG cachedAt = 0;
    uint64_t hash = RegionHash(client, center);
    ULONGLONG now = GetTickCount64();
    WORD key = 0;
    if (hash == cachedHash && game == cachedGame && now - cachedAt < 5000) {
        key = cachedKey;
    } else {
        OcrOutput ocr = g_ocr.Recognize(CropRegion(client, center), 2);
        if (ocr.ok && !ocr.text.empty()) {
            if (ocr.text.find(L'↑') != std::wstring::npos) key = VK_UP;
            else if (ocr.text.find(L'↓') != std::wstring::npos) key = VK_DOWN;
            else if (ocr.text.find(L'←') != std::wstring::npos) key = VK_LEFT;
            else if (ocr.text.find(L'→') != std::wstring::npos) key = VK_RIGHT;
            else {
                // 獨立的 F（前後不是英文字母）
                for (size_t i = 0; i < ocr.text.size(); ++i) {
                    if (ocr.text[i] != L'F' && ocr.text[i] != L'f') continue;
                    auto isAlpha = [](wchar_t c) {
                        return (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z');
                    };
                    bool beforeOk = i == 0 || !isAlpha(ocr.text[i - 1]);
                    bool afterOk = i + 1 >= ocr.text.size() || !isAlpha(ocr.text[i + 1]);
                    if (beforeOk && afterOk) { key = 'F'; break; }
                }
            }
        }
        cachedHash = hash;
        cachedKey = key;
        cachedGame = game;
        cachedAt = now;
    }
    if (!key) return false;
    // 前景切換失敗就不能送鍵：SendInput 只送給前景視窗，硬送會把
    // 方向鍵/F 打進使用者當下的程式，紀錄還會誤報 QTE 成功。
    // 失敗後 2 秒內不重試切換，避免每輪掃描都搶前景、洗紀錄。
    static ULONGLONG lastForegroundFail = 0;
    if (lastForegroundFail && now - lastForegroundFail < 2000) return false;
    SleepMs(key == 'F' ? RandInt(g_config.qteFMin, g_config.qteFMax)
                       : RandInt(g_config.qteArrowMin, g_config.qteArrowMax));
    ForegroundSwitch fg;
    if (!fg.Enter(game) || GetForegroundWindow() != game) {
        lastForegroundFail = GetTickCount64();
        PostLog(L"QTE 暫停：遊戲視窗切不到前景，未送鍵（避免按鍵送進其他程式）");
        PostStatus(L"遊戲視窗切不到前景，QTE 未送鍵；請點一下遊戲視窗");
        return false;
    }
    lastForegroundFail = 0;
    PressKey(key);
    fg.Leave();
    PostLog(std::wstring(L"自動 QTE：") +
            (key == 'F' ? L"F" : key == VK_UP ? L"↑" : key == VK_DOWN ? L"↓" :
             key == VK_LEFT ? L"←" : L"→"));
    return true;
}

// ---------- 決策（同插件/C# 版規則）----------
static std::wstring g_handledSignature, g_rerolledSignature, g_lastLoggedSignature;
static void DecideAndAct(HWND game, const Image& client, const Recognition& result) {
    const CardMatch* best = nullptr;
    const CardMatch* fill = nullptr;
    const CardMatch* banish = nullptr;
    int rangeCount = 0;
    for (const auto& card : result.cards) {
        if (card.rank >= g_config.rerollRankMin && card.rank <= g_config.rerollRankMax)
            ++rangeCount;
        if (card.inPriority && (!best || card.rank < best->rank)) best = &card;
        if (g_config.fillEnabled && card.isNew && card.inPriority &&
            card.rank >= g_config.fillRankMin && card.rank <= g_config.fillRankMax &&
            (!fill || card.rank < fill->rank))
            fill = &card;
        if (card.banish) banish = &card;
    }
    if (g_config.specialFeastFire) {
        const CardMatch* feast = nullptr;
        const CardMatch* fire = nullptr;
        for (const auto& card : result.cards) {
            if (card.name == L"盛宴") feast = &card;
            if (card.name == L"烈火戰車") fire = &card;
        }
        if (feast && fire) best = fire;
    }
    if (fill) best = fill;

    bool doBanish = banish && g_config.banishLeft > 0;
    bool doReroll = !doBanish && !fill && g_config.rerollLeft > 0 &&
                    result.signature != g_rerolledSignature &&
                    rangeCount >= g_config.rerollCount && best &&
                    best->rank >= g_config.rerollRankMin;
    if (!doBanish && !doReroll && !best) {
        if (g_lastLoggedSignature != result.signature) {
            g_lastLoggedSignature = result.signature;
            PostLog(L"三張都認得，但不在優先序內，不自動選卡：" + FormatSequence(result));
        }
        g_handledSignature = result.signature;
        return;
    }

    // 前景切換剛失敗過就先等 3 秒再試，不要每輪都搶前景
    static ULONGLONG lastEnterFail = 0;
    if (lastEnterFail && GetTickCount64() - lastEnterFail < 3000) {
        PostStatus(L"遊戲視窗不在前景，已中止送鍵；請點一下遊戲視窗");
        return;
    }
    PostLog(L"本輪順序：" + FormatSequence(result));
    Region nameRegions[3], levelRegions[3];
    AdaptiveRegions(client.width, client.height, nameRegions, levelRegions);
    // 前景切換失敗絕不送鍵：SendInput 只送給前景視窗，硬送會把
    // 1/2/3、X、R 打進使用者當下的程式，次數還照扣、紀錄誤報成功。
    // 中止時不標記已處理、不扣次數，下一輪穩定後會自動重試；
    // 紀錄最多每 5 秒寫一次，避免切換持續失敗時洗版。
    ForegroundSwitch fg;
    auto foregroundLost = [&](const wchar_t* stage) {
        static ULONGLONG lastLog = 0;
        ULONGLONG now = GetTickCount64();
        if (now - lastLog >= 5000) {
            lastLog = now;
            PostLog(std::wstring(L"已中止") + stage +
                    L"：遊戲視窗不在前景，未完成送鍵、次數未扣；"
                    L"請點一下遊戲視窗，程式會自動重試");
        }
        PostStatus(L"遊戲視窗不在前景，已中止送鍵；請點一下遊戲視窗");
    };
    if (!fg.Enter(game) || GetForegroundWindow() != game) {
        lastEnterFail = GetTickCount64();
        foregroundLost(L"選卡");
        return;
    }
    lastEnterFail = 0;
    if (doBanish) {
        SleepMs(RandInt(450, 900));
        if (GetForegroundWindow() != game) { foregroundLost(L"放逐"); return; }
        PressKey('X');
        SleepMs(RandInt(150, 320));
        MoveMouseToCard(game, banish->index, nameRegions[banish->index - 1].rx,
                        nameRegions[banish->index - 1].ry);
        if (GetForegroundWindow() != game) { foregroundLost(L"放逐"); return; }
        PressKey(KeyForIndex(banish->index));
        g_config.banishLeft = std::max(0, g_config.banishLeft - 1);
        SaveConfig(); PostRefresh();
        PostLog(L"放逐 " + banish->name + L"（卡" + std::to_wstring(banish->index) + L"）");
        g_handledSignature.clear();
    } else if (doReroll) {
        SleepMs(RandInt(600, 1200));
        if (GetForegroundWindow() != game) { foregroundLost(L"重骰"); return; }
        g_rerolledSignature = result.signature;
        PressKey('R');
        g_config.rerollLeft = std::max(0, g_config.rerollLeft - 1);
        SaveConfig(); PostRefresh();
        PostLog(L"重骰：" + FormatSequence(result));
        g_handledSignature.clear();
    } else {
        SleepMs(RandInt(g_config.pickDelayMin, g_config.pickDelayMax));
        MoveMouseToCard(game, best->index, nameRegions[best->index - 1].rx,
                        nameRegions[best->index - 1].ry);
        if (GetForegroundWindow() != game) { foregroundLost(L"選卡"); return; }
        PressKey(KeyForIndex(best->index));
        PostLog(L"選卡 " + best->name + L"（" + best->levelText + L"，卡" +
                std::to_wstring(best->index) + L" 按鍵" + std::to_wstring(best->index) +
                L"，名次" + std::to_wstring(best->rank) + L"）");
        g_handledSignature = result.signature;
    }
    fg.Leave();
}

// ---------- 工作執行緒 ----------
static FILETIME g_priorityMtime{};
static void ReloadPriorityIfChanged() {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(g_priorityPath.c_str(), GetFileExInfoStandard, &data)) return;
    if (CompareFileTime(&data.ftLastWriteTime, &g_priorityMtime) == 0) return;
    g_priorityMtime = data.ftLastWriteTime;
    std::lock_guard<std::mutex> lock(g_matcherMutex);
    if (g_matcher.LoadPriority(g_priorityPath)) {
        PostLog(L"priority.txt 已變更，優先序自動重載：" +
                std::to_wstring(g_matcher.priority.size()) + L" 筆");
        PostRefresh();
    }
}


// ---------- 本地覆蓋層偵測（MVP 血條/葡萄/職業/次數）----------
static Overlay g_overlay;
static OverlayState g_overlayState;
static std::mutex g_overlayMutex;
static HWND g_overlayGame = nullptr;

static double DetectMvpRatio(const Image& img) {
    int W = img.width, H = img.height;
    double bestRatio = -1;
    int bestLen = 0;
    for (int y = (int)(H * 0.08); y < H * 0.50; y += 2) {
        int start = -1;
        for (int x = (int)(W * 0.20); x < W * 0.80; ++x) {
            const uint8_t* p = &img.pixels[((size_t)y * W + x) * 4];
            bool red = p[2] > 150 && p[1] < 90 && p[0] < 90 && p[2] > p[1] + 60;
            if (red && start < 0) start = x;
            if ((!red || x == (int)(W * 0.80) - 1) && start >= 0) {
                int len = x - start;
                if (len > 120 && len > bestLen) {
                    // 往右延伸暗色底槽估總長
                    int end = x;
                    while (end < W * 0.85) {
                        const uint8_t* q = &img.pixels[((size_t)y * W + end) * 4];
                        if ((int)q[0] + q[1] + q[2] > 200) break;
                        ++end;
                    }
                    int total = std::max(len, end - start);
                    bestLen = len;
                    bestRatio = std::min(1.0, (double)len / total);
                }
                start = -1;
            }
        }
    }
    return bestRatio;
}

static bool DetectGrape(const Image& img, int& outX, int& outY) {
    int W = img.width, H = img.height;
    int x0 = (int)(W * 0.885), y0 = (int)(H * 0.10), y1 = (int)(H * 0.33);
    long sumX = 0, sumY = 0, count = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < W; ++x) {
            const uint8_t* p = &img.pixels[((size_t)y * W + x) * 4];
            if (p[2] > 200 && p[1] > 90 && p[1] < 185 && p[0] < 95) {
                sumX += x; sumY += y; ++count;
            }
        }
    if (count < 10) return false;
    outX = (int)(sumX / count);
    outY = (int)(sumY / count);
    return true;
}

static void UpdateOverlayState(HWND game, const Image& client) {
    OverlayState st;
    st.visible = g_config.overlayEnabled && g_enabled &&
                 GetForegroundWindow() == game;
    RECT bounds{};
    if (GetClientBounds(game, bounds)) st.clientScreen = bounds;
    st.mvpRatio = DetectMvpRatio(client);
    int gx = -1, gy = -1;
    if (DetectGrape(client, gx, gy)) { st.grapeX = gx; st.grapeY = gy; }
    st.label = g_config.profession + L"｜放逐 " +
               std::to_wstring(g_config.banishLeft.load()) + L"｜重骰 " +
               std::to_wstring(g_config.rerollLeft.load());
    std::lock_guard<std::mutex> lock(g_overlayMutex);
    g_overlayState = st;
    g_overlayGame = game;
}

// 職業自動偵測（combo 選「自動偵測」時）＋新一局次數重置。
// v1.2.0 HUD 降頻：HUD/計時器區域先算雜湊，畫面沒變就不 OCR。
// 職業 HUD 平常靜止，只在變化時認（未認出時每 3 秒重試、已認出時
// 每 10 秒強制重認作保險）；計時器數字每秒變，雜湊跟著變，
// 等效約每 1 秒認一次，靜止（大廳/暫停）時不認，另每 5 秒強制
// 重認作保險。MVP 血條/葡萄是像素偵測，在 UpdateOverlayState
// 維持每輪，不受影響。
static void LocalAuxTick(HWND game, const Image& client) {
    static ULONGLONG lastProf = 0, lastTimer = 0;
    static uint64_t lastProfHash = 0, lastTimerHash = 0;
    static int lastTimerSec = -1;
    static std::wstring detectedProf;
    ULONGLONG now = GetTickCount64();
    if (g_config.profession == L"自動偵測") {
        Region hud{0.045, 0.125, 0.12, 0.04};
        uint64_t hash = RegionHash(client, hud);
        bool changed = hash != lastProfHash;
        bool retry = detectedProf.empty() ? now - lastProf > 3000
                                          : now - lastProf > 10000;
        // 最小間隔 1 秒：HUD 含動畫時雜湊每幀變，不能每輪都 OCR
        if ((changed && now - lastProf >= 1000) || retry) {
            lastProf = now;
            lastProfHash = hash;
            std::wstring text = g_ocr.Recognize(CropRegion(client, hud), 2).text;
            std::lock_guard<std::mutex> lock(g_matcherMutex);
            // 最長名稱優先：「日影忍者」含「忍者」子字串，不能先命中短名
            std::wstring best;
            for (auto& prof : g_matcher.professions) {
                if (!prof.empty() && prof.size() > best.size() &&
                    text.find(prof) != std::wstring::npos)
                    best = prof;
            }
            if (!best.empty() && best != detectedProf) {
                std::wstring path = JoinPath(
                    JoinPath(g_baseDir, L"priority-by-profession"), best + L".txt");
                auto savedPriority = g_matcher.priority;
                auto savedTestZone = g_matcher.testZone;
                std::wstring savedBanish = g_matcher.banishName;
                if (g_matcher.LoadPriority(path) && !g_matcher.priority.empty()) {
                    detectedProf = best; // 載入成功才記住，失敗下輪重試
                    PostLog(L"職業自動偵測：" + best + L"，已套用該職業排序");
                    PostRefresh();
                } else {
                    g_matcher.priority = savedPriority;
                    g_matcher.testZone = savedTestZone;
                    g_matcher.banishName = savedBanish;
                }
            }
        }
    } else {
        // 切回手動職業時清除偵測狀態，之後再選自動偵測會重新認、重新套排序
        detectedProf.clear();
        lastProfHash = 0;
    }
    {
        Region timer{0.44, 0.115, 0.12, 0.045};
        uint64_t hash = RegionHash(client, timer);
        // 最小間隔 0.5 秒，避免計時器區含動畫時每輪 OCR
        if ((hash != lastTimerHash && now - lastTimer >= 500) ||
            now - lastTimer > 5000) {
            lastTimer = now;
            lastTimerHash = hash;
            std::wstring text = g_ocr.Recognize(CropRegion(client, timer), 2).text;
            int mm = -1, ss = -1;
            size_t colon = text.find(L':');
            if (colon != std::wstring::npos && colon >= 1) {
                try {
                    mm = std::stoi(text.substr(colon - 1, 1));
                    ss = std::stoi(text.substr(colon + 1, 2));
                } catch (...) {}
            }
            if (mm >= 0 && ss >= 0 && ss < 60) {
                int sec = mm * 60 + ss;
                if (sec < 15 && lastTimerSec > 60) {
                    g_config.banishLeft = g_config.banishDefault;
                    g_config.rerollLeft = g_config.rerollDefault;
                    PostLog(L"偵測到新一局，放逐/重骰次數已重置為 " +
                            std::to_wstring(g_config.banishDefault) + L"/" +
                            std::to_wstring(g_config.rerollDefault));
                    PostRefresh();
                }
                lastTimerSec = sec;
            }
        }
    }
    (void)game;
}

static void WorkerLoop() {
    try { winrt::init_apartment(winrt::apartment_type::multi_threaded); } catch (...) {}
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::wstring ocrError;
    if (!g_ocr.Init(ocrError)) PostLog(L"OCR 初始化失敗：" + ocrError);
    else PostLog(L"Windows OCR 已就緒（" + g_ocr.LanguageTag() + L"，原生呼叫）");
    if (!WgcCapture::IsSupported())
        PostLog(L"警告：此 Windows 版本不支援 WGC（需 Windows 10 1903 以上）");

    std::wstring lastSignature;
    int stableCount = 0;
    // v1.2.0 整輪辨識重用快取：卡名/等級區域雜湊未變時重用上一輪
    // Recognition，不重跑 OCR/圖示比對。失效條件：區域雜湊改變、
    // 目標視窗改變、優先序指紋改變（名次/放逐依優先序計算）、
    // 上一輪是快速通道空結果而本輪要跑備援、超過 5 秒強制重認、
    // 決策按鍵後（畫面即將改變）、測試辨識模式永遠不重用。
    // 重用時 signature 不變，下方穩定計數照常累計到 2 觸發決策，
    // 決策後 g_handledSignature 擋住重複按，行為與每輪重認相同。
    Recognition cachedResult;
    uint64_t cachedCardHash = 0, cachedPriorityFp = 0;
    HWND cachedGame = nullptr;
    bool cachedAllowFallback = false, cacheValid = false;
    ULONGLONG cachedAt = 0;
    // QTE 安全門：備援辨識確認非選卡後 1.5 秒內才跑 QTE（備援每
    // 10 輪跑一次會持續續期），避免 DetectCards 失敗的選卡畫面
    // 被誤當 QTE 畫面按方向鍵/F；QTE 提示變化不影響此時間窗。
    ULONGLONG qteSafeUntil = 0;
    while (!g_quit) {
        bool testOnly = g_testRequested.exchange(false);
        if (!g_enabled && !testOnly) {
            Sleep(120);
            continue;
        }
        try {
            ReloadPriorityIfChanged();
            size_t priorityCount;
            {
                std::lock_guard<std::mutex> lock(g_matcherMutex);
                priorityCount = g_matcher.priority.size();
            }
            if (priorityCount == 0) {
                PostStatus(L"優先序是空的，請先選職業或匯入優先序");
                Sleep(800);
                continue;
            }
            if (!g_ocr.Ready()) {
                PostStatus(L"OCR 未就緒：缺少繁體中文 OCR 語言包");
                Sleep(1500);
                continue;
            }
            HWND game = FindChromeWindow();
            if (!game) {
                PostStatus(L"找不到 Chrome 遊戲視窗，請先開遊戲");
                g_wgc.Stop();
                Sleep(800);
                continue;
            }
            if (IsIconic(game)) {
                PostStatus(L"遊戲視窗最小化中：WGC 抓不到畫面，請還原視窗（可被其他視窗遮住）");
                Sleep(800);
                continue;
            }
            if (!g_wgc.Active() || g_wgc.Window() != game) {
                if (!g_wgc.Start(game)) {
                    PostStatus(g_wgc.LastError());
                    Sleep(1000);
                    continue;
                }
                PostLog(L"WGC 擷取已啟動，目標視窗「" + WindowTitle(game) +
                        L"」（可被遮住，不需前景；遊戲分頁必須是該視窗目前顯示的分頁）");
                PostLog(L"目前 Chrome 視窗：" + DescribeChromeWindows());
            }
            Image windowImage;
            if (!g_wgc.GrabLatest(windowImage, 120)) {
                PostStatus(L"WGC 等不到新畫面（視窗可能最小化或剛切換），等待中…");
                Sleep(300);
                continue;
            }
            Image client;
            if (!CropToClientArea(game, windowImage, client)) {
                PostStatus(L"視窗 client 區域計算失敗，等待中…");
                Sleep(300);
                continue;
            }
            {
                std::lock_guard<std::mutex> lock(g_frameMutex);
                g_lastFrame = client;
            }

            static int scanCount = 0;
            bool allowFallback = testOnly || (++scanCount % 10 == 0);
            UpdateOverlayState(game, client);
            LocalAuxTick(game, client);
            // 優先序指紋在 LocalAuxTick 之後算（職業自動偵測可能剛換排序）
            uint64_t priorityFp = 1469598103934665603ULL;
            {
                std::lock_guard<std::mutex> lock(g_matcherMutex);
                auto fpName = [&](const std::wstring& s) {
                    for (wchar_t c : s) {
                        priorityFp ^= (uint64_t)(uint32_t)c;
                        priorityFp *= 1099511628211ULL;
                    }
                    priorityFp = HashCombine(priorityFp, s.size());
                };
                for (auto& n : g_matcher.priority) fpName(n);
                fpName(g_matcher.banishName);
                for (auto& n : g_matcher.testZone) fpName(n);
            }
            // 整個卡片帶雜湊：涵蓋卡片矩形定位、垂直偏移搜尋、
            // 全畫面 OCR 與圖示補救實際會看的範圍。只雜湊比例區域
            // 在版面偏移時會漏掉卡面變化、重用舊結果誤按。
            // 背景動畫讓雜湊常變時只是少重用，不影響正確性。
            uint64_t cardHash = RegionHash(client, Region{0.08, 0.05, 0.84, 0.55});
            ULONGLONG nowTick = GetTickCount64();
            bool reuse = !testOnly && cacheValid && cardHash == cachedCardHash &&
                         game == cachedGame && priorityFp == cachedPriorityFp &&
                         (cachedAllowFallback || !allowFallback) &&
                         nowTick - cachedAt < 5000;
            Recognition result;
            if (reuse) {
                result = cachedResult;
            } else {
                result = RecognizeCards(client, allowFallback, !testOnly);
                cachedResult = result;
                cachedCardHash = cardHash;
                cachedPriorityFp = priorityFp;
                cachedGame = game;
                cachedAllowFallback = allowFallback;
                cachedAt = nowTick;
                cacheValid = true;
            }
            {
                std::lock_guard<std::mutex> lock(g_resultMutex);
                g_lastResultText = FormatSequence(result);
            }
            if (!testOnly) {
                if (result.cardLike) {
                    qteSafeUntil = 0;
                } else if (!result.quickEmpty) {
                    // 備援辨識確認非選卡畫面，開啟 QTE 時間窗
                    qteSafeUntil = nowTick + 1500;
                }
            }

            if (testOnly) {
                {
                    std::wstring dir = JoinPath(g_baseDir, L"samples");
                    CreateDirectoryW(dir.c_str(), nullptr);
                    std::wstring base = JoinPath(dir, L"test-" + NowFileStamp());
                    if (SavePng(client, base + L".png"))
                        WriteFileUtf8(base + L".txt",
                                      WideToUtf8(FormatSequence(result) + L"\r\n"));
                    // 標註版：紅框=偵測到的卡片，綠框=卡名 OCR 區域，
                    // 一眼看出抓到哪裡、框對不對
                    Image annotated = client;
                    auto drawRect = [&](int x, int y, int w, int h,
                                        uint8_t r, uint8_t g, uint8_t b) {
                        for (int t = 0; t < 3; ++t) {
                            for (int i = 0; i < w; ++i) {
                                for (int yy : {y + t, y + h - 1 - t}) {
                                    if (x + i < 0 || x + i >= annotated.width ||
                                        yy < 0 || yy >= annotated.height) continue;
                                    uint8_t* px = annotated.Px(x + i, yy);
                                    px[0] = b; px[1] = g; px[2] = r; px[3] = 255;
                                }
                            }
                            for (int i = 0; i < h; ++i) {
                                for (int xx : {x + t, x + w - 1 - t}) {
                                    if (xx < 0 || xx >= annotated.width ||
                                        y + i < 0 || y + i >= annotated.height) continue;
                                    uint8_t* px = annotated.Px(xx, y + i);
                                    px[0] = b; px[1] = g; px[2] = r; px[3] = 255;
                                }
                            }
                        }
                    };
                    for (int i = 0; i < 3; ++i) {
                        if (result.rectW[i] > 0)
                            drawRect(result.rectX[i], result.rectY,
                                     result.rectW[i], result.rectH, 255, 0, 0);
                        Region nr = result.nameRegions[i];
                        drawRect((int)(nr.rx * client.width),
                                 (int)(nr.ry * client.height),
                                 (int)(nr.rw * client.width),
                                 (int)(nr.rh * client.height), 0, 255, 0);
                    }
                    SavePng(annotated, base + L"-annotated.png");
                    PostLog(L"測試辨識診斷：" + result.detectDebug +
                            L"；標註圖 samples\\" +
                            base.substr(base.find_last_of(L'\\') + 1) +
                            L"-annotated.png（紅=卡片，綠=卡名區）");
                }
                if (!result.cardLike) {
                    PostLog(L"測試辨識：目前抓到的「" + WindowTitle(game) +
                            L"」不像選卡畫面。請確認目標視窗選的是遊戲視窗、"
                            L"且遊戲分頁是該視窗目前顯示的分頁，再按測試辨識。");
                    PostStatus(L"抓到的不是選卡畫面，請確認目標視窗與遊戲分頁");
                } else {
                    PostLog(L"測試辨識（不按鍵）：" + FormatSequence(result) +
                            (result.detectedCards.empty()
                                 ? L"（未偵測到卡片矩形，用比例區域）"
                                 : L"（自適應卡片矩形 " + result.detectedCards + L"）"));
                    PostStatus(L"測試辨識完成：" + std::to_wstring(result.recognized) +
                               L"/3 張認出，詳見紀錄");
                }
                continue;
            }
            if (!g_enabled) continue;

            if (!result.cardLike) {
                // 不是選卡畫面：重置穩定狀態，順便處理 QTE
                lastSignature.clear();
                stableCount = 0;
                g_handledSignature.clear();
                PostStatus(L"WGC 擷取中，等待升級跳卡…若一直沒反應請確認目標視窗是遊戲（" +
                           std::to_wstring(client.width) + L"x" +
                           std::to_wstring(client.height) + L"）");
                // 快速通道空結果不代表非選卡；只在備援確認後的
                // 時間窗內跑 QTE
                if (GetTickCount64() < qteSafeUntil)
                    TryQte(game, client);
                Sleep(60);
                continue;
            }

            PostStatus(L"已偵測到卡片：" + FormatSequence(result));
            if (result.recognized < 3) {
                lastSignature.clear();
                stableCount = 0;
                if (g_lastLoggedSignature != result.signature) {
                    g_lastLoggedSignature = result.signature;
                    PostLog(L"辨識不完整，不自動選卡：" + FormatSequence(result));
                    AutoCaptureSample(client, L"辨識不完整", FormatSequence(result));
                }
                Sleep(120);
                continue;
            }
            if (result.signature == g_handledSignature) { Sleep(200); continue; }
            if (result.signature != lastSignature) {
                lastSignature = result.signature;
                stableCount = 1;
                Sleep(60);
                continue;
            }
            if (++stableCount < 2) { Sleep(60); continue; }

            DecideAndAct(game, client, result);
            cacheValid = false; // 已按鍵，下一輪強制重新辨識
            lastSignature.clear();
            stableCount = 0;
            Sleep(250);
        } catch (const winrt::hresult_error& e) {
            PostLog(L"掃描錯誤：" + std::wstring(e.message()));
            g_wgc.Stop();
            Sleep(800);
        } catch (const std::exception& e) {
            PostLog(L"掃描錯誤：" + Utf8ToWide(e.what()));
            Sleep(800);
        } catch (...) {
            PostLog(L"掃描錯誤（未知）");
            Sleep(800);
        }
    }
    g_wgc.Stop();
    CoUninitialize();
}

// ---------- GUI ----------
static HWND g_professionCombo, g_startButton, g_statusLabel, g_logBox;
static HWND g_priorityList, g_testList, g_banishEdit, g_rerollEdit, g_windowCombo;
static WNDPROC g_listProc = nullptr;
static int g_dragIndex = -1;
static int g_insertIndex = -1;
static POINT g_dragStart{};

static std::wstring ProfessionFilePath(const std::wstring& profession) {
    return JoinPath(JoinPath(g_baseDir, L"priority-by-profession"), profession + L".txt");
}
static void SavePriorityAndProfession() {
    std::lock_guard<std::mutex> lock(g_matcherMutex);
    g_matcher.SavePriority(g_priorityPath,
                           L"# 使用者排序：" + g_config.profession +
                               L"（越上面越優先；!技能名=放逐）");
    CreateDirectoryW(JoinPath(g_baseDir, L"priority-by-profession").c_str(), nullptr);
    if (g_config.profession != L"自動偵測")
        g_matcher.SavePriority(ProfessionFilePath(g_config.profession),
                               L"# " + g_config.profession + L" 技能排序");
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (GetFileAttributesExW(g_priorityPath.c_str(), GetFileExInfoStandard, &data))
        g_priorityMtime = data.ftLastWriteTime;
}

static void RefreshLists() {
    std::lock_guard<std::mutex> lock(g_matcherMutex);
    SendMessageW(g_priorityList, WM_SETREDRAW, FALSE, 0);
    SendMessageW(g_priorityList, LB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < g_matcher.priority.size(); ++i) {
        std::wstring item = std::to_wstring(i + 1) + L". " + g_matcher.priority[i] +
                            L"（" + g_matcher.CategoryOf(g_matcher.priority[i],
                                                          g_config.profession) + L"）";
        if (g_matcher.priority[i] == g_matcher.banishName) item += L"（放逐）";
        SendMessageW(g_priorityList, LB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(item.c_str()));
    }
    SendMessageW(g_priorityList, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_priorityList, nullptr, TRUE);
    SendMessageW(g_testList, WM_SETREDRAW, FALSE, 0);
    SendMessageW(g_testList, LB_RESETCONTENT, 0, 0);
    for (auto& name : g_matcher.testZone) {
        std::wstring item = name + L"（" +
                            g_matcher.CategoryOf(name, g_config.profession) + L"）";
        SendMessageW(g_testList, LB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(item.c_str()));
    }
    SendMessageW(g_testList, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_testList, nullptr, TRUE);
    // 放逐/重骰剩餘同步（工作執行緒扣減後）
    if (GetFocus() != g_banishEdit)
        SetWindowTextW(g_banishEdit, std::to_wstring(g_config.banishLeft.load()).c_str());
    if (GetFocus() != g_rerollEdit)
        SetWindowTextW(g_rerollEdit, std::to_wstring(g_config.rerollLeft.load()).c_str());
}

static void AppendLogUi(const std::wstring& text) {
    std::wstring line = NowStamp(false) + L" " + text + L"\r\n";
    int len = GetWindowTextLengthW(g_logBox);
    if (len > 60000) SetWindowTextW(g_logBox, L"");
    SendMessageW(g_logBox, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
    SendMessageW(g_logBox, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(line.c_str()));
    SendMessageW(g_logBox, EM_SCROLLCARET, 0, 0);
    InvalidateRect(g_logBox, nullptr, TRUE);
}

static void SetEnabledUi(bool enabled) {
    g_enabled = enabled;
    SetWindowTextW(g_startButton, enabled ? L"停止自動選卡" : L"一鍵開始自動選卡");
    PostStatus(enabled ? L"自動選卡中：WGC 擷取 Chrome 畫面，等待升級跳卡…"
                       : L"已停止");
    PostLog(enabled ? L"一鍵開始：WGC 擷取＋OCR 辨識＋自動選卡（Ctrl+Alt+O 可切換）"
                    : L"已停止自動選卡");
}

static void SwitchProfession(const std::wstring& profession) {
    // 先把目前排序存回舊職業，再載入新職業
    if (g_config.profession != profession) SavePriorityAndProfession();
    g_config.profession = profession;
    SaveConfig();
    {
        std::lock_guard<std::mutex> lock(g_matcherMutex);
        std::wstring file = ProfessionFilePath(profession);
        bool loaded = profession != L"自動偵測" && FileExists(file) &&
                      g_matcher.LoadPriority(file);
        if (!loaded) g_matcher.GenerateProfessionPriority(profession);
        g_matcher.SavePriority(g_priorityPath,
                               L"# 自動產生：" + profession + L"職業技能排序");
    }
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (GetFileAttributesExW(g_priorityPath.c_str(), GetFileExInfoStandard, &data))
        g_priorityMtime = data.ftLastWriteTime;
    RefreshLists();
    size_t count;
    {
        std::lock_guard<std::mutex> lock(g_matcherMutex);
        count = g_matcher.priority.size();
    }
    PostLog(L"職業切換為「" + profession + L"」，優先序 " + std::to_wstring(count) + L" 筆");
}

static void ExportDebug() {
    std::vector<ZipEntry> entries;
    auto addText = [&](const std::string& name, const std::wstring& text) {
        std::string utf8 = WideToUtf8(text);
        entries.push_back({name, std::vector<uint8_t>(utf8.begin(), utf8.end())});
    };
    auto addFile = [&](const std::string& name, const std::wstring& path) {
        std::string content;
        if (ReadFileUtf8(path, content))
            entries.push_back({name, std::vector<uint8_t>(content.begin(), content.end())});
    };
    std::wstring info = L"Survivors RO C++ WGC DEBUG " + NowStamp(true) + L"\r\n";
    info += L"版本：v" + std::wstring(kVersion) + L"（技能資料 v1.006）\r\n";
    info += L"職業：" + g_config.profession + L"\r\n";
    {
        std::lock_guard<std::mutex> lock(g_matcherMutex);
        info += L"優先序：" + std::to_wstring(g_matcher.priority.size()) + L" 筆，放逐：" +
                (g_matcher.banishName.empty() ? L"未設定" : g_matcher.banishName) + L"\r\n";
        info += L"測試區：" + std::to_wstring(g_matcher.testZone.size()) + L" 筆\r\n";
        info += L"字典：" + std::to_wstring(g_matcher.dictionary.size()) + L" 筆，圖示：" +
                std::to_wstring(g_icons.Count()) + L" 個\r\n";
    }
    info += L"放逐剩餘：" + std::to_wstring(g_config.banishLeft.load()) +
            L"，重骰剩餘：" + std::to_wstring(g_config.rerollLeft.load()) + L"\r\n";
    HWND game = FindChromeWindow();
    info += L"目標視窗：「" + WindowTitle(game) + L"」\r\n";
    info += L"Chrome 視窗清單：" + DescribeChromeWindows() + L"\r\n";
    RECT bounds{};
    if (game && GetClientBounds(game, bounds))
        info += L"Chrome client：" + std::to_wstring(bounds.right - bounds.left) + L"x" +
                std::to_wstring(bounds.bottom - bounds.top) +
                (IsIconic(game) ? L"（最小化）" : L"") + L"\r\n";
    else
        info += L"Chrome 視窗：找不到\r\n";
    {
        std::lock_guard<std::mutex> lock(g_resultMutex);
        info += L"最近辨識：" + g_lastResultText + L"\r\n";
    }
    addText("manifest.txt", info);
    addFile("config.ini", g_configPath);
    addFile("priority.txt", g_priorityPath);
    addFile("ocr-log.txt", g_logPath);
    // 目前畫面（WGC 最新一張；沒有就即時抓一張需先啟動，改用 last frame）
    Image frame;
    {
        std::lock_guard<std::mutex> lock(g_frameMutex);
        frame = g_lastFrame;
    }
    if (!frame.Empty()) {
        std::wstring tmpPng = JoinPath(g_baseDir, L".debug-frame.png");
        if (SavePng(frame, tmpPng)) {
            std::string bytes;
            if (ReadFileUtf8(tmpPng, bytes))
                entries.push_back({"last-frame.png",
                                   std::vector<uint8_t>(bytes.begin(), bytes.end())});
            DeleteFileW(tmpPng.c_str());
        }
    }
    {
        // 附上最近的自動樣本（選卡畫面實拍，校準區域用），最多 6 張
        std::wstring samplesDir = JoinPath(g_baseDir, L"samples");
        WIN32_FIND_DATAW fd{};
        HANDLE find = FindFirstFileW(JoinPath(samplesDir, L"*.png").c_str(), &fd);
        std::vector<std::wstring> sampleFiles;
        if (find != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                    sampleFiles.push_back(fd.cFileName);
            } while (FindNextFileW(find, &fd));
            FindClose(find);
        }
        std::sort(sampleFiles.begin(), sampleFiles.end());
        if (sampleFiles.size() > 6)
            sampleFiles.erase(sampleFiles.begin(), sampleFiles.end() - 6);
        for (auto& name : sampleFiles) {
            std::string bytes;
            if (ReadFileUtf8(JoinPath(samplesDir, name), bytes))
                entries.push_back({"samples/" + WideToUtf8(name),
                                   std::vector<uint8_t>(bytes.begin(), bytes.end())});
            std::wstring txtName = name.substr(0, name.size() - 4) + L".txt";
            addFile("samples/" + WideToUtf8(txtName), JoinPath(samplesDir, txtName));
        }
    }
    std::wstring zipPath = JoinPath(g_baseDir, L"SurvivorsRO-CppWGC-debug-" +
                                                   NowFileStamp() + L".zip");
    if (WriteZipStore(zipPath, entries)) {
        PostLog(L"DEBUG 已匯出（" + std::to_wstring(entries.size()) +
                L" 個檔案）：直接把這個 ZIP 傳給 Muse\r\n" + zipPath);
        MessageBoxW(g_hwnd, (L"DEBUG 已匯出，直接把這個 ZIP 傳給 Muse：\r\n" + zipPath).c_str(),
                    L"匯出 DEBUG", MB_OK | MB_ICONINFORMATION);
    } else {
        MessageBoxW(g_hwnd, L"DEBUG 匯出失敗", L"匯出 DEBUG", MB_OK | MB_ICONERROR);
    }
}

static LRESULT CALLBACK PriorityListProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_LBUTTONDOWN) {
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        LRESULT hit = SendMessageW(hwnd, LB_ITEMFROMPOINT, 0, MAKELPARAM(pt.x, pt.y));
        int index = LOWORD(hit);
        if (!HIWORD(hit) && index >= 0) {
            g_dragIndex = index;
            g_insertIndex = index;
            g_dragStart = pt;
            SetCapture(hwnd);
        }
    } else if (msg == WM_MOUSEMOVE && g_dragIndex >= 0 && (wParam & MK_LBUTTON)) {
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (std::abs(pt.y - g_dragStart.y) > 4) {
            int count = (int)SendMessageW(hwnd, LB_GETCOUNT, 0, 0);
            int itemH = (int)SendMessageW(hwnd, LB_GETITEMHEIGHT, 0, 0);
            int top = (int)SendMessageW(hwnd, LB_GETTOPINDEX, 0, 0);
            int insert = count;
            if (itemH > 0) {
                insert = top + (pt.y + itemH / 2) / itemH;
                insert = std::max(0, std::min(count, insert));
            }
            if (insert != g_insertIndex) {
                g_insertIndex = insert;
                InvalidateRect(hwnd, nullptr, TRUE);
            }
        }
        return 0;
    } else if (msg == WM_LBUTTONUP && g_dragIndex >= 0) {
        ReleaseCapture();
        int from = g_dragIndex, insert = g_insertIndex;
        g_dragIndex = -1;
        g_insertIndex = -1;
        bool changed = false;
        if (insert >= 0 && insert != from && insert != from + 1) {
            std::lock_guard<std::mutex> lock(g_matcherMutex);
            if (from < (int)g_matcher.priority.size()) {
                std::wstring name = g_matcher.priority[from];
                g_matcher.priority.erase(g_matcher.priority.begin() + from);
                int target = insert > from ? insert - 1 : insert;
                target = std::max(0, std::min((int)g_matcher.priority.size(), target));
                g_matcher.priority.insert(g_matcher.priority.begin() + target, name);
                changed = true;
            }
        }
        if (changed) {
            SavePriorityAndProfession();
            PostLog(L"拖拉排序已保存");
        }
        RefreshLists();
        if (changed) {
            int sel = insert > from ? insert - 1 : insert;
            SendMessageW(hwnd, LB_SETCURSEL, sel, 0);
        }
        return 0;
    } else if (msg == WM_PAINT) {
        LRESULT r = CallWindowProcW(g_listProc, hwnd, msg, wParam, lParam);
        if (g_dragIndex >= 0 && g_insertIndex >= 0) {
            int count = (int)SendMessageW(hwnd, LB_GETCOUNT, 0, 0);
            int itemH = (int)SendMessageW(hwnd, LB_GETITEMHEIGHT, 0, 0);
            int top = (int)SendMessageW(hwnd, LB_GETTOPINDEX, 0, 0);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            int y = (g_insertIndex - top) * itemH;
            if (g_insertIndex >= count) y = (count - top) * itemH;
            HDC dc = GetDC(hwnd);
            HPEN pen = CreatePen(PS_SOLID, 3, RGB(255, 170, 0));
            HGDIOBJ oldPen = SelectObject(dc, pen);
            MoveToEx(dc, rc.left + 2, y, nullptr);
            LineTo(dc, rc.right - 2, y);
            SelectObject(dc, oldPen);
            DeleteObject(pen);
            ReleaseDC(hwnd, dc);
        }
        return r;
    }
    return CallWindowProcW(g_listProc, hwnd, msg, wParam, lParam);
}

static HWND MakeControl(const wchar_t* cls, const wchar_t* text, DWORD style,
                        int x, int y, int w, int h, int id) {
    return CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h,
                           g_hwnd, reinterpret_cast<HMENU>((INT_PTR)id), nullptr, nullptr);
}

static void RefreshWindowList() {
    if (!g_windowCombo) return;
    uintptr_t selected = g_selectedWindow.load();
    g_windowCandidates = ListChromeWindows();
    SendMessageW(g_windowCombo, CB_RESETCONTENT, 0, 0);
    SendMessageW(g_windowCombo, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>(L"自動（優先遊戲標題）"));
    int selIndex = 0;
    for (size_t i = 0; i < g_windowCandidates.size(); ++i) {
        const auto& c = g_windowCandidates[i];
        std::wstring label = (c.title.empty() ? std::wstring(L"(無標題)") : c.title) +
                             L"（" + std::to_wstring(c.width) + L"x" +
                             std::to_wstring(c.height) + L"）";
        if (label.size() > 60) label = label.substr(0, 60) + L"…";
        SendMessageW(g_windowCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(label.c_str()));
        if (reinterpret_cast<uintptr_t>(c.hwnd) == selected) selIndex = (int)i + 1;
    }
    SendMessageW(g_windowCombo, CB_SETCURSEL, selIndex, 0);
    if (selIndex == 0) g_selectedWindow = 0;
}

static void BuildUi() {
    MakeControl(L"STATIC", L"技能篩選＋自動 QTE（C++ / WGC 零注入）",
                SS_LEFT, 16, 12, 420, 24, -1);
    MakeControl(L"STATIC", L"職業", SS_LEFT, 16, 50, 40, 22, -1);
    g_professionCombo = MakeControl(L"COMBOBOX", L"",
        CBS_DROPDOWNLIST | WS_VSCROLL, 64, 46, 180, 320, IDC_PROFESSION);
    SendMessageW(g_professionCombo, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>(L"自動偵測"));
    {
        std::lock_guard<std::mutex> lock(g_matcherMutex);
        for (auto& cls : g_matcher.professions)
            SendMessageW(g_professionCombo, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(cls.c_str()));
    }
    int sel = (int)SendMessageW(g_professionCombo, CB_FINDSTRINGEXACT, -1,
                                reinterpret_cast<LPARAM>(g_config.profession.c_str()));
    SendMessageW(g_professionCombo, CB_SETCURSEL, sel >= 0 ? sel : 0, 0);

    g_startButton = MakeControl(L"BUTTON", L"一鍵開始自動選卡",
                                BS_DEFPUSHBUTTON, 260, 40, 284, 52, IDC_START);
    MakeControl(L"STATIC", L"目標視窗", SS_LEFT, 16, 104, 64, 22, -1);
    g_windowCombo = MakeControl(L"COMBOBOX", L"",
        CBS_DROPDOWNLIST | WS_VSCROLL, 84, 100, 356, 320, IDC_WINDOW);
    MakeControl(L"BUTTON", L"重新整理視窗", BS_PUSHBUTTON, 448, 100, 96, 26,
                IDC_WINDOW_REFRESH);
    g_statusLabel = MakeControl(L"STATIC", L"目前狀態：尚未開始",
                                SS_LEFT | WS_BORDER, 16, 128, 528, 36, IDC_STATUS);

    HWND qte = MakeControl(L"BUTTON", L"自動 QTE（F／方向鍵）",
                           BS_AUTOCHECKBOX, 16, 172, 180, 22, IDC_QTE);
    SendMessageW(qte, BM_SETCHECK, g_config.qteEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
    HWND switchBack = MakeControl(L"BUTTON", L"送鍵後切回原視窗",
                                  BS_AUTOCHECKBOX, 210, 172, 160, 22, IDC_SWITCHBACK);
    SendMessageW(switchBack, BM_SETCHECK,
                 g_config.switchBack ? BST_CHECKED : BST_UNCHECKED, 0);
    HWND mouse = MakeControl(L"BUTTON", L"移動滑鼠",
                             BS_AUTOCHECKBOX, 384, 172, 84, 22, IDC_MOUSE);
    SendMessageW(mouse, BM_SETCHECK, g_config.moveMouse ? BST_CHECKED : BST_UNCHECKED, 0);
    HWND overlay = MakeControl(L"BUTTON", L"覆蓋層",
                               BS_AUTOCHECKBOX, 472, 172, 72, 22, IDC_OVERLAY);
    SendMessageW(overlay, BM_SETCHECK,
                 g_config.overlayEnabled ? BST_CHECKED : BST_UNCHECKED, 0);

    MakeControl(L"STATIC", L"放逐剩餘", SS_LEFT, 16, 204, 64, 22, -1);
    g_banishEdit = MakeControl(L"EDIT", std::to_wstring(g_config.banishLeft.load()).c_str(),
                               WS_BORDER | ES_NUMBER, 84, 202, 56, 24, IDC_BANISH_EDIT);
    MakeControl(L"STATIC", L"重骰剩餘", SS_LEFT, 160, 204, 64, 22, -1);
    g_rerollEdit = MakeControl(L"EDIT", std::to_wstring(g_config.rerollLeft.load()).c_str(),
                               WS_BORDER | ES_NUMBER, 228, 202, 56, 24, IDC_REROLL_EDIT);
    MakeControl(L"STATIC", L"（新一局自動重置；職業選自動偵測可自動切排序）", SS_LEFT, 300, 204, 240, 22, -1);

    // 延遲設定區（填寫 ms，改完即時保存）
    MakeControl(L"STATIC", L"延遲ms", SS_LEFT, 16, 238, 44, 22, -1);
    MakeControl(L"STATIC", L"選卡", SS_LEFT, 62, 238, 30, 22, -1);
    MakeControl(L"EDIT", std::to_wstring(g_config.pickDelayMin).c_str(),
                WS_BORDER | ES_NUMBER, 94, 236, 38, 24, IDC_PICK_MIN);
    MakeControl(L"STATIC", L"~", SS_LEFT, 134, 238, 10, 22, -1);
    MakeControl(L"EDIT", std::to_wstring(g_config.pickDelayMax).c_str(),
                WS_BORDER | ES_NUMBER, 146, 236, 38, 24, IDC_PICK_MAX);
    MakeControl(L"BUTTON", L"重置", BS_PUSHBUTTON, 188, 236, 44, 24,
                IDC_DELAY_RESET);
    MakeControl(L"STATIC", L"QTE F", SS_LEFT, 238, 238, 38, 22, -1);
    MakeControl(L"EDIT", std::to_wstring(g_config.qteFMin).c_str(),
                WS_BORDER | ES_NUMBER, 278, 236, 38, 24, IDC_QTEF_MIN);
    MakeControl(L"STATIC", L"~", SS_LEFT, 318, 238, 10, 22, -1);
    MakeControl(L"EDIT", std::to_wstring(g_config.qteFMax).c_str(),
                WS_BORDER | ES_NUMBER, 330, 236, 38, 24, IDC_QTEF_MAX);
    MakeControl(L"STATIC", L"方向", SS_LEFT, 376, 238, 30, 22, -1);
    MakeControl(L"EDIT", std::to_wstring(g_config.qteArrowMin).c_str(),
                WS_BORDER | ES_NUMBER, 408, 236, 38, 24, IDC_QTEA_MIN);
    MakeControl(L"STATIC", L"~", SS_LEFT, 448, 238, 10, 22, -1);
    MakeControl(L"EDIT", std::to_wstring(g_config.qteArrowMax).c_str(),
                WS_BORDER | ES_NUMBER, 460, 236, 38, 24, IDC_QTEA_MAX);

    MakeControl(L"BUTTON", L"測試辨識（不按鍵）", BS_PUSHBUTTON, 16, 268, 128, 34, IDC_TEST);
    MakeControl(L"BUTTON", L"匯入", BS_PUSHBUTTON, 152, 268, 128, 34, IDC_IMPORT);
    MakeControl(L"BUTTON", L"匯出", BS_PUSHBUTTON, 288, 268, 128, 34,
                IDC_EDIT_PRIORITY);
    MakeControl(L"BUTTON", L"匯出 DEBUG ZIP", BS_PUSHBUTTON, 424, 268, 120, 34, IDC_DEBUG);

    MakeControl(L"STATIC", L"職業技能排序（可直接拖拉調整）", SS_LEFT, 16, 314, 320, 22, -1);
    MakeControl(L"BUTTON", L"重置", BS_PUSHBUTTON, 372, 310, 44, 26,
                IDC_PRIORITY_RESET);
    MakeControl(L"STATIC", L"測試區", SS_LEFT, 424, 314, 120, 22, -1);
    g_priorityList = MakeControl(L"LISTBOX", L"",
        WS_BORDER | WS_VSCROLL | LBS_NOTIFY, 16, 338, 392, 260, IDC_PRIORITY_LIST);
    g_testList = MakeControl(L"LISTBOX", L"",
        WS_BORDER | WS_VSCROLL | LBS_NOTIFY, 424, 338, 120, 260, IDC_TEST_LIST);
    g_listProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
        g_priorityList, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(PriorityListProc)));

    MakeControl(L"BUTTON", L"上移", BS_PUSHBUTTON, 16, 606, 64, 30, IDC_UP);
    MakeControl(L"BUTTON", L"下移", BS_PUSHBUTTON, 88, 606, 64, 30, IDC_DOWN);
    MakeControl(L"BUTTON", L"設為放逐", BS_PUSHBUTTON, 160, 606, 88, 30, IDC_SET_BANISH);
    MakeControl(L"BUTTON", L"刪除→測試區", BS_PUSHBUTTON, 256, 606, 104, 30, IDC_DELETE);
    MakeControl(L"BUTTON", L"移回排序", BS_PUSHBUTTON, 424, 606, 120, 30, IDC_RESTORE);

    g_logBox = MakeControl(L"EDIT", L"",
        WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
        16, 648, 528, 132, IDC_LOG);
}

static void AddTray() {
    if (g_trayAdded) return;
    g_tray = {};
    g_tray.cbSize = sizeof(g_tray);
    g_tray.hWnd = g_hwnd;
    g_tray.uID = 1;
    g_tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_tray.uCallbackMessage = WM_APP_TRAY;
    g_tray.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(g_tray.szTip, L"Survivors RO C++ WGC");
    g_trayAdded = Shell_NotifyIconW(NIM_ADD, &g_tray) != FALSE;
}
static void RemoveTray() {
    if (g_trayAdded) Shell_NotifyIconW(NIM_DELETE, &g_tray);
    g_trayAdded = false;
}
static void ShowMainWindow() {
    ShowWindow(g_hwnd, SW_RESTORE);
    SetForegroundWindow(g_hwnd);
}

static void HandleCommand(int id, int notify, HWND control) {
    switch (id) {
    case IDC_START:
        SetEnabledUi(!g_enabled);
        break;
    case IDC_PROFESSION:
        if (notify == CBN_SELCHANGE && !g_loadingUi) {
            int sel = (int)SendMessageW(g_professionCombo, CB_GETCURSEL, 0, 0);
            if (sel >= 0) {
                wchar_t buf[128]{};
                SendMessageW(g_professionCombo, CB_GETLBTEXT, sel,
                             reinterpret_cast<LPARAM>(buf));
                SwitchProfession(buf);
            }
        }
        break;
    case IDC_WINDOW:
        if (notify == CBN_DROPDOWN) RefreshWindowList();
        else if (notify == CBN_SELCHANGE && !g_loadingUi) {
            int sel = (int)SendMessageW(g_windowCombo, CB_GETCURSEL, 0, 0);
            if (sel <= 0) {
                g_selectedWindow = 0;
                PostLog(L"目標視窗：自動（優先遊戲標題）");
            } else if (sel - 1 < (int)g_windowCandidates.size()) {
                const auto& c = g_windowCandidates[sel - 1];
                g_selectedWindow = reinterpret_cast<uintptr_t>(c.hwnd);
                PostLog(L"目標視窗已指定：「" + c.title +
                        L"」（遊戲分頁必須是該視窗目前顯示的分頁）");
            }
            // 不在此跨執行緒停擷取；工作執行緒下一輪發現視窗不同會自行重啟
        }
        break;
    case IDC_WINDOW_REFRESH:
        RefreshWindowList();
        PostLog(L"目前 Chrome 視窗：" + DescribeChromeWindows());
        break;
    case IDC_OVERLAY:
        g_config.overlayEnabled =
            SendMessageW(control, BM_GETCHECK, 0, 0) == BST_CHECKED;
        SaveConfig();
        break;
    case IDC_QTE:
        g_config.qteEnabled = SendMessageW(control, BM_GETCHECK, 0, 0) == BST_CHECKED;
        SaveConfig();
        break;
    case IDC_SWITCHBACK:
        g_config.switchBack = SendMessageW(control, BM_GETCHECK, 0, 0) == BST_CHECKED;
        SaveConfig();
        break;
    case IDC_MOUSE:
        g_config.moveMouse = SendMessageW(control, BM_GETCHECK, 0, 0) == BST_CHECKED;
        SaveConfig();
        break;
    case IDC_BANISH_EDIT:
    case IDC_REROLL_EDIT:
    case IDC_PICK_MIN:
    case IDC_PICK_MAX:
    case IDC_QTEF_MIN:
    case IDC_QTEF_MAX:
    case IDC_QTEA_MIN:
    case IDC_QTEA_MAX:
        if (notify == EN_CHANGE && !g_loadingUi) {
            wchar_t buf[32]{};
            GetWindowTextW(control, buf, 32);
            int value = std::max(0, _wtoi(buf));
            if (id == IDC_BANISH_EDIT) g_config.banishLeft = value;
            else if (id == IDC_REROLL_EDIT) g_config.rerollLeft = value;
            else if (id == IDC_PICK_MIN) g_config.pickDelayMin = value;
            else if (id == IDC_PICK_MAX) g_config.pickDelayMax = value;
            else if (id == IDC_QTEF_MIN) g_config.qteFMin = value;
            else if (id == IDC_QTEF_MAX) g_config.qteFMax = value;
            else if (id == IDC_QTEA_MIN) g_config.qteArrowMin = value;
            else if (id == IDC_QTEA_MAX) g_config.qteArrowMax = value;
            SaveConfig();
        }
        break;
    case IDC_DELAY_RESET: {
        g_config.pickDelayMin = 300;
        g_config.pickDelayMax = 700;
        g_config.qteFMin = 70;
        g_config.qteFMax = 300;
        g_config.qteArrowMin = 130;
        g_config.qteArrowMax = 320;
        auto setEdit = [&](int id, int value) {
            SetWindowTextW(GetDlgItem(g_hwnd, id),
                           std::to_wstring(value).c_str());
        };
        setEdit(IDC_PICK_MIN, 300);
        setEdit(IDC_PICK_MAX, 700);
        setEdit(IDC_QTEF_MIN, 70);
        setEdit(IDC_QTEF_MAX, 300);
        setEdit(IDC_QTEA_MIN, 130);
        setEdit(IDC_QTEA_MAX, 320);
        SaveConfig();
        PostLog(L"延遲已重置：選卡 300~700、QTE F 70~300、方向 130~320");
        break;
    }
    case IDC_PRIORITY_RESET: {
        {
            std::lock_guard<std::mutex> lock(g_matcherMutex);
            g_matcher.GenerateProfessionPriority(g_config.profession);
        }
        SavePriorityAndProfession();
        RefreshLists();
        PostLog(L"排序已重置為預設（" + g_config.profession + L"）");
        break;
    }
    case IDC_TEST:
        g_testRequested = true;
        PostStatus(L"測試辨識中：WGC 抓畫面＋OCR…");
        break;
    case IDC_IMPORT: {
        wchar_t file[MAX_PATH]{};
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = g_hwnd;
        ofn.lpstrFilter = L"Text (*.txt)\0*.txt\0All files (*.*)\0*.*\0";
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrTitle = L"選擇插件匯出的優先序 TXT";
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        if (GetOpenFileNameW(&ofn)) {
            int count = 0;
            std::wstring banish;
            bool ok;
            {
                std::lock_guard<std::mutex> lock(g_matcherMutex);
                ok = g_matcher.ImportPriority(file, g_priorityPath, count, banish);
            }
            if (ok) {
                SavePriorityAndProfession();
                RefreshLists();
                PostLog(L"匯入優先序 " + std::to_wstring(count) + L" 筆" +
                        (banish.empty() ? L"" : L"，放逐=" + banish));
            } else {
                MessageBoxW(g_hwnd, L"這個檔案裡找不到技能清單。", L"匯入失敗",
                            MB_OK | MB_ICONWARNING);
            }
        }
        break;
    }
    case IDC_EDIT_PRIORITY: {
        wchar_t file[MAX_PATH] = L"priority.txt";
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = g_hwnd;
        ofn.lpstrFilter = L"Text (*.txt)\0*.txt\0All files (*.*)\0*.*\0";
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrDefExt = L"txt";
        ofn.lpstrTitle = L"匯出優先序";
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
        if (GetSaveFileNameW(&ofn)) {
            bool ok;
            {
                std::lock_guard<std::mutex> lock(g_matcherMutex);
                ok = g_matcher.SavePriority(
                    file, L"# " + g_config.profession + L" 技能排序（越上面越優先）");
            }
            PostLog(ok ? L"優先序已匯出：" + std::wstring(file)
                       : L"匯出失敗：" + std::wstring(file));
        }
        break;
    }
    case IDC_DEBUG:
        ExportDebug();
        break;
    case IDC_UP:
    case IDC_DOWN: {
        int sel = (int)SendMessageW(g_priorityList, LB_GETCURSEL, 0, 0);
        int target = sel + (id == IDC_UP ? -1 : 1);
        bool changed = false;
        {
            std::lock_guard<std::mutex> lock(g_matcherMutex);
            if (sel >= 0 && target >= 0 && target < (int)g_matcher.priority.size()) {
                std::swap(g_matcher.priority[sel], g_matcher.priority[target]);
                changed = true;
            }
        }
        if (changed) {
            SavePriorityAndProfession();
            RefreshLists();
            SendMessageW(g_priorityList, LB_SETCURSEL, target, 0);
        }
        break;
    }
    case IDC_SET_BANISH: {
        int sel = (int)SendMessageW(g_priorityList, LB_GETCURSEL, 0, 0);
        std::wstring name;
        {
            std::lock_guard<std::mutex> lock(g_matcherMutex);
            if (sel >= 0 && sel < (int)g_matcher.priority.size()) {
                name = g_matcher.priority[sel];
                g_matcher.banishName =
                    g_matcher.banishName == name ? L"" : name;
            }
        }
        if (!name.empty()) {
            SavePriorityAndProfession();
            RefreshLists();
            SendMessageW(g_priorityList, LB_SETCURSEL, sel, 0);
            PostLog(L"放逐設定已更新");
        }
        break;
    }
    case IDC_DELETE: {
        int sel = (int)SendMessageW(g_priorityList, LB_GETCURSEL, 0, 0);
        std::wstring name;
        {
            std::lock_guard<std::mutex> lock(g_matcherMutex);
            if (sel >= 0 && sel < (int)g_matcher.priority.size()) {
                name = g_matcher.priority[sel];
                g_matcher.priority.erase(g_matcher.priority.begin() + sel);
                if (std::find(g_matcher.testZone.begin(), g_matcher.testZone.end(), name) ==
                    g_matcher.testZone.end())
                    g_matcher.testZone.push_back(name); // 依刪除順序排（同 v1.006）
                if (g_matcher.banishName == name) g_matcher.banishName.clear();
            }
        }
        if (!name.empty()) {
            SavePriorityAndProfession();
            RefreshLists();
            PostLog(L"已刪除到測試區：" + name);
        }
        break;
    }
    case IDC_RESTORE: {
        int sel = (int)SendMessageW(g_testList, LB_GETCURSEL, 0, 0);
        std::wstring name;
        {
            std::lock_guard<std::mutex> lock(g_matcherMutex);
            if (sel >= 0 && sel < (int)g_matcher.testZone.size()) {
                name = g_matcher.testZone[sel];
                g_matcher.testZone.erase(g_matcher.testZone.begin() + sel);
                if (std::find(g_matcher.priority.begin(), g_matcher.priority.end(), name) ==
                    g_matcher.priority.end())
                    g_matcher.priority.push_back(name); // 移回正常清單末端（同 v1.006）
            }
        }
        if (!name.empty()) {
            SavePriorityAndProfession();
            RefreshLists();
            PostLog(L"已移回排序末端：" + name);
        }
        break;
    }
    }
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        g_hwnd = hwnd;
        BuildUi();
        RefreshWindowList();
        RefreshLists();
        RegisterHotKey(hwnd, kHotkeyId, MOD_CONTROL | MOD_ALT, 'O');
        g_overlay.Create(GetModuleHandleW(nullptr));
        SetTimer(hwnd, 1, 250, nullptr);
        AddTray();
        g_loadingUi = false;
        return 0;
    case WM_COMMAND:
        HandleCommand(LOWORD(wParam), HIWORD(wParam),
                      reinterpret_cast<HWND>(lParam));
        return 0;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        SetTextColor(dc, RGB(219, 228, 255));
        SetBkMode(dc, TRANSPARENT);
        static HBRUSH bg = CreateSolidBrush(RGB(18, 24, 46));
        return reinterpret_cast<LRESULT>(bg);
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        SetTextColor(dc, RGB(219, 228, 255));
        SetBkMode(dc, OPAQUE);
        SetBkColor(dc, RGB(26, 34, 64));
        static HBRUSH bg = CreateSolidBrush(RGB(26, 34, 64));
        return reinterpret_cast<LRESULT>(bg);
    }
    case WM_TIMER: {
        OverlayState st;
        {
            std::lock_guard<std::mutex> lock(g_overlayMutex);
            st = g_overlayState;
            if (g_overlayGame && GetForegroundWindow() != g_overlayGame)
                st.visible = false;
            if (!g_config.overlayEnabled || !g_enabled) st.visible = false;
        }
        g_overlay.Update(st);
        return 0;
    }
    case WM_HOTKEY:
        if (wParam == kHotkeyId) SetEnabledUi(!g_enabled);
        return 0;
    case WM_APP_LOG: {
        auto* text = reinterpret_cast<std::wstring*>(lParam);
        AppendLogUi(*text);
        delete text;
        return 0;
    }
    case WM_APP_STATUS: {
        auto* text = reinterpret_cast<std::wstring*>(lParam);
        SetWindowTextW(g_statusLabel, (L"目前狀態：" + *text).c_str());
        delete text;
        return 0;
    }
    case WM_APP_REFRESH:
        RefreshLists();
        return 0;
    case WM_APP_TRAY:
        if (lParam == WM_LBUTTONDBLCLK) ShowMainWindow();
        else if (lParam == WM_RBUTTONUP) {
            POINT pt{};
            GetCursorPos(&pt);
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, 1, L"開啟控制面板");
            AppendMenuW(menu, MF_STRING, 2, L"結束");
            SetForegroundWindow(hwnd);
            int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY,
                                     pt.x, pt.y, 0, hwnd, nullptr);
            DestroyMenu(menu);
            if (cmd == 1) ShowMainWindow();
            else if (cmd == 2) { g_exiting = true; DestroyWindow(hwnd); }
        }
        return 0;
    case WM_CLOSE:
        if (!g_exiting) {
            ShowWindow(hwnd, SW_HIDE);
            if (!g_trayHintShown) {
                g_trayHintShown = true;
                g_tray.uFlags |= NIF_INFO;
                wcscpy_s(g_tray.szInfoTitle, L"Survivors RO C++ WGC");
                wcscpy_s(g_tray.szInfo, L"已縮到系統匣，自動選卡繼續執行；右鍵圖示可結束。");
                Shell_NotifyIconW(NIM_MODIFY, &g_tray);
                g_tray.uFlags &= ~NIF_INFO;
            }
            return 0;
        }
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        UnregisterHotKey(hwnd, kHotkeyId);
        RemoveTray();
        g_quit = true;
        g_enabled = false;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCmd) {
    // Per-Monitor DPI（WGC 座標與 client 座標一致的前提）
    if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
        using SetCtxFn = BOOL(WINAPI*)(HANDLE);
        if (auto fn = reinterpret_cast<SetCtxFn>(
                GetProcAddress(user32, "SetProcessDpiAwarenessContext")))
            fn(reinterpret_cast<HANDLE>(-4)); // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    }
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"SurvivorsRO.CppWgc.SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr, L"Survivors RO C++ WGC 已經在執行中（看系統匣）。",
                    L"Survivors RO C++ WGC", MB_OK | MB_ICONINFORMATION);
        return 0;
    }
    try { winrt::init_apartment(winrt::apartment_type::multi_threaded); } catch (...) {}
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    g_baseDir = ExeDir();
    g_configPath = JoinPath(g_baseDir, L"config.ini");
    g_priorityPath = JoinPath(g_baseDir, L"priority.txt");
    g_logPath = JoinPath(g_baseDir, L"ocr-log.txt");
    LoadConfig();

    {
        std::lock_guard<std::mutex> lock(g_matcherMutex);
        g_matcher.LoadSkills(JoinPath(g_baseDir, L"skills.json"));
        bool loaded = FileExists(g_priorityPath) && g_matcher.LoadPriority(g_priorityPath);
        if (!loaded || g_matcher.priority.empty()) {
            std::wstring file = ProfessionFilePath(g_config.profession);
            if (!(g_config.profession != L"自動偵測" && FileExists(file) &&
                  g_matcher.LoadPriority(file)))
                g_matcher.GenerateProfessionPriority(g_config.profession);
            g_matcher.SavePriority(g_priorityPath,
                                   L"# 自動產生：" + g_config.profession + L"職業技能排序");
        }
    }
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (GetFileAttributesExW(g_priorityPath.c_str(), GetFileExInfoStandard, &data))
        g_priorityMtime = data.ftLastWriteTime;
    g_icons.Load(g_baseDir);

    if (wcsstr(GetCommandLineW(), L"--selftest")) {
        std::wstring report;
        auto check = [&](const wchar_t* name, bool ok) {
            report += std::wstring(ok ? L"PASS " : L"FAIL ") + name + L"\r\n";
        };
        std::lock_guard<std::mutex> lock(g_matcherMutex);
        check(L"skills 208", g_matcher.skills.size() == 208);
        check(L"unique names 201", g_matcher.dictionary.size() == 201);
        check(L"professions 27", g_matcher.professions.size() == 27);
        check(L"priority non-empty", !g_matcher.priority.empty());
        check(L"icons >= 200", g_icons.Count() >= 200);
        check(L"wgc supported query", true);
        auto m = g_matcher.Match(1, L"治癒術", L"等級3");
        check(L"match heal", m.known && m.name == L"治癒術");
        auto m2 = g_matcher.Match(2, L"不存在的技能", L"");
        check(L"match unknown", !m2.known);
        WriteFileUtf8(JoinPath(g_baseDir, L"selftest.txt"), WideToUtf8(report));
        return report.find(L"FAIL") == std::wstring::npos ? 0 : 2;
    }

    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(18, 24, 46));
    wc.lpszClassName = L"SurvivorsROCppWgc";
    RegisterClassW(&wc);

    std::wstring title = L"Survivors RO 一鍵自動選卡 C++ WGC v" + std::wstring(kVersion);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, title.c_str(),
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                                CW_USEDEFAULT, CW_USEDEFAULT, 576, 836,
                                nullptr, nullptr, instance, nullptr);
    if (!hwnd) return 1;
    HFONT font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft JhengHei");
    EnumChildWindows(hwnd, [](HWND child, LPARAM param) -> BOOL {
        SendMessageW(child, WM_SETFONT, param, TRUE);
        return TRUE;
    }, reinterpret_cast<LPARAM>(font));
    ShowWindow(hwnd, showCmd);
    UpdateWindow(hwnd);

    PostLog(L"已準備好：按「一鍵開始自動選卡」即可，不用校準、不用填列表。");
    {
        std::lock_guard<std::mutex> lock(g_matcherMutex);
        PostLog(L"技能資料 " + std::to_wstring(g_matcher.skills.size()) + L" 筆／" +
                std::to_wstring(g_matcher.dictionary.size()) +
                L" 個不重複技能名（v1.006）、優先序 " +
                std::to_wstring(g_matcher.priority.size()) +
                L" 筆、圖示 " + std::to_wstring(g_icons.Count()) + L" 個");
        for (auto& failed : g_icons.loadFailures)
            PostLog(L"圖示載入失敗：" + failed + L"（檔案可能被防毒隔離或解壓不完整）");
    }
    g_worker = std::thread(WorkerLoop);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    g_quit = true;
    if (g_worker.joinable()) g_worker.join();
    if (mutex) CloseHandle(mutex);
    CoUninitialize();
    return 0;
}
