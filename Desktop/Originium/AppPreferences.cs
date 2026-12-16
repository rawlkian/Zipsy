using Microsoft.Win32;
using System.IO;

namespace Originium;

internal sealed record AppPreferences(bool ShowHiddenFiles = true, bool DenseRows = false,
    bool DefaultGridView = false, string WorkDirectory = "", int ZoneMode = -1);

internal static class AppPreferencesStore
{
    private const string KeyPath = @"Software\Originium\Options";

    internal static AppPreferences Read()
    {
        using RegistryKey? key = Registry.CurrentUser.OpenSubKey(KeyPath);
        int zone = key?.GetValue("WriteZoneIdExtract") is int value and >= -1 and <= 2 ? value : -1;
        return new AppPreferences(
            key?.GetValue("ShowHiddenFiles") is not 0,
            key?.GetValue("DenseRows") is 1,
            key?.GetValue("DefaultGridView") is 1,
            key?.GetValue("WorkDirectory") as string ?? "",
            zone);
    }

    internal static void Save(AppPreferences options)
    {
        using RegistryKey key = Registry.CurrentUser.CreateSubKey(KeyPath);
        key.SetValue("ShowHiddenFiles", options.ShowHiddenFiles ? 1 : 0, RegistryValueKind.DWord);
        key.SetValue("DenseRows", options.DenseRows ? 1 : 0, RegistryValueKind.DWord);
        key.SetValue("DefaultGridView", options.DefaultGridView ? 1 : 0, RegistryValueKind.DWord);
        key.SetValue("WorkDirectory", options.WorkDirectory, RegistryValueKind.String);
        key.SetValue("WriteZoneIdExtract", options.ZoneMode, RegistryValueKind.DWord);
    }

    internal static string WorkRoot()
    {
        string configured = Read().WorkDirectory;
        string root = configured.Length == 0 ? Path.GetTempPath() : configured;
        Directory.CreateDirectory(root);
        return root;
    }

    internal static DirectoryInfo CreateTempDirectory(string prefix)
    {
        string root = WorkRoot();
        string path = Path.Combine(root, prefix + Guid.NewGuid().ToString("N"));
        return Directory.CreateDirectory(path);
    }

    internal static string TempFilePath(string prefix, string extension) =>
        Path.Combine(WorkRoot(), prefix + Guid.NewGuid().ToString("N") + extension);
}
