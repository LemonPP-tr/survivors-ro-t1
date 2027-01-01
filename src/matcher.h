#pragma once
#include "image.h"
#include <unordered_map>
#include <unordered_set>

struct SkillInfo {
    std::wstring zh, en, type, cls, id;
};

struct CardMatch {
    int index = 0;              // 1..3
    std::wstring rawText;       // OCR 原文（卡名區）
    std::wstring levelRaw;      // OCR 原文（等級區）
    std::wstring levelText;     // 解析後等級
    std::wstring name;          // 辨識出的技能名
    int rank = 9999;            // 優先序名次（1 起）
    bool known = false;
    bool inPriority = false;
    bool banish = false;
    bool isNew = false;         // 新技能/新被動（填滿用）
    std::wstring matchKind;     // exact / fuzzy / icon / none
    std::wstring iconName;
    double iconScore = 0, iconSecond = 0;
};

// 從 JSON 文字中依序抽出物件的指定字串欄位（skills.json / icons.json 專用簡易解析）
// 每筆以 anchorKey（"zh"）開頭，之後到下一筆 anchor 前找其他 key。
inline std::vector<std::unordered_map<std::string, std::wstring>>
ParseJsonObjects(const std::string& json, const std::vector<std::string>& keys) {
    std::vector<std::unordered_map<std::string, std::wstring>> result;
    auto findValue = [&](size_t from, size_t limit, const std::string& key,
                         std::wstring& value, size_t& valueEnd) -> bool {
        std::string pat = "\"" + key + "\"";
        size_t p = json.find(pat, from);
        if (p == std::string::npos || p >= limit) return false;
        size_t colon = json.find(':', p + pat.size());
        if (colon == std::string::npos || colon >= limit) return false;
        size_t q1 = json.find('"', colon);
        if (q1 == std::string::npos || q1 >= limit) return false;
        std::string raw;
        size_t i = q1 + 1;
        for (; i < json.size() && json[i] != '"'; ++i) {
            if (json[i] == '\\' && i + 1 < json.size()) { raw.push_back(json[i + 1]); ++i; }
            else raw.push_back(json[i]);
        }
        value = Utf8ToWide(raw);
        valueEnd = i;
        return true;
    };
    size_t pos = 0;
    while (true) {
        std::wstring anchor; size_t anchorEnd = 0;
        if (!findValue(pos, json.size(), keys[0], anchor, anchorEnd)) break;
        // 下一筆 anchor 的位置當作本筆範圍上限
        std::wstring next; size_t nextEnd = 0;
        size_t limit = json.size();
        std::string pat = "\"" + keys[0] + "\"";
        size_t np = json.find(pat, anchorEnd);
        if (np != std::string::npos) limit = np;
        std::unordered_map<std::string, std::wstring> obj;
        obj[keys[0]] = anchor;
        for (size_t k = 1; k < keys.size(); ++k) {
            std::wstring v; size_t ve = 0;
            if (findValue(anchorEnd, limit, keys[k], v, ve)) obj[keys[k]] = v;
        }
        result.push_back(std::move(obj));
        pos = anchorEnd;
        (void)next; (void)nextEnd;
    }
    return result;
}

class SkillMatcher {
public:
    std::vector<SkillInfo> skills;                 // skills.json 全部
    std::vector<std::wstring> professions;         // 27 職業（出現順序）
    std::vector<std::wstring> priority;            // 目前優先序
    std::vector<std::wstring> testZone;            // 測試區（不參與選卡，v1.006 刪除功能）
    std::vector<std::wstring> dictionary;          // 全部技能名（辨識用）
    std::wstring banishName;                       // 放逐技能（只有 1 個）

    bool LoadSkills(const std::wstring& path) {
        std::string json;
        if (!ReadFileUtf8(path, json)) return false;
        skills.clear(); professions.clear(); dictionary.clear();
        for (auto& o : ParseJsonObjects(json, {"zh", "en", "type", "cls", "id"})) {
            SkillInfo s; s.zh = o["zh"]; s.en = o["en"]; s.type = o["type"];
            s.cls = o["cls"]; s.id = o["id"];
            if (s.zh.empty()) continue;
            skills.push_back(s);
            if (std::find(dictionary.begin(), dictionary.end(), s.zh) == dictionary.end())
                dictionary.push_back(s.zh);
            if (s.cls != L"通用" && s.cls != L"進階" &&
                s.cls.find(L"滿等") == std::wstring::npos &&
                std::find(professions.begin(), professions.end(), s.cls) == professions.end())
                professions.push_back(s.cls);
        }
        return !skills.empty();
    }

    // priority.txt 格式：一行一個技能名，越上面越優先
    //   !技能名        = 放逐
    //   # 測試區 之後  = 測試區（不參與選卡）
    //   # 開頭         = 註解
    bool LoadPriority(const std::wstring& path) {
        std::string text;
        if (!ReadFileUtf8(path, text)) return false;
        priority.clear(); testZone.clear(); banishName.clear();
        bool inTest = false;
        for (auto& raw : SplitLines(text)) {
            std::wstring line = Trim(raw);
            if (line.empty()) continue;
            if (line[0] == L'#') {
                if (line.find(L"測試區") != std::wstring::npos) inTest = true;
                continue;
            }
            if (line[0] == L'!') { banishName = Trim(line.substr(1)); continue; }
            auto& target = inTest ? testZone : priority;
            if (std::find(target.begin(), target.end(), line) == target.end())
                target.push_back(line);
        }
        return true;
    }

    bool SavePriority(const std::wstring& path, const std::wstring& header) const {
        std::string out = WideToUtf8(header) + "\n";
        if (!banishName.empty()) out += "!" + WideToUtf8(banishName) + "\n";
        for (auto& n : priority) out += WideToUtf8(n) + "\n";
        if (!testZone.empty()) {
            out += "# 測試區（不參與選卡）\n";
            for (auto& n : testZone) out += WideToUtf8(n) + "\n";
        }
        return WriteFileUtf8(path, out);
    }

    // 匯入插件匯出的 TXT（JSON 含 zh/banished）或純文字一行一名；同 C# 版
    bool ImportPriority(const std::wstring& sourcePath, const std::wstring& priorityPath,
                        int& count, std::wstring& banish) {
        count = 0; banish.clear();
        std::string content;
        if (!ReadFileUtf8(sourcePath, content)) return false;
        std::vector<std::wstring> names;
        for (auto& o : ParseJsonObjects(content, {"zh"})) {
            std::wstring name = Trim(o["zh"]);
            if (name.empty() || std::find(names.begin(), names.end(), name) != names.end())
                continue;
            names.push_back(name);
        }
        // banished 標記：在每個 zh 之後 300 字內找 "banished": true
        if (!names.empty()) {
            size_t pos = 0;
            while (true) {
                size_t p = content.find("\"zh\"", pos);
                if (p == std::string::npos) break;
                size_t q1 = content.find('"', content.find(':', p) + 1);
                size_t q2 = q1 == std::string::npos ? q1 : content.find('"', q1 + 1);
                if (q1 == std::string::npos || q2 == std::string::npos) break;
                std::wstring name = Utf8ToWide(content.substr(q1 + 1, q2 - q1 - 1));
                std::string tail = content.substr(p, std::min<size_t>(300, content.size() - p));
                if (tail.find("\"banished\": true") != std::string::npos ||
                    tail.find("\"banished\":true") != std::string::npos)
                    banish = name;
                pos = q2;
            }
        } else {
            bool inTest = false;
            testZone.clear();
            for (auto& raw : SplitLines(content)) {
                std::wstring line = Trim(raw);
                if (line.empty()) continue;
                if (line[0] == L'#') {
                    if (line.find(L"測試區") != std::wstring::npos) inTest = true;
                    continue;
                }
                if (line[0] == L'!') { banish = Trim(line.substr(1)); continue; }
                if (inTest) {
                    if (std::find(testZone.begin(), testZone.end(), line) == testZone.end())
                        testZone.push_back(line);
                } else if (std::find(names.begin(), names.end(), line) == names.end()) {
                    names.push_back(line);
                }
            }
        }
        if (names.empty()) return false;
        priority = names;
        banishName = banish;
        count = (int)names.size();
        SavePriority(priorityPath, L"# 由插件匯入，共 " + std::to_wstring(count) +
                                       L" 筆，越上面越優先");
        return true;
    }

    // 分類標籤：職業技能／通用技能／進階技能（測試）
    std::wstring CategoryOf(const std::wstring& name,
                            const std::wstring& profession) const {
        const SkillInfo* best = nullptr;
        for (auto& s : skills) {
            if (s.zh != name) continue;
            if (s.cls == profession) { best = &s; break; }
            if (!best) best = &s;
            else if (best->cls == L"進階" && s.cls != L"進階") best = &s;
        }
        if (!best) return L"通用技能";
        if (best->cls == L"進階") return L"進階技能（測試）";
        if (best->cls == L"通用" ||
            best->cls.find(L"滿等") != std::wstring::npos)
            return L"通用技能";
        return L"職業技能";
    }

    // 依職業產生預設優先序：職業技能 → 通用 → 滿等通用；
    // 進階技能與專注/吸血進測試區（不參與選卡）
    void GenerateProfessionPriority(const std::wstring& profession) {
        priority.clear(); testZone.clear(); banishName.clear();
        auto addGroup = [&](auto pred) {
            for (auto& s : skills) {
                if (s.zh == L"專注" || s.zh == L"吸血") continue;
                if (pred(s) && std::find(priority.begin(), priority.end(), s.zh) == priority.end())
                    priority.push_back(s.zh);
            }
        };
        if (profession != L"自動偵測")
            addGroup([&](const SkillInfo& s) { return s.cls == profession; });
        addGroup([](const SkillInfo& s) { return s.cls == L"通用"; });
        addGroup([](const SkillInfo& s) { return s.cls.find(L"滿等") != std::wstring::npos; });
        if (profession == L"自動偵測")
            addGroup([](const SkillInfo& s) {
                return s.cls != L"進階" && s.cls != L"通用" &&
                       s.cls.find(L"滿等") == std::wstring::npos;
            });
        testZone = {L"專注", L"吸血"};
        for (auto& s : skills)
            if (s.cls == L"進階" &&
                std::find(testZone.begin(), testZone.end(), s.zh) == testZone.end())
                testZone.push_back(s.zh);
    }

    CardMatch Match(int index, const std::wstring& rawText, const std::wstring& levelRaw) const {
        CardMatch r;
        r.index = index; r.rawText = rawText; r.levelRaw = levelRaw;
        r.levelText = ParseLevel(levelRaw);
        r.isNew = levelRaw.find(L"新技能") != std::wstring::npos ||
                  levelRaw.find(L"尚未習得") != std::wstring::npos ||
                  levelRaw.find(L"新被動") != std::wstring::npos;
        std::wstring text = NormalizeName(rawText);
        if (text.empty()) { r.matchKind = L"none"; return r; }

        std::vector<std::wstring> candidates;
        auto addCand = [&](const std::wstring& n) {
            if (std::find(candidates.begin(), candidates.end(), n) == candidates.end())
                candidates.push_back(n);
        };
        for (auto& n : priority) addCand(n);
        for (auto& n : dictionary) addCand(n);
        if (!banishName.empty()) addCand(banishName);

        // 最長子字串命中（OCR 文字包含完整技能名）
        std::wstring bestSub;
        for (auto& name : candidates) {
            std::wstring norm = NormalizeName(name);
            if (!norm.empty() && text.find(norm) != std::wstring::npos &&
                norm.size() > NormalizeName(bestSub).size())
                bestSub = name;
        }
        if (!bestSub.empty()) { Fill(r, bestSub, L"exact"); return r; }

        // 模糊比對：編輯距離 <=1 且唯一最佳；2 字名需至少一字相同（同 C# 版）
        std::wstring bestName;
        int bestDist = 99, secondDist = 99;
        for (auto& name : candidates) {
            std::wstring norm = NormalizeName(name);
            if (norm.size() < 2) continue;
            int d = EditDistance(text, norm);
            if (d < bestDist) { secondDist = bestDist; bestDist = d; bestName = name; }
            else if (d < secondDist) secondDist = d;
        }
        bool unique = !bestName.empty() && secondDist > bestDist;
        bool shortOk = false;
        if (!bestName.empty() && NormalizeName(bestName).size() == 2 && text.size() == 2) {
            std::wstring norm = NormalizeName(bestName);
            shortOk = text[0] == norm[0] || text[1] == norm[1];
        }
        if (unique && bestDist <= 1 && (NormalizeName(bestName).size() >= 3 || shortOk))
            Fill(r, bestName, L"fuzzy");
        else
            r.matchKind = L"none";
        return r;
    }

    CardMatch MatchByName(int index, const std::wstring& name, const std::wstring& rawText,
                          const std::wstring& levelRaw, const std::wstring& kind) const {
        CardMatch r;
        r.index = index; r.rawText = rawText; r.levelRaw = levelRaw;
        r.levelText = ParseLevel(levelRaw);
        r.isNew = levelRaw.find(L"新技能") != std::wstring::npos ||
                  levelRaw.find(L"尚未習得") != std::wstring::npos ||
                  levelRaw.find(L"新被動") != std::wstring::npos;
        Fill(r, name, kind);
        return r;
    }

    static std::wstring ParseLevel(const std::wstring& raw) {
        if (raw.empty()) return {};
        std::vector<std::wstring> numbers;
        size_t pos = 0;
        while (true) {
            size_t p = raw.find(L"等級", pos);
            if (p == std::wstring::npos) break;
            size_t i = p + 2;
            while (i < raw.size() && (raw[i] == L' ' || raw[i] == 0x3000)) ++i;
            std::wstring num;
            while (i < raw.size() && raw[i] >= L'0' && raw[i] <= L'9') num.push_back(raw[i++]);
            if (!num.empty()) numbers.push_back(num);
            pos = p + 2;
        }
        bool isMax = raw.find(L"MAX") != std::wstring::npos ||
                     raw.find(L"max") != std::wstring::npos;
        if (raw.find(L"尚未習得") != std::wstring::npos ||
            raw.find(L"新技能") != std::wstring::npos)
            return numbers.empty() ? L"新技能" : L"新技能→等級" + numbers[0];
        std::wstring suffix = isMax ? L" MAX" : L"";
        if (numbers.size() >= 2) return L"等級" + numbers[0] + L"→" + numbers[1] + suffix;
        if (numbers.size() == 1) return L"等級" + numbers[0] + suffix;
        if (isMax) return L"MAX";
        return raw;
    }

private:
    void Fill(CardMatch& r, const std::wstring& name, const std::wstring& kind) const {
        r.name = name; r.matchKind = kind; r.known = true;
        auto it = std::find(priority.begin(), priority.end(), name);
        r.inPriority = it != priority.end();
        r.rank = r.inPriority ? (int)(it - priority.begin()) + 1 : 9999;
        r.banish = !banishName.empty() && name == banishName;
    }
    static int EditDistance(const std::wstring& a, const std::wstring& b) {
        std::vector<int> prev(b.size() + 1), cur(b.size() + 1);
        for (size_t j = 0; j <= b.size(); ++j) prev[j] = (int)j;
        for (size_t i = 1; i <= a.size(); ++i) {
            cur[0] = (int)i;
            for (size_t j = 1; j <= b.size(); ++j) {
                int cost = a[i - 1] == b[j - 1] ? 0 : 1;
                cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + cost});
            }
            prev.swap(cur);
        }
        return prev[b.size()];
    }
};

// ---- 技能圖示比對（OCR 認不出時的補救，同 C# IconMatcher）----
struct IconScore { std::wstring name; double score = 0, second = 0; };

class IconMatcher {
public:
    int Count() const { return (int)icons_.size(); }
    std::vector<std::wstring> loadFailures;
    bool Load(const std::wstring& baseDir) {
        icons_.clear();
        loadFailures.clear();
        std::wstring dir = JoinPath(JoinPath(baseDir, L"assets"), L"icons");
        std::string json;
        if (!ReadFileUtf8(JoinPath(dir, L"icons.json"), json)) return false;
        for (auto& o : ParseJsonObjects(json, {"zh", "file"})) {
            if (o["zh"].empty() || o["file"].empty()) continue;
            Image img;
            if (LoadPng(JoinPath(dir, o["file"]), img))
                icons_.push_back({o["zh"], std::move(img)});
            else
                loadFailures.push_back(o["zh"] + L"(" + o["file"] + L")");
        }
        return !icons_.empty();
    }

    // nameRegion 為卡名區相對座標；圖示在卡名左側（C# 版量測值）
    IconScore Match(const Image& client, double regionRx, double regionRy) const {
        return MatchAt(client, (regionRx - 0.0254) * client.width,
                       (regionRy + 0.0176) * client.height,
                       client.width / 1912.0);
    }

    // 只跟候選池比對（官方 prioOn 的可選池概念：職業技能＋被動，
    // 約 17 張而非全部 208 張，快且不易誤認）
    IconScore MatchAtPool(const Image& client, double centerX, double centerY,
                          double scale,
                          const std::vector<std::wstring>& pool) const {
        IconScore result;
        if (client.Empty() || icons_.empty() || pool.empty()) return result;
        const int baseSizes[] = {24, 26, 28};
        const int offsets[] = {-4, -2, 0, 2, 4};
        for (const auto& entry : icons_) {
            if (std::find(pool.begin(), pool.end(), entry.name) == pool.end())
                continue;
            double best = 0;
            for (int baseSize : baseSizes) {
                int size = std::max(10, (int)std::round(baseSize * scale));
                const Image& resized = ResizedIcon(entry, size);
                for (int dx : offsets) for (int dy : offsets) {
                    int x = (int)std::round(centerX - size / 2.0 + dx * scale);
                    int y = (int)std::round(centerY - size / 2.0 + dy * scale);
                    if (x < 0 || y < 0 || x + size > client.width ||
                        y + size > client.height)
                        continue;
                    best = std::max(best, ScoreAt(client, resized, x, y));
                }
            }
            if (best > result.score) {
                result.second = result.score;
                result.score = best;
                result.name = entry.name;
            } else if (best > result.second) {
                result.second = best;
            }
        }
        return result;
    }

    IconScore MatchAt(const Image& client, double centerX, double centerY,
                      double scale) const {
        IconScore result;
        if (client.Empty() || icons_.empty()) return result;
        const int baseSizes[] = {24, 26, 28};
        const int offsets[] = {-4, -2, 0, 2, 4};
        for (const auto& entry : icons_) {
            double best = 0;
            for (int baseSize : baseSizes) {
                int size = std::max(10, (int)std::round(baseSize * scale));
                const Image& resized = ResizedIcon(entry, size);
                for (int dx : offsets) for (int dy : offsets) {
                    int x = (int)std::round(centerX - size / 2.0 + dx * scale);
                    int y = (int)std::round(centerY - size / 2.0 + dy * scale);
                    if (x < 0 || y < 0 || x + size > client.width || y + size > client.height)
                        continue;
                    best = std::max(best, ScoreAt(client, resized, x, y));
                }
            }
            if (best > result.score) {
                result.second = result.score; result.score = best; result.name = entry.name;
            } else if (best > result.second) {
                result.second = best;
            }
        }
        return result;
    }

private:
    struct Entry { std::wstring name; Image image; };
    std::vector<Entry> icons_;
    mutable std::unordered_map<long long, Image> resizedCache_;
    const Image& ResizedIcon(const Entry& entry, int size) const {
        long long key = ((long long)(&entry - icons_.data()) << 32) | (unsigned)size;
        auto it = resizedCache_.find(key);
        if (it != resizedCache_.end()) return it->second;
        return resizedCache_.emplace(key, ScaleNearest(entry.image, size, size))
            .first->second;
    }
    static double ScoreAt(const Image& client, const Image& icon, int startX, int startY) {
        double diff = 0; int count = 0;
        for (int y = 0; y < icon.height; ++y) {
            for (int x = 0; x < icon.width; ++x) {
                const uint8_t* s = icon.Px(x, y);       // BGRA
                if (s[3] < 128) continue;  // 只比圖示本體，背景圓框不算
                const uint8_t* a = client.Px(startX + x, startY + y);
                diff += std::abs(a[2] - s[2]) + std::abs(a[1] - s[1]) +
                        std::abs(a[0] - s[0]);
                ++count;
            }
        }
        return count == 0 ? 0 : 1 - (diff / count) / (255 * 3);
    }
};
