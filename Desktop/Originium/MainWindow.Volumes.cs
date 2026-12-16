using Microsoft.Win32;
using System.IO;
using System.Windows;

namespace Originium;

public partial class MainWindow
{
    private async void SplitFileClick(object sender, RoutedEventArgs e)
    {
        if (busy || Current is not { IsArchive: false } current || Selected is not [{ IsFolder: false } row]) return;
        string? size = AskFileName("分卷大小", "100M", value => FileVolumes.ParseSizes(value) != null);
        if (size == null) return;
        var dialog = new OpenFolderDialog { Title = "分卷保存到", InitialDirectory = current.Path };
        if (dialog.ShowDialog(this) != true) return;
        await RunWorkAsync("正在分割文件…", async token =>
        {
            int count = await FileVolumes.SplitAsync(row.Path, dialog.FolderName, FileVolumes.ParseSizes(size)!, token);
            await GoAsync(current, false, 0, token, force: true);
            Status.Text = $"已创建 {count} 个分卷";
        });
    }

    private async void CombineFilesClick(object sender, RoutedEventArgs e)
    {
        if (busy || Current is not { IsArchive: false } current || Selected is not [{ IsFolder: false } row] ||
            !FileVolumes.IsFirstPart(row.Path)) return;
        var dialog = new SaveFileDialog { Title = "合并文件", FileName = Path.GetFileNameWithoutExtension(row.Path), InitialDirectory = current.Path };
        if (dialog.ShowDialog(this) != true) return;
        await RunWorkAsync("正在合并分卷…", async token =>
        {
            int count = await FileVolumes.CombineAsync(row.Path, dialog.FileName, token);
            await GoAsync(current, false, 0, token, force: true);
            Status.Text = $"已合并 {count} 个分卷";
        });
    }
}
