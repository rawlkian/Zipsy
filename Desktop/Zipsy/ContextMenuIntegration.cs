using Microsoft.Win32;
using System.IO;
using System.Runtime.InteropServices;

namespace Zipsy;

internal static class ContextMenuIntegration
{
    internal const uint Open = 1u << 5;
    internal const uint OpenAs = 1u << 6;
    internal const uint Extract = 1u << 0;
    internal const uint ExtractHere = 1u << 1;
    internal const uint ExtractTo = 1u << 2;
    internal const uint ExtractSmart = 1u << 3;
    internal const uint HasExtractSmartPreference = 1u << 27;
    internal const uint Test = 1u << 4;
    internal const uint Compress = 1u << 8;
    internal const uint CompressTo7z = 1u << 9;
    internal const uint CompressToZip = 1u << 12;
    internal const uint CrcCascaded = 1u << 30;
    internal const uint Crc = 1u << 31;
    internal const uint AllFlags = 0xFFFFFFFF;
    private const string ShellClsid = "{B5BA339B-4C3C-4A36-B46A-829F5BC30986}";
    private const string PackageName = "Zipsy.ArchiveManager";

    internal static (bool Enabled, uint Flags) Read()
    {
        using RegistryKey? key = Registry.CurrentUser.OpenSubKey(@"Software\Zipsy\Options");
        bool enabled = key?.GetValue("ContextMenuEnabled") is not int enabledValue || enabledValue != 0;
        uint flags = key?.GetValue("ContextMenu") is int stored ? unchecked((uint)stored) : AllFlags;
        if ((flags & HasExtractSmartPreference) == 0) flags |= ExtractSmart;
        return (enabled, flags);
    }

    internal static bool IsEnabled()
    {
        using RegistryKey? key = Registry.CurrentUser.OpenSubKey(@"Software\Zipsy\Options");
        return key?.GetValue("ContextMenuEnabled") is not int value || value != 0;
    }

    internal static void Save(bool enabled, uint flags)
    {
        using RegistryKey key = Registry.CurrentUser.CreateSubKey(@"Software\Zipsy\Options");
        key.SetValue("ContextMenuEnabled", enabled ? 1 : 0, RegistryValueKind.DWord);
        key.SetValue("ContextMenu", unchecked((int)(flags | HasExtractSmartPreference)), RegistryValueKind.DWord);
        if (enabled) EnsureClassicRegistration();
        NotifyShell();
    }

    internal static bool Windows11PackageRegistered()
    {
        using RegistryKey? key = Registry.CurrentUser.OpenSubKey(
            @"Software\Classes\Local Settings\Software\Microsoft\Windows\CurrentVersion\AppModel\Repository\Packages");
        return key?.GetSubKeyNames().Any(name => name.StartsWith(PackageName + "_", StringComparison.OrdinalIgnoreCase)) == true;
    }

    private static void EnsureClassicRegistration()
    {
        string dll = Path.Combine(AppContext.BaseDirectory, "Zipsy.Shell.dll");
        if (!File.Exists(dll)) return;
        using (RegistryKey key = Registry.CurrentUser.CreateSubKey($@"Software\Classes\CLSID\{ShellClsid}"))
            key.SetValue("", "Zipsy Shell Extension");
        using (RegistryKey key = Registry.CurrentUser.CreateSubKey($@"Software\Classes\CLSID\{ShellClsid}\InprocServer32"))
        {
            key.SetValue("", dll);
            key.SetValue("ThreadingModel", "Apartment");
        }
        string[] handlers =
        [
            @"*\shellex\ContextMenuHandlers\Zipsy",
            @"Directory\shellex\ContextMenuHandlers\Zipsy",
            @"Folder\shellex\ContextMenuHandlers\Zipsy",
            @"Directory\shellex\DragDropHandlers\Zipsy",
            @"Drive\shellex\DragDropHandlers\Zipsy"
        ];
        foreach (string handler in handlers)
            using (RegistryKey key = Registry.CurrentUser.CreateSubKey(@"Software\Classes\" + handler))
                key.SetValue("", ShellClsid);
    }

    private static void NotifyShell() => SHChangeNotify(0x08000000, 0, IntPtr.Zero, IntPtr.Zero);

    [DllImport("shell32.dll")]
    private static extern void SHChangeNotify(int wEventId, uint uFlags, IntPtr dwItem1, IntPtr dwItem2);
}
