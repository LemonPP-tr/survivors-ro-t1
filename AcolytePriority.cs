// Survivors RO 服事（Acólito）選卡優先順序
// 資料來源：survivorsro.com/compartido/datos.js 的 CLASSES.acolito.skills 與 PASS
//
// 服事 6 技能：heal / holylight / ruwach / blessing / pneuma(Aqua Benedicta) / warp
// 通用被動 9 個：vit / agi / fue / cel / imp / let / amp / ima / reg
// （con 專注、robo 吸血在 datos.js 裡 off:true，目前停用，不列入）
//
// 用法：把下面清單由上到下當優先順序，偵測到三格後選排名最前面的那格。
// 想調整強弱判斷，直接上下移動那一行即可，不用改邏輯。
// 注意：圖示分不出「新技能」還是「升級」，這版只依圖示排序。

using System.Collections.Generic;
using System.Linq;

public static class AcolytePriority
{
    // 圖示 ID（ro_icon 檔名）依優先順序排列
    public static readonly List<string> Order = new()
    {
        "al_holylight", // 1  Holy Light：主輸出，3 秒冷卻，Lv2 三道雷、Lv4 六道
        "oride",        // 2  力量 fue：總傷害 +12%，通用被動裡最直接
        "al_holywater", // 3  天使之淚 pneuma：範圍傷害+緩速，Lv3 水窪還能回血
        "pas_cel",      // 4  冷卻 cel：技能冷卻 -6%，服事技能多、冷卻長
        "al_ruwach",    // 5  光獵 ruwach：環繞火焰，被標記怪多受 15% 傷害
        "al_blessing",  // 6  天使之賜福 blessing：傷害 +15% 起跳，Lv3 全隊
        "pas_amp",      // 7  範圍 amp：攻擊範圍 +6%，服事多數技能吃範圍
        "al_heal",      // 8  治癒術 heal：回血+傷害，組隊價值更高可往前移
        "pas_let",      // 9  致命 let：暴擊傷害/機率，有暴擊裝再往前移
        "al_warp",      // 10 Warp Portal：聚怪/逃生，輸出最低
        "pas_imp",      // 11 疾攻 imp：普攻速度 +5%，服事普攻弱
        "magnifier",    // 12 磁鐵 ima：撿 EXP 半徑，前期升級快、後期沒用
        "pas_agi",      // 13 敏捷 agi：移動速度 +8%，走位用
        "pas_vit",      // 14 體力 vit：最大 HP +6%
        "pas_reg",      // 15 恢復 reg：每秒回血，效益最低
    };

    public static int RankOf(string id)
    {
        int i = Order.IndexOf(id);
        return i < 0 ? int.MaxValue : i;
    }

    public static readonly Dictionary<string, string> Names = new()
    {
        ["al_holylight"] = "Holy Light", ["oride"] = "力量", ["al_holywater"] = "天使之淚",
        ["pas_cel"] = "冷卻", ["al_ruwach"] = "光獵", ["al_blessing"] = "天使之賜福",
        ["pas_amp"] = "範圍", ["al_heal"] = "治癒術", ["pas_let"] = "致命",
        ["al_warp"] = "Warp Portal", ["pas_imp"] = "疾攻", ["magnifier"] = "磁鐵",
        ["pas_agi"] = "敏捷", ["pas_vit"] = "體力", ["pas_reg"] = "恢復",
    };

    /// <summary>給 CardSlotDetector 用：只比對這 15 張圖，不要比全部 360 張。</summary>

    // 技能類型（依 datos.js 的 pas 標籤與效果）：傷害/範圍/詠唱/冷卻 = 吃對應通用被動
    public static readonly Dictionary<string, string> Types = new()
    {
        ["al_holylight"] = "傷害・範圍・詠唱・冷卻",
        ["al_holywater"] = "傷害・範圍・冷卻・緩速",
        ["al_ruwach"] = "被動・傷害・範圍・標記",
        ["al_blessing"] = "增益・詠唱・冷卻",
        ["al_heal"] = "治療・傷害・範圍・詠唱・冷卻",
        ["al_warp"] = "控制・傷害・範圍・詠唱・冷卻",
        ["oride"] = "傷害 +12%",
        ["pas_cel"] = "冷卻 -6%",
        ["pas_amp"] = "範圍 +6%",
        ["pas_let"] = "暴擊",
        ["pas_imp"] = "攻速 +5%",
        ["magnifier"] = "磁鐵",
        ["pas_agi"] = "移速 +8%",
        ["pas_vit"] = "生命 +6%",
        ["pas_reg"] = "回復",
    };

    public static IEnumerable<string> WantedIds => Order;

    /// <summary>三格偵測結果進來，回傳應該選第幾格（1 起算）；沒偵測到回傳 -1。</summary>
    public static int ChooseBest(IEnumerable<CardHit> hits)
    {
        var best = hits
            .Where(h => Order.Contains(h.SkillId))
            .OrderBy(h => RankOf(h.SkillId))
            .FirstOrDefault();
        return best?.Slot ?? -1;
    }
}

// 使用範例：
// var detector = new CardSlotDetector(@"icons\ro_icon", AcolytePriority.WantedIds);
// var hits = detector.DetectInViewport(screen, new Rect(0, 118, 1919, 925));
// int slot = AcolytePriority.ChooseBest(hits);
// if (slot > 0) Console.WriteLine($"選第 {slot} 格，按鍵 {slot}");
