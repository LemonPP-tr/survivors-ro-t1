#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>
#include <cstdint>
#include <random>
#include <chrono>
#include <algorithm>
#include <cmath>

// ---- UTF-8 <-> UTF-16 ----
inline std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}
inline std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

// ---- 檔案（UTF-8 文字）----
inline bool ReadFileUtf8(const std::wstring& path, std::string& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || sz.QuadPart > 64 * 1024 * 1024) {
        CloseHandle(h); return false;
    }
    out.resize((size_t)sz.QuadPart);
    DWORD read = 0;
    bool ok = sz.QuadPart == 0 ||
              (ReadFile(h, out.data(), (DWORD)out.size(), &read, nullptr) && read == out.size());
    CloseHandle(h);
    if (ok && out.size() >= 3 && (unsigned char)out[0] == 0xEF &&
        (unsigned char)out[1] == 0xBB && (unsigned char)out[2] == 0xBF)
        out.erase(0, 3); // BOM
    return ok;
}
inline bool WriteFileBytes(const std::wstring& path, const void* data, size_t size) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = size == 0 || (WriteFile(h, data, (DWORD)size, &written, nullptr) && written == size);
    CloseHandle(h);
    return ok;
}
inline bool WriteFileUtf8(const std::wstring& path, const std::string& text) {
    return WriteFileBytes(path, text.data(), text.size());
}
inline bool AppendFileUtf8(const std::wstring& path, const std::string& text) {
    HANDLE h = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(h, text.data(), (DWORD)text.size(), &written, nullptr) != FALSE;
    CloseHandle(h);
    return ok;
}
inline bool FileExists(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
inline std::wstring ExeDir() {
    wchar_t buf[MAX_PATH * 2]{};
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
    std::wstring p(buf, n);
    size_t pos = p.find_last_of(L"\\/");
    return pos == std::wstring::npos ? L"." : p.substr(0, pos);
}
inline std::wstring JoinPath(const std::wstring& dir, const std::wstring& name) {
    if (dir.empty()) return name;
    wchar_t last = dir.back();
    return (last == L'\\' || last == L'/') ? dir + name : dir + L"\\" + name;
}

// ---- 字串 ----
inline std::wstring Trim(const std::wstring& s) {
    size_t b = 0, e = s.size();
    auto space = [](wchar_t c) { return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == 0x3000; };
    while (b < e && space(s[b])) ++b;
    while (e > b && space(s[e - 1])) --e;
    return s.substr(b, e - b);
}
inline std::vector<std::wstring> SplitLines(const std::string& utf8) {
    std::wstring w = Utf8ToWide(utf8);
    std::vector<std::wstring> lines;
    size_t start = 0;
    while (start <= w.size()) {
        size_t pos = w.find(L'\n', start);
        if (pos == std::wstring::npos) { lines.push_back(w.substr(start)); break; }
        lines.push_back(w.substr(start, pos - start));
        start = pos + 1;
    }
    return lines;
}
// 比對用正規化：去掉空白與標點，只留文字/數字（同 C# 版 Normalize）
inline std::wstring NormalizeName(const std::wstring& s) {
    std::wstring out;
    for (wchar_t c : s) {
        if ((c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') ||
            c >= 0x2E80) // CJK 等
            out.push_back(c);
    }
    return out;
}

// ---- 隨機 / 時間 ----
inline int RandInt(int lo, int hi) { // 含頭尾
    if (hi < lo) std::swap(lo, hi);
    static thread_local std::mt19937 rng(
        (unsigned)(std::chrono::steady_clock::now().time_since_epoch().count() ^
                   GetCurrentThreadId() * 2654435761u));
    return std::uniform_int_distribution<int>(lo, hi)(rng);
}
inline void SleepMs(int ms) { if (ms > 0) Sleep((DWORD)ms); }
inline std::wstring NowStamp(bool withDate) {
    SYSTEMTIME st{}; GetLocalTime(&st);
    wchar_t buf[64];
    if (withDate)
        swprintf_s(buf, L"%04d-%02d-%02d %02d:%02d:%02d", st.wYear, st.wMonth, st.wDay,
                   st.wHour, st.wMinute, st.wSecond);
    else
        swprintf_s(buf, L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
    return buf;
}
inline std::wstring NowFileStamp() {
    SYSTEMTIME st{}; GetLocalTime(&st);
    wchar_t buf[64];
    swprintf_s(buf, L"%04d%02d%02d-%02d%02d%02d", st.wYear, st.wMonth, st.wDay,
               st.wHour, st.wMinute, st.wSecond);
    return buf;
}

// ---- CRC32（PNG/ZIP 共用）----
inline uint32_t Crc32(const uint8_t* data, size_t size, uint32_t crc = 0) {
    static uint32_t table[256];
    static bool init = false;
    if (!init) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        init = true;
    }
    crc = ~crc;
    for (size_t i = 0; i < size; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}
