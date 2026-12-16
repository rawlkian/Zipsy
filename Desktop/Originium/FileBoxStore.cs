using Microsoft.Win32;
using System.IO;

namespace Originium;

internal static class FileBoxStore
{
    private const string WorkspaceKey = @"Software\Pawzip\Workspace";
    private const string ValueName = "FileBoxPaths";
    internal static readonly StringComparer PathComparer = StringComparer.OrdinalIgnoreCase;

    internal static string[] Read() => Access();

    internal static string[] Add(IEnumerable<string> paths) => Access(existing =>
        paths.Where(Path.IsPathFullyQualified).Except(existing, PathComparer).Concat(existing).ToArray());

    internal static string[] Remove(IEnumerable<string> paths) => Access(existing =>
        existing.Except(paths, PathComparer).ToArray());

    private static string[] Access(Func<string[], string[]>? update = null)
    {
        using var mutex = new Mutex(false, @"Local\Pawzip.FileBoxPaths");
        bool locked;
        try { locked = mutex.WaitOne(TimeSpan.FromSeconds(2)); }
        catch (AbandonedMutexException) { locked = true; }
        if (!locked) throw new IOException("文件盒正在被其他窗口更新，请重试。");
        try
        {
            using RegistryKey? current = Registry.CurrentUser.OpenSubKey(WorkspaceKey);
            string[]? stored = current?.GetValue(ValueName) as string[];
            string[] existing = stored ?? ReadLegacy();
            string[] result = update?.Invoke(existing) ?? existing;
            if (stored == null || !result.SequenceEqual(existing, PathComparer))
            {
                if (result.Sum(path => (long)path.Length + 1) + 1 > 2 * 1024 * 1024)
                    throw new IOException("文件盒已满，移除部分引用后再添加。");
                using RegistryKey writable = Registry.CurrentUser.CreateSubKey(WorkspaceKey);
                writable.SetValue(ValueName, result, RegistryValueKind.MultiString);
            }
            return result;
        }
        finally { mutex.ReleaseMutex(); }
    }

    private static string[] ReadLegacy()
    {
        using RegistryKey? previous = Registry.CurrentUser.OpenSubKey(@"Software\Originium\Workspace");
        if (previous?.GetValue(ValueName) is string[] paths) return paths;
        string folder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Originium", "File Box");
        return Directory.Exists(folder) ? Directory.GetFileSystemEntries(folder) : [];
    }
}
