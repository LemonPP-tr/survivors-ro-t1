// Survivors RO 升級選卡：判斷想要的技能圖示在第幾格（1 = 最左邊）
// 需要 NuGet: OpenCvSharp4 + OpenCvSharp4.runtime.win
// 模板資料夾放剛抓的 ro_icon/*.png（檔名 = 技能 ID，例如 al_heal.png）
//
// 原理（已對照 escena.html）：
//   卡片寬 280、高 373、間距 22，整排置中；介面縮放 k = min(視窗寬/1280, 視窗高/720)
//   技能小圖示固定在卡片左上（left 7.27%、top 5.45%），顯示約 22*k px
//   所以不用全畫面找：先切出每一格的左上小區塊，在區塊內比對，
//   在哪一格的區塊找到，答案就是第幾格。卡片底部圓圈數字也是同一個編號，
//   之後按鍵盤 Digit1~Digit4 就能選。
//
// 已用使用者 1911x851 / 1916x848 / 1919x906 選卡截圖校準：
//   圖示中心 Y = 畫面高 * 0.300，X = 卡片左緣 + 35.8*k（誤差約 5px）
//   Lv2: al_blessing / al_ruwach / al_heal；Lv3: pas_let / pas_imp / pas_vit
//   Lv6: pas_imp / oride / al_holywater（注意：疾攻=pas_imp、力量=oride，不是 pas_agi/pas_fue）
//   遊玩中截圖（沙地）會讓亮色模板誤判，所以先用深藍圓圈做選卡畫面閘門，
//   比對模式用 TM_SQDIFF_NORMED + alpha mask，不要用 CCorrNormed。
// 全桌面截圖（1919x1079，含 Chrome 分頁/書籤列與工作列）校準：
//   遊戲畫面區約 Rect(0,118,1919,925)，圖示中心約 (442,395)/(830,395)/(1211,395)
//   Lv7: al_blessing / pas_reg / pas_vit。抓全桌面時先用 DetectInViewport 裁切，
//   或直接抓 Chrome 視窗的 client area；按 F11 真全螢幕時偏移為 0。

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using OpenCvSharp;
using Point = OpenCvSharp.Point; // 避免和 System.Drawing 衝突
using Size = OpenCvSharp.Size;

public record CardHit(int Slot, string SkillId, double Score, Point Center);

public class CardSlotDetector
{
    private readonly Dictionary<string, Mat> _templates = new(); // id -> BGRA 原圖 24x24

    public CardSlotDetector(string iconFolder, IEnumerable<string> wantedIds)
    {
        foreach (var id in wantedIds)
        {
            var path = Path.Combine(iconFolder, id + ".png");
            Mat m;
            if (File.Exists(path))
                m = Cv2.ImRead(path, ImreadModes.Unchanged); // 保留 alpha
            else if (EmbeddedIcons.Base64.TryGetValue(id, out var b64))
                m = Cv2.ImDecode(Convert.FromBase64String(b64), ImreadModes.Unchanged);
            else continue;
            if (!m.Empty()) _templates[id] = m;
        }
    }

    /// <summary>全桌面截圖時先裁出遊戲畫面區（不含瀏覽器 UI 與工作列）再辨識。</summary>
    public List<CardHit> DetectInViewport(Mat screen, Rect viewport, int cardCount = 3, double threshold = 0.16)
    {
        using var cropped = new Mat(screen, viewport);
        return Detect(cropped, cardCount, threshold);
    }

    /// <summary>screen = 遊戲畫面區截圖（BGR 或 BGRA 都可）；cardCount 通常 3，偶爾 4。</summary>
    public List<CardHit> Detect(Mat screen, int cardCount = 3, double threshold = 0.16) // SQDIFF_NORMED 越小越像
    {
        var hits = new List<CardHit>();
        double k = Math.Min(screen.Width / 1280.0, screen.Height / 720.0);
        double cardW = 280 * k, gap = 22 * k;
        double totalW = cardCount * cardW + (cardCount - 1) * gap;
        double firstLeft = (screen.Width - totalW) / 2.0;

        using var screenBgr = screen.Channels() == 4
            ? screen.CvtColor(ColorConversionCodes.BGRA2BGR)
            : screen.Clone();

        for (int slot = 0; slot < cardCount; slot++)
        {
            double cardLeft = firstLeft + slot * (cardW + gap);

            // 只切卡片左上圖示區：x 取卡片左邊 0~70*k，y 取畫面上半部寬鬆範圍
            // （卡片垂直位置會隨標題/計時條微動，x 分格才是關鍵）
            // 選卡畫面閘門：圖示圓圈上下兩點應為深藍 (約 RGB 30,42,76)；遊玩畫面是沙色，直接跳過
            double iconCx = cardLeft + 35.8 * k, iconCy = screen.Height * 0.300;
            if (!IsDarkBlue(screenBgr, iconCx, iconCy - 13 * k) ||
                !IsDarkBlue(screenBgr, iconCx, iconCy + 13 * k))
                continue;

            int rx = Math.Max(0, (int)(cardLeft - 4 * k));
            int rw = Math.Min(screen.Width - rx, (int)(76 * k));
            int ry = (int)(screen.Height * 0.24);
            int rh = (int)(screen.Height * 0.36) - ry;
            if (rw <= 10 || rh <= 10) continue;

            using var roi = new Mat(screenBgr, new Rect(rx, ry, rw, rh));

            CardHit? best = null;
            foreach (var (id, tpl) in _templates)
            {
                // 圖示實際顯示約 22*k px；多試幾個倍率容忍縮放誤差
                foreach (double s in new[] { 0.95, 1.05, 1.15, 1.25 }) // al_holywater 等圖顯示較大
                {
                    int size = Math.Max(8, (int)Math.Round(22.3 * k * s));
                    if (size >= roi.Width || size >= roi.Height) continue;

                    using var resized = new Mat();
                    Cv2.Resize(tpl, resized, new Size(size, size), 0, 0, InterpolationFlags.Linear);

                    Mat[] ch = Cv2.Split(resized);
                    using var tplBgr = new Mat();
                    Cv2.Merge(new[] { ch[0], ch[1], ch[2] }, tplBgr);
                    using var mask = ch.Length > 3 ? ch[3] : null; // 透明處不參與比對

                    using var result = new Mat();
                    if (mask != null)
                        Cv2.MatchTemplate(roi, tplBgr, result, TemplateMatchModes.SqDiffNormed, mask);
                    else
                        Cv2.MatchTemplate(roi, tplBgr, result, TemplateMatchModes.SqDiffNormed);

                    Cv2.MinMaxLoc(result, out double minVal, out _, out Point minLoc, out _); // SQDIFF 取最小值
                    foreach (var c in ch) c.Dispose();

                    if (minVal <= threshold && (best == null || minVal < best.Score))
                    {
                        var center = new Point(rx + minLoc.X + size / 2, ry + minLoc.Y + size / 2);
                        best = new CardHit(slot + 1, id, minVal, center);
                    }
                }
            }
            if (best != null) hits.Add(best);
        }
        return hits.OrderBy(h => h.Slot).ToList();
    }


    /// <summary>
    /// 自適應辨識：不寫死座標。先在全螢幕找卡片左上的深藍圖示圓圈，
    /// 找到同列 3~4 個圓圈後，依 X 排序就是第 1~4 格，再逐格比對圖示。
    /// 視窗大小、F11 全螢幕、書籤列開關、解析度不同都適用。
    /// 已用 1919x1079 全桌面與 1911x851 等截圖驗證，遊玩畫面不會誤判。
    /// </summary>
    public List<CardHit> DetectAdaptive(Mat screen, double threshold = 0.16)
    {
        using var bgr = screen.Channels() == 4
            ? screen.CvtColor(ColorConversionCodes.BGRA2BGR)
            : screen.Clone();

        // 深藍圓圈約 RGB(31,43,79) -> BGR 範圍
        using var mask = new Mat();
        Cv2.InRange(bgr, new Scalar(55, 25, 0), new Scalar(110, 65, 55), mask);
        Cv2.FindContours(mask, out Point[][] contours, out _,
            RetrievalModes.External, ContourApproximationModes.ApproxSimple);

        var cands = new List<(double Cx, double Cy, double D)>();
        foreach (var c in contours)
        {
            var r = Cv2.BoundingRect(c);
            double area = Cv2.ContourArea(c);
            double cx = r.X + r.Width / 2.0, cy = r.Y + r.Height / 2.0;
            if (r.Width is >= 18 and <= 90 && r.Height is >= 18 and <= 90 &&
                r.Width / (double)r.Height is > 0.7 and < 1.4 &&
                area > 150 && cy > screen.Height * 0.12 && cy < screen.Height * 0.60)
                cands.Add((cx, cy, (r.Width + r.Height) / 2.0));
        }

        // 找同列（Cy 接近）且數量 3~4 的那一列
        List<(double Cx, double Cy, double D)>? row = null;
        foreach (var seed in cands)
        {
            var same = cands.Where(c => Math.Abs(c.Cy - seed.Cy) < 12)
                            .OrderBy(c => c.Cx).ToList();
            // 去掉 X 太接近的重複框
            var dedup = new List<(double Cx, double Cy, double D)>();
            foreach (var c in same)
                if (dedup.Count == 0 || c.Cx - dedup[^1].Cx > 60) dedup.Add(c);
            if (dedup.Count is 3 or 4) { row = dedup; break; }
        }
        if (row == null) return new List<CardHit>();

        var hits = new List<CardHit>();
        for (int slot = 0; slot < row.Count; slot++)
        {
            var (cx, cy, d) = row[slot];
            int roiSize = (int)(d * 1.9);
            int rx = Math.Clamp((int)(cx - roiSize / 2), 0, Math.Max(0, bgr.Width - roiSize));
            int ry = Math.Clamp((int)(cy - roiSize / 2), 0, Math.Max(0, bgr.Height - roiSize));
            using var roi = new Mat(bgr, new Rect(rx, ry, roiSize, roiSize));

            CardHit? best = null;
            foreach (var (id, tpl) in _templates)
            {
                foreach (double s in new[] { 0.90, 1.0, 1.1, 1.2, 1.3 })
                {
                    int size = Math.Max(8, (int)Math.Round(d * 0.72 * s)); // 圖示約圓圈直徑 0.72 倍
                    if (size >= roi.Width || size >= roi.Height) continue;
                    using var resized = new Mat();
                    Cv2.Resize(tpl, resized, new Size(size, size), 0, 0, InterpolationFlags.Linear);
                    Mat[] ch = Cv2.Split(resized);
                    using var tplBgr = new Mat();
                    Cv2.Merge(new[] { ch[0], ch[1], ch[2] }, tplBgr);
                    using var m = ch.Length > 3 ? ch[3] : null;
                    using var result = new Mat();
                    if (m != null) Cv2.MatchTemplate(roi, tplBgr, result, TemplateMatchModes.SqDiffNormed, m);
                    else Cv2.MatchTemplate(roi, tplBgr, result, TemplateMatchModes.SqDiffNormed);
                    Cv2.MinMaxLoc(result, out double minVal, out _, out Point minLoc, out _);
                    foreach (var cc in ch) cc.Dispose();
                    if (minVal <= threshold && (best == null || minVal < best.Score))
                        best = new CardHit(slot + 1, id, minVal,
                            new Point(rx + minLoc.X + size / 2, ry + minLoc.Y + size / 2));
                }
            }
            if (best != null) hits.Add(best);
        }
        return hits;
    }

    private static bool IsDarkBlue(Mat bgr, double x, double y)
    {
        int xi = Math.Clamp((int)x, 0, bgr.Width - 1);
        int yi = Math.Clamp((int)y, 0, bgr.Height - 1);
        var px = bgr.At<Vec3b>(yi, xi); // B,G,R
        return px.Item2 < 60 && px.Item0 > px.Item2 + 25; // 深藍圓圈；沙地 R 遠大於 B
    }

    /// <summary>
    /// 如果你已經用全畫面比對拿到圖示中心 X，也可以直接換算格數，不必切 ROI。
    /// </summary>
    public static int SlotFromX(double centerX, int screenWidth, int screenHeight, int cardCount = 3)
    {
        double k = Math.Min(screenWidth / 1280.0, screenHeight / 720.0);
        double cardW = 280 * k, gap = 22 * k;
        double totalW = cardCount * cardW + (cardCount - 1) * gap;
        double firstLeft = (screenWidth - totalW) / 2.0;
        // 圖示中心約在卡片左邊 35.8*k 處，換算回卡片左緣再除以每格步距
        int slot = (int)Math.Round((centerX - 35.8 * k - firstLeft) / (cardW + gap));
        return Math.Clamp(slot + 1, 1, cardCount);
    }
}

// 使用範例：
// var wanted = new[] { "al_heal", "al_blessing", "pr_kyrie", "pas_imp", "oride" };
// var detector = new CardSlotDetector(@"icons\ro_icon", wanted);
// using var screen = CaptureGameWindow();          // 你自己的截圖函式
// var hits = detector.Detect(screen, cardCount: 3);
// foreach (var h in hits)
//     Console.WriteLine($"{h.SkillId} 在第 {h.Slot} 格，分數 {h.Score:F3}，按鍵 {h.Slot}");
