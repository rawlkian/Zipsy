using Microsoft.Win32;

namespace Originium;

internal sealed record ExtractionPreferences(bool Remember, bool Smart, bool DeleteArchive)
{
    private const string KeyPath = @"Software\Originium\Options";

    internal static ExtractionPreferences Read()
    {
        using RegistryKey? key = Registry.CurrentUser.OpenSubKey(KeyPath);
        bool remember = key?.GetValue("RememberExtraction") is 1;
        return remember
            ? new(true, key?.GetValue("SmartExtraction") is not 0,
                key?.GetValue("DeleteArchiveAfterExtraction") is 1)
            : new(false, true, false);
    }

    internal void Save()
    {
        using RegistryKey key = Registry.CurrentUser.CreateSubKey(KeyPath);
        key.SetValue("RememberExtraction", Remember ? 1 : 0, RegistryValueKind.DWord);
        if (!Remember) return;
        key.SetValue("SmartExtraction", Smart ? 1 : 0, RegistryValueKind.DWord);
        key.SetValue("DeleteArchiveAfterExtraction", DeleteArchive ? 1 : 0, RegistryValueKind.DWord);
    }
}
