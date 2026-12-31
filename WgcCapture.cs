// Windows Graphics Capture：指定抓遊戲視窗，被其他視窗蓋住也抓得到。
// 抓不到（舊 Windows、找不到視窗等）時回傳 null，由主程式退回 GDI 截圖。
using System;
using System.Runtime.InteropServices;
using System.Text;
using OpenCvSharp;
using Vortice.Direct3D;
using Vortice.Direct3D11;
using Vortice.DXGI;
using Windows.Graphics;
using Windows.Graphics.Capture;
using Windows.Graphics.DirectX;
using Windows.Graphics.DirectX.Direct3D11;

public sealed class WgcCapture : IDisposable
{
    private ID3D11Device? _d3dDevice;
    private ID3D11DeviceContext? _context;
    private IDirect3DDevice? _winrtDevice;
    private Direct3D11CaptureFramePool? _pool;
    private GraphicsCaptureSession? _session;
    private GraphicsCaptureItem? _item;
    private Mat? _lastFrame;
    private IntPtr _hwnd;
    public string? LastError { get; private set; }

    [ComImport, Guid("3628E81B-3CAC-4C60-B7F4-23CE0E0C3356")]
    [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IDirect3DDxgiInterfaceAccess
    {
        IntPtr GetInterface([In] ref Guid iid);
    }

    [ComImport, Guid("79C3F95B-31F7-4EC2-A464-632EF5D30760")]
    [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IGraphicsCaptureItemInterop
    {
        IntPtr CreateForWindow([In] IntPtr window, [In] ref Guid iid);
        IntPtr CreateForMonitor([In] IntPtr monitor, [In] ref Guid iid);
    }

    [DllImport("d3d11.dll", ExactSpelling = true)]
    private static extern int CreateDirect3D11DeviceFromDXGIDevice(IntPtr dxgiDevice, out IntPtr graphicsDevice);

    [DllImport("user32.dll")] private static extern bool EnumWindows(EnumWindowsProc proc, IntPtr lParam);
    private delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetWindowText(IntPtr hWnd, StringBuilder text, int count);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr hWnd);
    [DllImport("user32.dll")] private static extern bool IsWindow(IntPtr hWnd);

    public static IntPtr FindGameWindow()
    {
        IntPtr found = IntPtr.Zero;
        EnumWindows((hWnd, _) =>
        {
            if (!IsWindowVisible(hWnd)) return true;
            var sb = new StringBuilder(256);
            GetWindowText(hWnd, sb, sb.Capacity);
            if (sb.ToString().Contains("Survivors RO", StringComparison.OrdinalIgnoreCase))
            {
                found = hWnd;
                return false;
            }
            return true;
        }, IntPtr.Zero);
        return found;
    }

    private bool EnsureStarted()
    {
        IntPtr hwnd = FindGameWindow();
        if (hwnd == IntPtr.Zero) { LastError = "找不到遊戲視窗"; return false; }
        if (_session != null && hwnd == _hwnd && IsWindow(hwnd)) return true;
        DisposeSession();
        _hwnd = hwnd;

        if (!GraphicsCaptureSession.IsSupported()) { LastError = "此 Windows 不支援 WGC"; return false; }

        var factory = WinRT.ActivationFactory.Get("Windows.Graphics.Capture.GraphicsCaptureItem");
        var interop = factory.AsInterface<IGraphicsCaptureItemInterop>();
        var iid = new Guid("79C3F95B-31F7-4EC2-A464-632EF5D30760"); // IGraphicsCaptureItem
        IntPtr itemPtr = interop.CreateForWindow(hwnd, ref iid);
        _item = WinRT.MarshalInspectable<GraphicsCaptureItem>.FromAbi(itemPtr);
        Marshal.Release(itemPtr);

        var result = D3D11.D3D11CreateDevice(null, DriverType.Hardware,
            DeviceCreationFlags.BgraSupport, null, out _d3dDevice, out _context);
        if (result.Failure || _d3dDevice == null) { LastError = "D3D11 裝置建立失敗"; return false; }

        using var dxgiDevice = _d3dDevice.QueryInterface<IDXGIDevice>();
        int hr = CreateDirect3D11DeviceFromDXGIDevice(dxgiDevice.NativePointer, out IntPtr winrtPtr);
        if (hr < 0) { LastError = "WinRT D3D 裝置建立失敗"; return false; }
        _winrtDevice = WinRT.MarshalInspectable<IDirect3DDevice>.FromAbi(winrtPtr);
        Marshal.Release(winrtPtr);

        _pool = Direct3D11CaptureFramePool.CreateFreeThreaded(
            _winrtDevice, DirectXPixelFormat.B8G8R8A8UIntNormalized, 2, _item.Size);
        _session = _pool.CreateCaptureSession(_item);
        _session.IsCursorCaptureEnabled = false;
        try { _session.IsBorderRequired = false; } catch { /* Win10 沒有此屬性，忽略黃框 */ }
        _session.StartCapture();
        return true;
    }

    /// <summary>取得最新一幀（BGR Mat，呼叫端負責 Dispose）；抓不到回傳 null。</summary>
    public Mat? TryCapture()
    {
        try
        {
            if (!EnsureStarted() || _pool == null || _d3dDevice == null || _context == null)
                return null;

            using var frame = _pool.TryGetNextFrame();
            if (frame == null)
                return _lastFrame?.Clone(); // 靜止畫面沒有新幀，用上一幀

            if (frame.ContentSize.Width != _item!.Size.Width ||
                frame.ContentSize.Height != _item.Size.Height)
            {
                _pool.Recreate(_winrtDevice, DirectXPixelFormat.B8G8R8A8UIntNormalized, 2, frame.ContentSize);
                return _lastFrame?.Clone();
            }

            IntPtr surfacePtr = WinRT.MarshalInspectable<IDirect3DSurface>.FromManaged(frame.Surface);
            var accessIid = new Guid("A9B3D012-3DF2-4EE3-B8D1-8695F457D3C1"); // IDirect3DDxgiInterfaceAccess
            Marshal.QueryInterface(surfacePtr, ref accessIid, out IntPtr accessPtr);
            Marshal.Release(surfacePtr);
            var access = (IDirect3DDxgiInterfaceAccess)Marshal.GetObjectForIUnknown(accessPtr);
            Marshal.Release(accessPtr);
            var texIid = new Guid("6F15AAF2-D208-4E89-9AB4-489535D34F9C"); // ID3D11Texture2D
            IntPtr texPtr = access.GetInterface(ref texIid);
            using var texture = new ID3D11Texture2D(texPtr);
            var desc = texture.Description;
            desc.Usage = ResourceUsage.Staging;
            desc.BindFlags = BindFlags.None;
            desc.CPUAccessFlags = CpuAccessFlags.Read;
            desc.MiscFlags = ResourceOptionFlags.None;
            using var staging = _d3dDevice.CreateTexture2D(desc);
            _context.CopyResource(staging, texture);
            var mapped = _context.Map(staging, 0, MapMode.Read, Vortice.Direct3D11.MapFlags.None);
            try
            {
                int w = (int)desc.Width, h = (int)desc.Height;
                using var bgra = new Mat(h, w, MatType.CV_8UC4);
                unsafe
                {
                    byte* src = (byte*)mapped.DataPointer;
                    byte* dst = (byte*)bgra.DataPointer;
                    int rowBytes = w * 4;
                    for (int y = 0; y < h; y++)
                        Buffer.MemoryCopy(src + y * mapped.RowPitch, dst + y * rowBytes, rowBytes, rowBytes);
                }
                var bgr = new Mat();
                Cv2.CvtColor(bgra, bgr, ColorConversionCodes.BGRA2BGR);
                _lastFrame?.Dispose();
                _lastFrame = bgr.Clone();
                LastError = null;
                return bgr;
            }
            finally { _context.Unmap(staging, 0); }
        }
        catch (Exception ex)
        {
            LastError = ex.Message;
            DisposeSession();
            return null;
        }
    }

    private void DisposeSession()
    {
        try { _session?.Dispose(); } catch { }
        try { _pool?.Dispose(); } catch { }
        _session = null; _pool = null; _item = null; _winrtDevice = null;
        _context?.Dispose(); _context = null;
        _d3dDevice?.Dispose(); _d3dDevice = null;
        _hwnd = IntPtr.Zero;
    }

    public void Dispose()
    {
        DisposeSession();
        _lastFrame?.Dispose();
        _lastFrame = null;
    }
}
