using System.Collections.Concurrent;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace Originium;

internal static class FileBoxNative
{
    private const string WindowMarker = "Originium.Wpf.FileBox";
    internal const int ReferencesChangedMessage = 0x8000 + 32;
    private static readonly ConcurrentDictionary<string, BitmapSource?> FileIcons = new(StringComparer.OrdinalIgnoreCase);
    private static readonly ConcurrentDictionary<string, BitmapSource?> IndividualIcons = new(StringComparer.OrdinalIgnoreCase);
    private static readonly ConcurrentDictionary<string, BitmapSource?> NavigationIcons = new(StringComparer.OrdinalIgnoreCase);

    internal static void Mark(Window window) => SetProp(new WindowInteropHelper(window).Handle, WindowMarker, 1);

    internal static bool ActivateExisting()
    {
        nint fileBox = 0;
        EnumWindows((hwnd, _) =>
        {
            if (GetProp(hwnd, WindowMarker) == 0) return true;
            fileBox = hwnd;
            return false;
        }, 0);
        if (fileBox == 0) return false;
        if (IsIconic(fileBox)) ShowWindowAsync(fileBox, 9);
        SetForegroundWindow(fileBox);
        return true;
    }

    internal static void NotifyReferencesChanged() => EnumWindows((hwnd, _) =>
    {
        if (GetProp(hwnd, WindowMarker) != 0) PostMessage(hwnd, ReferencesChangedMessage, 0, 0);
        return true;
    }, 0);

    internal static void PositionNearPointer(Window window)
    {
        if (!GetCursorPos(out ScreenPoint point)) return;
        nint hwnd = new WindowInteropHelper(window).Handle;
        nint monitor = MonitorFromPoint(point, 2);
        var info = new MonitorInfo { Size = Marshal.SizeOf<MonitorInfo>() };
        if (monitor == 0 || !GetMonitorInfo(monitor, ref info)) return;
        const uint positionOnly = 0x1 | 0x4 | 0x10;
        if (MonitorFromWindow(hwnd, 2) != monitor)
            SetWindowPos(hwnd, 0, info.Work.Left, info.Work.Top, 0, 0, positionOnly);
        if (!GetWindowRect(hwnd, out Rectangle bounds)) return;
        double scale = VisualTreeHelper.GetDpi(window).DpiScaleX;
        int x = Math.Clamp(point.X - (int)Math.Round(30 * scale), info.Work.Left,
            Math.Max(info.Work.Left, info.Work.Right - (bounds.Right - bounds.Left)));
        int y = Math.Clamp(point.Y + (int)Math.Round(12 * scale), info.Work.Top,
            Math.Max(info.Work.Top, info.Work.Bottom - (bounds.Bottom - bounds.Top)));
        SetWindowPos(hwnd, 0, x, y, 0, 0, positionOnly);
    }

    internal static BitmapSource? TypeIcon(string extension, bool folder) =>
        FileIcons.GetOrAdd(folder ? "/" : extension, ReadTypeIcon);

    internal static BitmapSource? NavigationIcon(string path) =>
        NavigationIcons.GetOrAdd(path, location => ReadShellIcon(location, 0, false));

    internal static BitmapSource? ComputerIcon()
    {
        var info = new StockIconInfo { Size = (uint)Marshal.SizeOf<StockIconInfo>(), Path = "" };
        if (SHGetStockIconInfo(94, 0x100, ref info) != 0 || info.Icon == 0) return null;
        try
        {
            BitmapSource image = Imaging.CreateBitmapSourceFromHIcon(info.Icon, Int32Rect.Empty, BitmapSizeOptions.FromEmptyOptions());
            image.Freeze();
            return image;
        }
        finally { DestroyIcon(info.Icon); }
    }

    internal static BitmapSource? FileIcon(string path, bool folder)
    {
        string extension = System.IO.Path.GetExtension(path).ToLowerInvariant();
        if (!folder && System.IO.Path.IsPathFullyQualified(path) &&
            (extension is ".exe" or ".ico" or ".lnk" or ".url") && System.IO.File.Exists(path))
            return IndividualIcons.GetOrAdd(path, ReadIndividualIcon) ?? TypeIcon(extension, false);
        return TypeIcon(extension, folder);
    }

    private static BitmapSource? ReadIndividualIcon(string path) => ReadShellIcon(path, 0, false);

    private static BitmapSource? ReadTypeIcon(string kind)
    {
        uint attributes = kind == "/" ? 0x10u : 0x80u;
        string name = kind == "/" ? "Folder" : "File" + kind;
        return ReadShellIcon(name, attributes, true);
    }

    private static BitmapSource? ReadShellIcon(string name, uint attributes, bool useFileAttributes)
    {
        const uint icon = 0x100, fileAttributes = 0x10;
        bool closeCom = CoInitializeEx(0, 0) >= 0;
        try
        {
            if (SHGetFileInfo(name, attributes, out ShellFileInfo info, (uint)Marshal.SizeOf<ShellFileInfo>(),
                    icon | (useFileAttributes ? fileAttributes : 0)) == 0 || info.Icon == 0) return null;
            try
            {
                BitmapSource image = Imaging.CreateBitmapSourceFromHIcon(info.Icon, Int32Rect.Empty, BitmapSizeOptions.FromEmptyOptions());
                image.Freeze();
                return image;
            }
            finally { DestroyIcon(info.Icon); }
        }
        finally { if (closeCom) CoUninitialize(); }
    }

    internal static (double Height, double Top) GetExpansion(Window window, double requestedHeight)
    {
        nint handle = new WindowInteropHelper(window).Handle;
        nint monitor = MonitorFromWindow(handle, 2);
        var info = new MonitorInfo { Size = Marshal.SizeOf<MonitorInfo>() };
        if (monitor == 0 || !GetMonitorInfo(monitor, ref info) || !GetWindowRect(handle, out Rectangle bounds))
            return (requestedHeight, window.Top);
        double scale = VisualTreeHelper.GetDpi(window).DpiScaleY;
        int height = bounds.Bottom - bounds.Top;
        double extra = Math.Clamp((info.Work.Bottom - info.Work.Top - height) / scale, 0, requestedHeight);
        double top = Math.Max(info.Work.Top, Math.Min(bounds.Top, info.Work.Bottom - height - extra * scale));
        return (extra, window.Top + (top - bounds.Top) / scale);
    }

    private delegate bool EnumWindowsCallback(nint hwnd, nint parameter);

    [StructLayout(LayoutKind.Sequential)]
    private struct Rectangle
    {
        internal int Left, Top, Right, Bottom;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct ScreenPoint
    {
        internal int X, Y;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct MonitorInfo
    {
        internal int Size;
        internal Rectangle Monitor, Work;
        internal uint Flags;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct ShellFileInfo
    {
        internal nint Icon;
        internal int IconIndex;
        internal uint Attributes;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)]
        internal string DisplayName;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 80)]
        internal string TypeName;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct StockIconInfo
    {
        internal uint Size;
        internal nint Icon;
        internal int ImageIndex;
        internal int IconIndex;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)]
        internal string Path;
    }

    [DllImport("shell32.dll", CharSet = CharSet.Unicode)]
    private static extern int SHGetStockIconInfo(uint stockIcon, uint flags, ref StockIconInfo info);

    [DllImport("shell32.dll", CharSet = CharSet.Unicode)]
    private static extern nint SHGetFileInfo(string path, uint attributes, out ShellFileInfo info, uint size, uint flags);

    [DllImport("user32.dll")]
    private static extern bool DestroyIcon(nint icon);

    [DllImport("ole32.dll")]
    private static extern int CoInitializeEx(nint reserved, uint mode);

    [DllImport("ole32.dll")]
    private static extern void CoUninitialize();

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern bool SetProp(nint hwnd, string key, nint data);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern nint GetProp(nint hwnd, string key);

    [DllImport("user32.dll")]
    private static extern bool EnumWindows(EnumWindowsCallback callback, nint parameter);

    [DllImport("user32.dll")]
    private static extern bool IsIconic(nint hwnd);

    [DllImport("user32.dll")]
    private static extern bool ShowWindowAsync(nint hwnd, int command);

    [DllImport("user32.dll")]
    private static extern bool SetForegroundWindow(nint hwnd);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern bool PostMessage(nint hwnd, int message, nint wParam, nint lParam);

    [DllImport("user32.dll")]
    private static extern nint MonitorFromWindow(nint hwnd, uint flags);

    [DllImport("user32.dll")]
    private static extern nint MonitorFromPoint(ScreenPoint point, uint flags);

    [DllImport("user32.dll")]
    private static extern bool GetCursorPos(out ScreenPoint point);

    [DllImport("user32.dll")]
    private static extern bool SetWindowPos(nint hwnd, nint after, int x, int y, int width, int height, uint flags);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern bool GetMonitorInfo(nint monitor, ref MonitorInfo info);

    [DllImport("user32.dll")]
    private static extern bool GetWindowRect(nint hwnd, out Rectangle bounds);
}
