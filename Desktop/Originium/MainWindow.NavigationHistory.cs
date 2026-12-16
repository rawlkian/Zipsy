using Microsoft.Win32;
using System.IO;
using System.Text;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;

namespace Originium;

public partial class MainWindow
{
    private const string FileManagerKey = @"Software\7-Zip\FM";
    private const string ShortcutValue = "FolderShortcuts";
    private const string HistoryValue = "FolderHistory";
    private string[] recentFolders = [];
    private bool historyChanged;

    private static string[] ReadFolderList(string value)
    {
        using RegistryKey? settings = Registry.CurrentUser.OpenSubKey(FileManagerKey);
        if (settings?.GetValue(value) is not byte[] bytes || bytes.Length % 2 != 0) return [];
        string contents = Encoding.Unicode.GetString(bytes);
        int end = contents.LastIndexOf('\0');
        return end < 0 ? [] : contents[..end].Split('\0');
    }

    private static void WriteFolderList(string value, string[] entries)
    {
        using RegistryKey settings = Registry.CurrentUser.CreateSubKey(FileManagerKey);
        byte[] bytes = entries.Length == 0 ? [] : Encoding.Unicode.GetBytes(string.Join('\0', entries) + '\0');
        settings.SetValue(value, bytes, RegistryValueKind.Binary);
    }

    private void InitializeNavigationHistory()
    {
        recentFolders = ReadFolderList(HistoryValue).Where(path => path.Length > 0).Take(100).ToArray();
        var assignments = new MenuItem { Header = "将当前位置加入收藏" };
        for (int index = 0; index < 10; index++)
        {
            int slot = index;
            var item = new MenuItem { Header = $"位置 {slot}", InputGestureText = $"Alt+Shift+{slot}" };
            item.Click += (_, _) => SetFavorite(slot);
            assignments.Items.Add(item);
        }
        FavoritesMenu.Items.Add(assignments);
        FavoritesMenu.Items.Add(new Separator());
        for (int index = 0; index < 10; index++)
        {
            int slot = index;
            var item = new MenuItem { Header = $"位置 {slot}", InputGestureText = $"Alt+{slot}" };
            item.Click += (_, _) => OpenFavorite(slot);
            FavoritesMenu.Items.Add(item);
        }
        FavoritesMenu.SubmenuOpened += (_, args) =>
        {
            if (args.Source != FavoritesMenu) return;
            string[] entries = ReadFolderList(ShortcutValue);
            assignments.IsEnabled = Current != null && !workingCopies.ContainsKey(Current.Path);
            for (int index = 0; index < 10; index++)
            {
                var item = (MenuItem)FavoritesMenu.Items[index + 2];
                string address = entries.ElementAtOrDefault(index) ?? "";
                string label = address.Length > 60 ? address[..26] + "…" + address[^30..] :
                    address.Length > 0 ? address : $"位置 {index}（空）";
                item.Header = label.Replace("_", "__");
                System.Windows.Automation.AutomationProperties.SetName(item, address.Length == 0 ? label : address);
                item.ToolTip = address.Length > 0 ? address : null;
                item.IsEnabled = address.Length > 0;
            }
        };
    }

    private void NoteLocation(Location location)
    {
        if (workingCopies.ContainsKey(location.Path) ||
            string.Equals(recentFolders.FirstOrDefault(), location.Address, StringComparison.OrdinalIgnoreCase)) return;
        recentFolders = recentFolders.Prepend(location.Address).Distinct(StringComparer.OrdinalIgnoreCase).Take(100).ToArray();
        historyChanged = true;
    }

    private void SaveNavigationHistory()
    {
        if (!historyChanged) return;
        try { WriteFolderList(HistoryValue, recentFolders); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or System.Security.SecurityException) { }
    }

    private void SetFavorite(int slot)
    {
        if (busy || Current is not { } current || workingCopies.ContainsKey(current.Path)) return;
        try
        {
            string[] existing = ReadFolderList(ShortcutValue);
            var entries = new string[Math.Max(existing.Length, slot + 1)];
            Array.Fill(entries, "");
            existing.CopyTo(entries, 0);
            entries[slot] = current.Address;
            WriteFolderList(ShortcutValue, entries);
            Status.Text = $"已保存到收藏位置 {slot}";
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or System.Security.SecurityException)
        {
            MessageBox.Show(this, ex.Message, Title, MessageBoxButton.OK, MessageBoxImage.Warning);
        }
    }

    private async void OpenFavorite(int slot)
    {
        if (ReadFolderList(ShortcutValue).ElementAtOrDefault(slot) is { Length: > 0 } path)
            await RunWorkAsync("正在打开收藏位置…", token => OpenPathAsync(path, false, token));
    }

    private async void FolderHistoryClick(object sender, RoutedEventArgs e)
    {
        if (busy) return;
        var dialog = new Window
        {
            Owner = this, Title = "文件夹历史", Width = 570, Height = 370, WindowStartupLocation = WindowStartupLocation.CenterOwner,
            ShowInTaskbar = false, FontFamily = FontFamily, Foreground = Foreground,
            Background = (System.Windows.Media.Brush)FindResource("Raised")
        };
        var layout = new DockPanel { Margin = new Thickness(14) };
        var commands = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right,
            Margin = new Thickness(0, 9, 0, 0) };
        var clear = new Button { Content = "清空历史", IsEnabled = recentFolders.Length > 0 };
        var cancel = new Button { Content = "关闭", IsCancel = true };
        var open = new Button { Content = "打开", IsDefault = true, IsEnabled = recentFolders.Length > 0 };
        open.SetResourceReference(StyleProperty, "PrimaryButton");
        commands.Children.Add(clear);
        commands.Children.Add(cancel);
        commands.Children.Add(open);
        DockPanel.SetDock(commands, Dock.Bottom);
        layout.Children.Add(commands);
        var paths = new ListBox { ItemsSource = recentFolders, SelectedIndex = recentFolders.Length == 0 ? -1 : 0 };
        paths.SetResourceReference(BackgroundProperty, "Input");
        paths.SetResourceReference(ForegroundProperty, "Ink");
        System.Windows.Automation.AutomationProperties.SetName(paths, "文件夹历史");
        layout.Children.Add(paths);
        paths.SelectionChanged += (_, _) => open.IsEnabled = paths.SelectedItem is string;
        paths.MouseDoubleClick += (_, args) =>
        {
            if (args.OriginalSource is DependencyObject source && ItemsControl.ContainerFromElement(paths, source) is ListBoxItem)
                dialog.DialogResult = true;
        };
        open.Click += (_, _) => dialog.DialogResult = true;
        clear.Click += (_, _) =>
        {
            paths.ItemsSource = recentFolders = [];
            clear.IsEnabled = false;
            historyChanged = true;
            SaveNavigationHistory();
        };
        dialog.Content = layout;
        if (dialog.ShowDialog() == true && paths.SelectedItem is string path)
            await RunWorkAsync("正在打开历史位置…", token => OpenPathAsync(path, false, token));
    }

    private bool RunFavoriteShortcut(KeyEventArgs e)
    {
        if (!Keyboard.Modifiers.HasFlag(ModifierKeys.Alt)) return false;
        Key key = e.Key == Key.System ? e.SystemKey : e.Key;
        if (key is < Key.D0 or > Key.D9) return false;
        int slot = key - Key.D0;
        if (Keyboard.Modifiers == (ModifierKeys.Alt | ModifierKeys.Shift)) SetFavorite(slot);
        else if (Keyboard.Modifiers == ModifierKeys.Alt) OpenFavorite(slot);
        else return false;
        return true;
    }
}
