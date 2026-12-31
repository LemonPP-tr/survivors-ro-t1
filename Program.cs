// Survivors RO 職業選卡助手 GUI（單人版排序）
// 畫面自適應：自動找卡片圖示圓圈，視窗大小 / F11 / 書籤列都不用設定。
// 自動選卡：按英文鍵盤上方數字鍵 1~4，按鍵前自動把遊戲視窗切到前景。
// 排序：職業技能 6 個＋通用技能 9 個擺在同一個清單，可拖曳排序，名稱後標【職業】/【通用】。

using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows.Forms;
using OpenCvSharp;

static class Program
{
    [STAThread] // 拖曳排序 (DragDrop/OLE) 需要 STA 執行緒
    static void Main()
    {
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        Application.Run(new MainForm());
    }
}

class MainForm : Form
{
    private static readonly Color Bg = Color.FromArgb(24, 28, 38);
    private static readonly Color Panel = Color.FromArgb(34, 40, 54);
    private static readonly Color Panel2 = Color.FromArgb(42, 49, 66);
    private static readonly Color Gold = Color.FromArgb(212, 169, 78);
    private static readonly Color TextMain = Color.FromArgb(236, 238, 244);
    private static readonly Color TextMuted = Color.FromArgb(150, 158, 175);
    private static readonly Color Green = Color.FromArgb(64, 170, 105);

    private CardSlotDetector _detector;
    private readonly WgcCapture _wgc = new();
    private readonly Dictionary<string, Image> _icons = new();
    private readonly System.Windows.Forms.Timer _timer = new() { Interval = 300 };
    private readonly Label _status = new();
    private readonly Label _pick = new();
    private readonly Button _toggle = new();
    private readonly CheckBox _auto = new();
    private readonly ListBox _priorityList = new();
    private readonly Panel[] _slotPanels = new Panel[3];
    private readonly Label[] _slotLabels = new Label[3];
    private bool _running;
    private int _stableSlot = -1, _stableCount;
    private DateTime _lastPress = DateTime.MinValue;

    public MainForm()
    {
        Text = "職業選卡助手";
        Size = new System.Drawing.Size(920, 820);
        MinimumSize = new System.Drawing.Size(920, 820);
        StartPosition = FormStartPosition.CenterScreen;
        BackColor = Bg;
        ForeColor = TextMain;
        Font = new Font("Microsoft JhengHei UI", 10);

        string iconFolder = Path.Combine(AppContext.BaseDirectory, "icons", "ro_icon");
        if (!Directory.Exists(iconFolder)) iconFolder = Path.Combine("icons", "ro_icon");
        _detector = new CardSlotDetector(iconFolder, AcolytePriority.WantedIds);
        foreach (string id in EmbeddedIcons.Base64.Keys)
        {
            string path = Path.Combine(iconFolder, id + ".png");
            if (File.Exists(path)) _icons[id] = Image.FromFile(path);
            else if (EmbeddedIcons.Base64.TryGetValue(id, out var b64))
                _icons[id] = Image.FromStream(new MemoryStream(Convert.FromBase64String(b64)));
        }

        var title = new Label
        {
            Text = "✦ 職業選卡助手",
            Font = new Font("Microsoft JhengHei UI", 20, FontStyle.Bold),
            ForeColor = Gold,
            Location = new System.Drawing.Point(24, 16),
            AutoSize = true,
        };
        var subtitle = new Label
        {
            Text = "單人排序・畫面自適應・自動辨識第幾格",
            ForeColor = TextMuted,
            Location = new System.Drawing.Point(26, 54),
            AutoSize = true,
        };

        var classLabel2 = new Label
        {
            Text = "職業：",
            ForeColor = TextMain,
            Location = new System.Drawing.Point(330, 26),
            AutoSize = true,
        };
        var classBox = new ComboBox
        {
            Location = new System.Drawing.Point(380, 22),
            Size = new System.Drawing.Size(240, 28),
            DropDownStyle = ComboBoxStyle.DropDownList,
            BackColor = Panel,
            ForeColor = TextMain,
            Font = new Font("Microsoft JhengHei UI", 11),
        };
        foreach (var c in ClassData.Classes) classBox.Items.Add(c.Name);
        classBox.SelectedIndex = ClassData.Classes.FindIndex(c => c.Id == "acolito");
        classBox.SelectedIndexChanged += (_, _) =>
        {
            if (classBox.SelectedIndex < 0) return;
            AcolytePriority.SetClass(ClassData.Classes[classBox.SelectedIndex]);
            string folder = Path.Combine(AppContext.BaseDirectory, "icons", "ro_icon");
            _detector = new CardSlotDetector(folder, AcolytePriority.WantedIds);
            RefreshPriorityList();
            _status.Text = $"已切換職業：{AcolytePriority.CurrentClass.Name}";
        };
        Controls.Add(classLabel2);
        Controls.Add(classBox);

        _toggle.Text = "▶ 開始監控";
        _toggle.Font = new Font("Microsoft JhengHei UI", 11, FontStyle.Bold);
        _toggle.BackColor = Green;
        _toggle.ForeColor = Color.White;
        _toggle.FlatStyle = FlatStyle.Flat;
        _toggle.FlatAppearance.BorderSize = 0;
        _toggle.Location = new System.Drawing.Point(640, 22);
        _toggle.Size = new System.Drawing.Size(150, 42);
        _toggle.Cursor = Cursors.Hand;
        _toggle.Click += (_, _) => SetRunning(!_running);

        _auto.Text = "自動按數字鍵選卡";
        _auto.ForeColor = TextMain;
        _auto.Location = new System.Drawing.Point(640, 72);
        _auto.AutoSize = true;

        _status.Text = "尚未開始。遊戲開在主螢幕即可，視窗大小不用設定。";
        _status.ForeColor = TextMuted;
        _status.Location = new System.Drawing.Point(24, 86);
        _status.Size = new System.Drawing.Size(600, 24);

        // 三格卡片顯示區
        for (int i = 0; i < 3; i++)
        {
            var panel = new Panel
            {
                BackColor = Panel,
                Location = new System.Drawing.Point(24 + i * 292, 118),
                Size = new System.Drawing.Size(278, 92),
            };
            var label = new Label
            {
                Text = $"第 {i + 1} 格\n—",
                ForeColor = TextMuted,
                Font = new Font("Microsoft JhengHei UI", 11),
                Dock = DockStyle.Fill,
                TextAlign = ContentAlignment.MiddleCenter,
            };
            panel.Controls.Add(label);
            _slotPanels[i] = panel;
            _slotLabels[i] = label;
            Controls.Add(panel);
        }

        _pick.Text = "";
        _pick.Font = new Font("Microsoft JhengHei UI", 24, FontStyle.Bold);
        _pick.ForeColor = Gold;
        _pick.TextAlign = ContentAlignment.MiddleCenter;
        _pick.Location = new System.Drawing.Point(24, 218);
        _pick.Size = new System.Drawing.Size(856, 48);

        var listLabel = Header("⚔ 職業＋通用技能排列（15 個）", 24, 276);
        var hint = new Label
        {
            Text = "拖曳即可換順序，最上面權重最高、優先選",
            ForeColor = TextMuted,
            Location = new System.Drawing.Point(24, 302),
            AutoSize = true,
        };

        SetupList(_priorityList, new System.Drawing.Point(24, 328), new System.Drawing.Size(868, 450));
        RefreshPriorityList();
        EnableDragReorder(_priorityList);

        var footer = new Label
        {
            Text = "自動選卡使用英文鍵盤上方數字鍵 1~3，按鍵前會自動切換到遊戲視窗。",
            ForeColor = TextMuted,
            Location = new System.Drawing.Point(24, 788),
            AutoSize = true,
        };

        Controls.AddRange(new Control[]
            { title, subtitle, _toggle, _auto, _status, _pick, listLabel, hint, footer });
        _timer.Tick += (_, _) => Tick();
    }

    private Label Header(string text, int x, int y) => new()
    {
        Text = text,
        Font = new Font("Microsoft JhengHei UI", 12, FontStyle.Bold),
        ForeColor = Gold,
        Location = new System.Drawing.Point(x, y),
        AutoSize = true,
    };

    private void SetupList(ListBox box, System.Drawing.Point loc, System.Drawing.Size size)
    {
        box.Location = loc;
        box.Size = size;
        box.BackColor = Panel;
        box.ForeColor = TextMain;
        box.BorderStyle = BorderStyle.None;
        box.DrawMode = DrawMode.OwnerDrawFixed;
        box.ItemHeight = 30;
        box.IntegralHeight = false;
        box.DrawItem += (_, e) => DrawSkillItem(box, e);
        Controls.Add(box);
    }

    private void DrawSkillItem(ListBox box, DrawItemEventArgs e)
    {
        if (e.Index < 0) return;
        if (e.Index >= AcolytePriority.Order.Count) return;
        string id = AcolytePriority.Order[e.Index];
        bool selected = (e.State & DrawItemState.Selected) != 0;

        using (var bg = new SolidBrush(selected ? Panel2 : (e.Index % 2 == 0 ? Panel : Bg)))
            e.Graphics.FillRectangle(bg, e.Bounds);
        if (selected)
            using (var pen = new Pen(Gold, 2))
                e.Graphics.DrawRectangle(pen, e.Bounds.X + 1, e.Bounds.Y + 1, e.Bounds.Width - 3, e.Bounds.Height - 3);

        // 排名徽章
        var badge = new Rectangle(e.Bounds.X + 8, e.Bounds.Y + 3, 24, 24);
        using (var brush = new SolidBrush(e.Index == 0 ? Gold : Panel2))
            e.Graphics.FillEllipse(brush, badge);
        TextRenderer.DrawText(e.Graphics, (e.Index + 1).ToString(),
            new Font("Microsoft JhengHei UI", 10, FontStyle.Bold), badge,
            e.Index == 0 ? Bg : TextMuted,
            TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);

        // 技能圖示
        if (_icons.TryGetValue(id, out var icon))
        {
            e.Graphics.InterpolationMode = InterpolationMode.NearestNeighbor;
            e.Graphics.DrawImage(icon, e.Bounds.X + 42, e.Bounds.Y + 1, 28, 28);
        }

        string name = AcolytePriority.Names.GetValueOrDefault(id, id);
        string type = AcolytePriority.Types.GetValueOrDefault(id, "");
        string category = IsClassSkill(id) ? "職業" : "通用";
        TextRenderer.DrawText(e.Graphics, $"{name}【{category}】",
            new Font("Microsoft JhengHei UI", 11, FontStyle.Bold),
            new System.Drawing.Point(e.Bounds.X + 80, e.Bounds.Y + 5), TextMain);
        TextRenderer.DrawText(e.Graphics, $"【{type}】 {id}",
            new Font("Microsoft JhengHei UI", 9),
            new System.Drawing.Point(e.Bounds.X + 320, e.Bounds.Y + 6), TextMuted);
    }

    private void SetRunning(bool run)
    {
        _running = run;
        _toggle.Text = run ? "■ 停止監控" : "▶ 開始監控";
        _toggle.BackColor = run ? Color.FromArgb(190, 70, 60) : Green;
        _status.Text = run ? "監控中…等升級選卡畫面" : "已停止";
        if (run) _timer.Start(); else _timer.Stop();
    }

    private static bool IsClassSkill(string id) => AcolytePriority.IsClassSkill(id);

    private void RefreshPriorityList()
    {
        int sel = _priorityList.SelectedIndex;
        _priorityList.Items.Clear();
        foreach (string id in EmbeddedIcons.Base64.Keys)
            _priorityList.Items.Add(id);
        if (sel >= 0 && sel < _priorityList.Items.Count) _priorityList.SelectedIndex = sel;
        _priorityList.Invalidate();
    }

    private void EnableDragReorder(ListBox box)
    {
        box.AllowDrop = true;
        int dragFrom = -1;
        System.Drawing.Point downAt = System.Drawing.Point.Empty;
        box.MouseDown += (_, e) =>
        {
            dragFrom = box.IndexFromPoint(e.Location);
            downAt = e.Location;
        };
        box.MouseMove += (_, e) =>
        {
            if (e.Button == MouseButtons.Left && dragFrom >= 0 && Math.Abs(e.Y - downAt.Y) > 6)
                box.DoDragDrop(dragFrom, DragDropEffects.Move);
        };
        box.DragOver += (_, e) => e.Effect = DragDropEffects.Move;
        box.DragDrop += (_, e) =>
        {
            var pt = box.PointToClient(new System.Drawing.Point(e.X, e.Y));
            int dragTo = box.IndexFromPoint(pt);
            if (dragTo < 0) dragTo = box.Items.Count - 1;
            if (dragFrom < 0 || dragFrom == dragTo) return;
            string moved = AcolytePriority.Order[dragFrom];
            AcolytePriority.Order.RemoveAt(dragFrom);
            AcolytePriority.Order.Insert(dragTo, moved);
            RefreshPriorityList();
            box.SelectedIndex = dragTo;
            dragFrom = -1;
        };
    }

    private void Tick()
    {
        try
        {
            using var screen = _wgc.TryCapture() ?? CapturePrimaryScreen();
            var hits = _detector.DetectAdaptive(screen);
            if (hits.Count == 0)
            {
                _status.Text = "監控中…（非選卡畫面）";
                _pick.Text = "";
                for (int i = 0; i < 3; i++)
                {
                    _slotLabels[i].Text = $"第 {i + 1} 格\n—";
                    _slotLabels[i].ForeColor = TextMuted;
                    _slotPanels[i].BackColor = Panel;
                }
                _stableSlot = -1; _stableCount = 0;
                return;
            }

            int slot = AcolytePriority.ChooseBest(hits);
            _status.Text = _wgc.LastError == null ? "偵測到選卡畫面（WGC 抓取）" : "偵測到選卡畫面（截圖模式）";
            for (int i = 0; i < 3; i++)
            {
                var hit = hits.FirstOrDefault(h => h.Slot == i + 1);
                bool recommended = slot == i + 1;
                _slotPanels[i].BackColor = recommended ? Color.FromArgb(74, 60, 30) : Panel;
                _slotLabels[i].ForeColor = recommended ? Gold : TextMain;
                _slotLabels[i].Text = hit == null
                    ? $"第 {i + 1} 格\n—"
                    : $"第 {i + 1} 格{(recommended ? " ★" : "")}\n" +
                      $"{AcolytePriority.Names.GetValueOrDefault(hit.SkillId, hit.SkillId)}" +
                      $"【{(IsClassSkill(hit.SkillId) ? "職業" : "通用")}】";
            }
            _pick.Text = slot > 0 ? $"➜ 選第 {slot} 格（按 {slot}）" : "";

            if (slot == _stableSlot) _stableCount++;
            else { _stableSlot = slot; _stableCount = 1; }

            if (_auto.Checked && slot > 0 && _stableCount >= 2 &&
                (DateTime.Now - _lastPress).TotalSeconds > 2)
            {
                if (NativeMethods.FocusGameWindow())
                {
                    Thread.Sleep(200);
                    uint sent = NativeMethods.PressDigit(slot);
                    _lastPress = DateTime.Now;
                    _status.Text = sent > 0
                        ? $"已自動按上方數字鍵 {slot}"
                        : $"按鍵送出失敗（錯誤碼 {System.Runtime.InteropServices.Marshal.GetLastWin32Error()}）";
                }
                else
                {
                    _status.Text = "遊戲視窗不在前景，按鍵未送出，請點一下遊戲畫面";
                }
                _stableCount = 0;
            }
        }
        catch (Exception ex)
        {
            _status.Text = "錯誤：" + ex.Message;
        }
    }

    private static Mat CapturePrimaryScreen()
    {
        var bounds = Screen.PrimaryScreen!.Bounds;
        using var bmp = new Bitmap(bounds.Width, bounds.Height);
        using (var g = Graphics.FromImage(bmp))
            g.CopyFromScreen(bounds.Location, System.Drawing.Point.Empty, bounds.Size);
        using var ms = new MemoryStream();
        bmp.Save(ms, ImageFormat.Png);
        return Cv2.ImDecode(ms.ToArray(), ImreadModes.Color);
    }
}

static class NativeMethods
{
    // 用 SendInput + 硬體掃描碼送英文鍵盤上方數字鍵（Digit1~Digit4），
    // 瀏覽器才會收到跟實體鍵盤一樣的 KeyboardEvent.code。
    public static uint PressDigit(int slot)
    {
        ushort scan = (ushort)(0x01 + slot); // Digit1=0x02, Digit2=0x03, Digit3=0x04, Digit4=0x05
        var inputs = new INPUT[2];
        inputs[0] = KeyInput(scan, false);
        inputs[1] = KeyInput(scan, true);
        uint sent = SendInput(1, new[] { inputs[0] }, Marshal.SizeOf<INPUT>());
        Thread.Sleep(80);
        sent += SendInput(1, new[] { inputs[1] }, Marshal.SizeOf<INPUT>());
        return sent;
    }

    private static INPUT KeyInput(ushort scan, bool keyUp) => new()
    {
        type = 1, // INPUT_KEYBOARD
        U = new InputUnion
        {
            ki = new KEYBDINPUT
            {
                wVk = 0,
                wScan = scan,
                dwFlags = 0x0008u | (keyUp ? 0x0002u : 0u), // SCANCODE | KEYUP
                time = 0,
                dwExtraInfo = IntPtr.Zero,
            },
        },
    };

    [StructLayout(LayoutKind.Sequential)]
    private struct INPUT { public uint type; public InputUnion U; }
    // Union 必須包含最大的 MOUSEINPUT，INPUT 總大小才會是正確的 40 bytes（x64），
    // 否則 SendInput 會直接拒絕、按鍵送不出去。
    [StructLayout(LayoutKind.Explicit)]
    private struct InputUnion
    {
        [FieldOffset(0)] public MOUSEINPUT mi;
        [FieldOffset(0)] public KEYBDINPUT ki;
    }
    [StructLayout(LayoutKind.Sequential)]
    private struct MOUSEINPUT
    {
        public int dx; public int dy; public uint mouseData;
        public uint dwFlags; public uint time; public IntPtr dwExtraInfo;
    }
    [StructLayout(LayoutKind.Sequential)]
    private struct KEYBDINPUT
    {
        public ushort wVk; public ushort wScan; public uint dwFlags;
        public uint time; public IntPtr dwExtraInfo;
    }

    public static bool FocusGameWindow()
    {
        IntPtr found = WgcCapture.FindGameWindow();
        if (found == IntPtr.Zero) return false;
        if (GetForegroundWindow() == found) return true;
        ShowWindow(found, 9); // SW_RESTORE
        uint foreThread = GetWindowThreadProcessId(GetForegroundWindow(), out _);
        uint thisThread = GetCurrentThreadId();
        AttachThreadInput(thisThread, foreThread, true);
        BringWindowToTop(found);
        SetForegroundWindow(found);
        AttachThreadInput(thisThread, foreThread, false);
        Thread.Sleep(100);
        return GetForegroundWindow() == found;
    }

    [DllImport("user32.dll", SetLastError = true)] private static extern uint SendInput(uint n, INPUT[] inputs, int size);
    [DllImport("user32.dll")] private static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] private static extern bool SetForegroundWindow(IntPtr hWnd);
    [DllImport("user32.dll")] private static extern bool BringWindowToTop(IntPtr hWnd);
    [DllImport("user32.dll")] private static extern bool ShowWindow(IntPtr hWnd, int cmd);
    [DllImport("user32.dll")] private static extern bool AttachThreadInput(uint idAttach, uint idAttachTo, bool attach);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint pid);
    [DllImport("kernel32.dll")] private static extern uint GetCurrentThreadId();
}
