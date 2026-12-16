using Microsoft.VisualBasic.FileIO;
using Microsoft.Win32;
using System.IO;
using System.Windows;
using System.Windows.Controls;

namespace Originium;

public partial class MainWindow
{
    private void InitializeChecksumMenu()
    {
        foreach (string method in new[] { "CRC32", "CRC64", "XXH64", "MD5", "SHA1", "SHA256", "SHA384", "SHA512", "SHA3-256", "BLAKE2sp", "*" })
        {
            var item = new MenuItem { Header = method == "*" ? "全部算法" : method };
            item.Click += async (_, _) => await CalculateChecksumAsync(method);
            ChecksumMenu.Items.Add(item);
        }
    }

    private string? AskFileName(string title, string initial, Func<string, bool>? validate = null)
    {
        var dialog = new Window
        {
            Owner = this, Title = title, Width = 380, SizeToContent = SizeToContent.Height, ResizeMode = ResizeMode.NoResize,
            WindowStartupLocation = WindowStartupLocation.CenterOwner, ShowInTaskbar = false,
            Background = (System.Windows.Media.Brush)FindResource("Raised"), Foreground = Foreground, FontFamily = FontFamily
        };
        var panel = new StackPanel { Margin = new Thickness(16) };
        var name = new TextBox { Text = initial, Margin = new Thickness(0, 0, 0, 8), Padding = new Thickness(6) };
        name.SetResourceReference(BackgroundProperty, "Input");
        System.Windows.Automation.AutomationProperties.SetName(name, validate == null ? "文件名" : title);
        var hint = new TextBlock { Text = validate == null ? "请输入有效的文件名。" : "请输入有效的分卷大小，例如 100M。",
            Visibility = Visibility.Collapsed };
        hint.SetResourceReference(ForegroundProperty, "Muted");
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right };
        var cancel = new Button { Content = "取消", IsCancel = true, MinWidth = 64 };
        var confirm = new Button { Content = "确定", IsDefault = true, MinWidth = 64, Margin = new Thickness(6, 0, 0, 0) };
        confirm.SetResourceReference(StyleProperty, "PrimaryButton");
        confirm.Click += (_, _) =>
        {
            string candidate = name.Text;
            bool valid = validate?.Invoke(candidate) ?? (candidate.Length > 0 && !candidate.EndsWith('.') &&
                !candidate.EndsWith(' ') && candidate.IndexOfAny(Path.GetInvalidFileNameChars()) < 0);
            if (!valid)
            {
                hint.Visibility = Visibility.Visible;
                name.Focus();
                return;
            }
            dialog.DialogResult = true;
        };
        buttons.Children.Add(cancel);
        buttons.Children.Add(confirm);
        panel.Children.Add(name);
        panel.Children.Add(hint);
        panel.Children.Add(buttons);
        dialog.Content = panel;
        DialogChrome.Apply(dialog);
        dialog.Loaded += (_, _) => { name.Focus(); name.SelectAll(); };
        return dialog.ShowDialog() == true ? name.Text : null;
    }

    private async void RenameClick(object sender, RoutedEventArgs e)
    {
        if (busy || Current is not { } current || Selected is not [var row]) return;
        string? name = AskFileName("重命名", row.Name);
        if (name == null || name == row.Name) return;
        string destination = ItemPath(current, name);
        await RunWorkAsync("正在重命名…", async token =>
        {
            if (current.IsArchive)
            {
                if (rows.Any(other => other != row && string.Equals(other.Name, name, StringComparison.OrdinalIgnoreCase)))
                    throw new IOException("已有同名项目。");
                await WithPasswordAsync(current.Path, async password =>
                {
                    await MutateArchiveAsync(current.Path, () => engine.RenameAsync(current.Path, row.Path, destination, password, token), token);
                    return true;
                });
            }
            else if (row.IsFolder) FileSystem.RenameDirectory(row.Path, name);
            else FileSystem.RenameFile(row.Path, name);
            await GoAsync(current, false, 0, token, force: true);
        });
    }

    private async void CreateFolderClick(object sender, RoutedEventArgs e) => await CreateEntryAsync(folder: true);
    private async void CreateFileClick(object sender, RoutedEventArgs e) => await CreateEntryAsync(folder: false);

    private async Task CreateEntryAsync(bool folder)
    {
        if (busy || Current is not { } current) return;
        string? name = AskFileName(folder ? "新建文件夹" : "新建文件", folder ? "新建文件夹" : "新建文件.txt");
        if (name == null) return;
        await RunWorkAsync("正在新建…", async token =>
        {
            if (rows.Any(row => string.Equals(row.Name, name, StringComparison.OrdinalIgnoreCase)))
                throw new IOException("已有同名项目。");
            if (current.IsArchive)
            {
                using TemporaryDirectory staging = new("originium-create-entry-");
                string source = Path.Combine(staging.Path, name);
                CreateEntryOnDisk(source, folder);
                await WithPasswordAsync(current.Path, async password =>
                {
                    await MutateArchiveAsync(current.Path, () => engine.AddAsync(current.Path, [source], null, password, token, current.Folder), token);
                    return true;
                });
            }
            else CreateEntryOnDisk(ItemPath(current, name), folder);
            await GoAsync(current, false, 0, token, force: true);
        });
    }

    private static void CreateEntryOnDisk(string path, bool folder)
    {
        if (folder) Directory.CreateDirectory(path);
        else using (File.Open(path, FileMode.CreateNew, FileAccess.Write)) { }
    }

    private static string ItemPath(Location current, string name) => !current.IsArchive ? Path.Combine(current.Path, name) :
        current.Folder.Length == 0 ? name : current.Folder + "/" + name;

    private async void CopyToClick(object sender, RoutedEventArgs e) => await TransferAsync(move: false);
    private async void MoveToClick(object sender, RoutedEventArgs e) => await TransferAsync(move: true);

    private async Task TransferAsync(bool move)
    {
        if (busy || Current is not { } current || Selected is not { Length: > 0 } selected) return;
        Location? opposite = twoPanes ? (secondaryActive ? active?.Location : secondaryTab?.Location) : null;
        if (opposite is { IsArchive: true } && current.IsArchive &&
            string.Equals(opposite.Path, current.Path, StringComparison.OrdinalIgnoreCase))
        {
            MessageBox.Show(this, "无法在同一归档的两个面板之间复制条目。", Title);
            return;
        }
        string? targetFolder = opposite is { IsArchive: false } ? opposite.Path : null;
        if (opposite == null)
        {
            var dialog = new OpenFolderDialog { Title = move ? "移动到" : "复制到" };
            if (dialog.ShowDialog(this) != true) return;
            targetFolder = dialog.FolderName;
        }
        await RunWorkAsync(move ? "正在移动…" : "正在复制…", async token =>
        {
            using TemporaryDirectory? staging = current.IsArchive ? new("originium-transfer-") : null;
            string[] paths = staging == null ? selected.Select(row => row.Path).ToArray() :
                await StageArchiveSelectionAsync(current, selected, staging.Path, token);
            bool moveOutOfArchive = move && staging != null;
            if (moveOutOfArchive && (paths.Length != selected.Length ||
                !paths.Select(Path.GetFileName).ToHashSet(StringComparer.OrdinalIgnoreCase).SetEquals(selected.Select(row => row.Name))))
                throw new IOException("归档条目无法按原名称完整提取，未移动项目。");
            if (opposite is { IsArchive: true } destination)
                await WithPasswordAsync(destination.Path, async password =>
                {
                    await MutateArchiveAsync(destination.Path,
                        () => engine.AddAsync(destination.Path, paths, null, password, token, destination.Folder), token);
                    return true;
                });
            else await Task.Run(() =>
            {
                foreach (string path in paths)
                {
                    token.ThrowIfCancellationRequested();
                    string target = Path.Combine(targetFolder!, Path.GetFileName(path));
                    if (moveOutOfArchive)
                    {
                        if (Directory.Exists(path)) FileSystem.CopyDirectory(path, target, overwrite: false);
                        else FileSystem.CopyFile(path, target, overwrite: false);
                    }
                    else TransferFile(path, target, move);
                }
            }, token);
            if (moveOutOfArchive)
                await WithPasswordAsync(current.Path, async password =>
                {
                    await MutateArchiveAsync(current.Path,
                        () => engine.DeleteAsync(current.Path, selected.Select(row => row.Path).ToArray(), password, token), token);
                    return true;
                });
            else if (move && opposite is { IsArchive: true }) await RecycleAsync(paths, token);
            if (move) await GoAsync(current, false, 0, token, force: true);
            if (opposite != null) await RefreshOppositePaneAsync(token);
        });
    }

    private static void TransferFile(string source, string target, bool move)
    {
        if (Directory.Exists(source))
        {
            if (move) FileSystem.MoveDirectory(source, target, UIOption.AllDialogs, UICancelOption.ThrowException);
            else FileSystem.CopyDirectory(source, target, UIOption.AllDialogs, UICancelOption.ThrowException);
        }
        else if (move) FileSystem.MoveFile(source, target, UIOption.AllDialogs, UICancelOption.ThrowException);
        else FileSystem.CopyFile(source, target, UIOption.AllDialogs, UICancelOption.ThrowException);
    }

    private static Task RecycleAsync(IEnumerable<string> paths, CancellationToken token) => Task.Run(() =>
    {
        foreach (string path in paths)
        {
            token.ThrowIfCancellationRequested();
            if (Directory.Exists(path)) FileSystem.DeleteDirectory(path, UIOption.OnlyErrorDialogs, RecycleOption.SendToRecycleBin);
            else FileSystem.DeleteFile(path, UIOption.OnlyErrorDialogs, RecycleOption.SendToRecycleBin);
        }
    }, token);

    private async Task CalculateChecksumAsync(string method)
    {
        if (busy || Current is not { } current || Selected is not { Length: > 0 } selected) return;
        await RunWorkAsync("正在计算校验和…", async token =>
        {
            using TemporaryDirectory? staging = current.IsArchive ? new("originium-checksum-") : null;
            string[] paths = staging == null ? selected.Select(row => row.Path).ToArray() :
                await StageArchiveSelectionAsync(current, selected, staging.Path, token);
            string results = await engine.HashAsync(paths, method, token);
            var output = new TextBox { IsReadOnly = true, Text = results, Padding = new Thickness(12), TextWrapping = TextWrapping.Wrap,
                VerticalScrollBarVisibility = ScrollBarVisibility.Auto, FontFamily = new("Cascadia Mono, Consolas") };
            var dialog = new Window { Owner = this, Title = "校验和", Content = output, Width = 680, Height = 420,
                WindowStartupLocation = WindowStartupLocation.CenterOwner, ShowInTaskbar = false };
            DialogChrome.Apply(dialog);
            dialog.ShowDialog();
        });
    }

    private sealed class TemporaryDirectory(string prefix) : IDisposable
    {
        internal string Path { get; } = AppPreferencesStore.CreateTempDirectory(prefix).FullName;
        public void Dispose()
        {
            try { Directory.Delete(Path, recursive: true); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        }
    }
}
