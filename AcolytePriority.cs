// Survivors RO 全部職業選卡優先順序
// 資料來源：survivorsro.com/compartido/datos.js 的 CLASSES（21 職業 × 6 技能）與 PASS（通用 9 個）
// 職業技能與通用技能擺在同一個清單排序，越上面越優先，可拖曳調整。
using System.Collections.Generic;
using System.Linq;

public static class AcolytePriority
{
    public static ClassInfo CurrentClass { get; private set; } =
        ClassData.Classes.First(c => c.Id == "acolito");

    // 通用技能（圖示 ID）與預設穿插位置
    private static readonly string[] Generic =
        { "oride", "pas_cel", "pas_amp", "pas_let", "pas_imp", "magnifier", "pas_agi", "pas_vit", "pas_reg" };

    public static readonly List<string> Order = new();
    public static readonly Dictionary<string, string> Names = new();
    public static readonly Dictionary<string, string> Types = new();

    static AcolytePriority() => SetClass(CurrentClass);

    public static void SetClass(ClassInfo cls)
    {
        CurrentClass = cls;
        Order.Clear(); Names.Clear(); Types.Clear();
        foreach (var kv in ClassData.SkillNames) Names[kv.Key] = kv.Value;
        foreach (var kv in ClassData.SkillTypes) Types[kv.Key] = kv.Value;
        // 通用技能名稱/類型
        Names["oride"] = "力量"; Types["oride"] = "傷害 +12%";
        Names["pas_cel"] = "冷卻"; Types["pas_cel"] = "冷卻 -6%";
        Names["pas_amp"] = "範圍"; Types["pas_amp"] = "範圍 +6%";
        Names["pas_let"] = "致命"; Types["pas_let"] = "暴擊";
        Names["pas_imp"] = "疾攻"; Types["pas_imp"] = "攻速 +5%";
        Names["magnifier"] = "磁鐵"; Types["magnifier"] = "磁鐵";
        Names["pas_agi"] = "敏捷"; Types["pas_agi"] = "移速 +8%";
        Names["pas_vit"] = "體力"; Types["pas_vit"] = "生命 +6%";
        Names["pas_reg"] = "恢復"; Types["pas_reg"] = "回復";
        // Acolyte 中文名
        Names["al_heal"] = "治癒術"; Names["al_ruwach"] = "光獵";
        Names["al_blessing"] = "天使之賜福"; Names["al_holywater"] = "天使之淚";

        if (cls.Id == "acolito")
        {
            Order.AddRange(new[]
            {
                "al_holylight", "oride", "al_holywater", "pas_cel", "al_ruwach",
                "al_blessing", "pas_amp", "al_heal", "pas_let", "al_warp",
                "pas_imp", "magnifier", "pas_agi", "pas_vit", "pas_reg",
            });
        }
        else
        {
            // 預設：職業技能依 JS 順序與通用穿插，可拖曳調整
            var s = cls.SkillIcons;
            Order.AddRange(new[]
            {
                s[0], "oride", s[1], "pas_cel", s[2], "pas_amp", s[3],
                "pas_let", s[4], "pas_imp", "magnifier", s[5],
                "pas_agi", "pas_vit", "pas_reg",
            });
        }
    }

    public static bool IsClassSkill(string id) => CurrentClass.SkillIcons.Contains(id);

    public static int RankOf(string id)
    {
        int i = Order.IndexOf(id);
        return i < 0 ? int.MaxValue : i;
    }

    public static IEnumerable<string> WantedIds => Order;

    public static int ChooseBest(IEnumerable<CardHit> hits)
    {
        var best = hits
            .Where(h => Order.Contains(h.SkillId))
            .OrderBy(h => RankOf(h.SkillId))
            .FirstOrDefault();
        return best?.Slot ?? -1;
    }
}
