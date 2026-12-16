using Microsoft.Win32;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;

namespace Originium;

public partial class SettingsWindow : Window
{
    internal AppPreferences Preferences { get; private set; } = new();
    internal ArchiveOpenAction ChosenAction { get; private set; }
    internal ColorTheme ChosenTheme { get; private set; }

    internal SettingsWindow()
    {
        InitializeComponent();
        DialogChrome.Apply(this);
        Preferences = AppPreferencesStore.Read();
        ChosenAction = App.OpenAction();
        ChosenTheme = Themes.Read();
        SelectByTag(OpenAction, ChosenAction.ToString());
        SelectByTag(DefaultView, Preferences.DefaultGridView ? "Icons" : "Details");
        SelectByTag(Theme, ChosenTheme.ToString());
        SelectByTag(ZoneMode, Preferences.ZoneMode.ToString());
        ShowHiddenFiles.IsChecked = Preferences.ShowHiddenFiles;
        DenseRows.IsChecked = Preferences.DenseRows;
        WorkDirectory.Text = Preferences.WorkDirectory;
        UpdateSystemSummary();
    }

    private static void SelectByTag(ComboBox box, string value)
    {
        box.SelectedItem = box.Items.OfType<ComboBoxItem>()
            .FirstOrDefault(item => string.Equals(item.Tag as string, value, StringComparison.Ordinal));
        if (box.SelectedItem == null) box.SelectedIndex = 0;
    }

    private void UpdateSystemSummary()
    {
        string[] extensions = [".zip", ".7z", ".rar"];
        string[] status = extensions.Select(extension =>
        {
            using RegistryKey? choice = Registry.CurrentUser.OpenSubKey(
                $@"Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\{extension}\UserChoice");
            string id = choice?.GetValue("ProgId") as string ?? "";
            return extension.ToUpperInvariant() + "：" + (id.StartsWith("Originium.", StringComparison.OrdinalIgnoreCase)
                ? "Originium" : id.Length == 0 ? "未指定默认应用" : "其他默认应用");
        }).ToArray();
        AssociationSummary.Text = string.Join("    ", status);
        using RegistryKey? handler = Registry.CurrentUser.OpenSubKey(
            @"Software\Classes\*\shellex\ContextMenuHandlers\Originium");
        IntegrationSummary.Text = handler == null ? "当前用户未注册 Originium 右键菜单。" :
            "当前用户已注册 Originium 右键菜单。";
    }

    private void BrowseWorkDirectoryClick(object sender, RoutedEventArgs e)
    {
        var picker = new OpenFolderDialog { Title = "选择临时工作目录" };
        if (Directory.Exists(WorkDirectory.Text)) picker.InitialDirectory = WorkDirectory.Text;
        if (picker.ShowDialog(this) == true) WorkDirectory.Text = picker.FolderName;
    }

    private void OpenDefaultAppsClick(object sender, RoutedEventArgs e)
    {
        try { Process.Start(new ProcessStartInfo("ms-settings:defaultapps") { UseShellExecute = true }); }
        catch (Exception ex) when (ex is Win32Exception or IOException)
        { MessageBox.Show(this, ex.Message, Title, MessageBoxButton.OK, MessageBoxImage.Warning); }
    }

    private void SaveClick(object sender, RoutedEventArgs e)
    {
        string work = WorkDirectory.Text.Trim();
        if (work.Length > 0)
        {
            try
            {
                work = Path.GetFullPath(Environment.ExpandEnvironmentVariables(work));
                Directory.CreateDirectory(work);
                string probe = Path.Combine(work, ".originium-write-test-" + Guid.NewGuid().ToString("N"));
                using (File.Create(probe)) { }
                File.Delete(probe);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException)
            {
                MessageBox.Show(this, "临时工作目录不可写：" + ex.Message, Title, MessageBoxButton.OK, MessageBoxImage.Warning);
                WorkDirectory.Focus();
                return;
            }
        }
        ChosenAction = Enum.Parse<ArchiveOpenAction>((string)((ComboBoxItem)OpenAction.SelectedItem).Tag);
        ChosenTheme = Enum.Parse<ColorTheme>((string)((ComboBoxItem)Theme.SelectedItem).Tag);
        Preferences = new AppPreferences(
            ShowHiddenFiles.IsChecked == true,
            DenseRows.IsChecked == true,
            (string)((ComboBoxItem)DefaultView.SelectedItem).Tag == "Icons",
            work,
            int.Parse((string)((ComboBoxItem)ZoneMode.SelectedItem).Tag));
        DialogResult = true;
    }
}
