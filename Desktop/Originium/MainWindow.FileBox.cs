using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;

namespace Originium;

public partial class MainWindow
{
    private Point? fileDragOrigin;

    private void FileBoxClick(object sender, RoutedEventArgs e) => ((App)Application.Current).ShowFileBox();

    private async void SendToFileBoxClick(object sender, RoutedEventArgs e)
    {
        if (Current is { } current && Selected is { Length: > 0 } selected)
            await SendToFileBoxAsync(current, selected);
    }

    private Task SendToFileBoxAsync(Location current, WorkspaceRow[] selected) => RunWorkAsync("正在添加到文件盒…", async token =>
    {
        if (!current.IsArchive)
        {
            FileBoxStore.Add(selected.Select(row => row.Path));
            FileBoxNative.NotifyReferencesChanged();
            Status.Text = "已添加到文件盒";
            return;
        }

        string root = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
            "Originium", "File Box Staging");
        string staging = Path.Combine(root, Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(staging);
        bool kept = false;
        try
        {
            string[] files = await StageArchiveSelectionAsync(current, selected, staging, token);
            FileBoxStore.Add(files);
            FileBoxNative.NotifyReferencesChanged();
            kept = true;
            Status.Text = "已添加到文件盒";
        }
        finally
        {
            if (!kept)
                try { Directory.Delete(staging, recursive: true); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        }
    });

    private async Task<string[]> StageArchiveSelectionAsync(Location current, WorkspaceRow[] selected, string staging, CancellationToken token)
    {
        string folder = Path.GetFullPath(Path.Combine(staging, current.Folder.Replace('/', Path.DirectorySeparatorChar)));
        if (!string.Equals(folder, staging, StringComparison.OrdinalIgnoreCase) &&
            !folder.StartsWith(staging + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))
            throw new IOException("当前归档路径无法用于此操作。");
        await WithPasswordAsync(current.Path, async password =>
        {
            await engine.ExtractAsync(current.Path, staging, selected.Select(row => row.Path).ToArray(), password, token);
            return true;
        }, saveAfterExtraction: true);
        string[] files = Directory.Exists(folder) ? Directory.GetFileSystemEntries(folder) : [];
        if (files.Length == 0) throw new IOException("未提取到可用的项目。");
        return files;
    }

    private void FileDragStart(object sender, MouseButtonEventArgs e)
    {
        fileDragOrigin = e.OriginalSource is DependencyObject source && source is not CheckBox &&
                         ItemsControl.ContainerFromElement(CurrentList, source) is ListBoxItem
            ? e.GetPosition(CurrentList) : null;
    }

    private async void FileDragMove(object sender, MouseEventArgs e)
    {
        if (busy || e.LeftButton != MouseButtonState.Pressed || fileDragOrigin is not Point start) return;
        ListBox list = CurrentList;
        Vector delta = e.GetPosition(list) - start;
        if (Math.Abs(delta.X) < SystemParameters.MinimumHorizontalDragDistance &&
            Math.Abs(delta.Y) < SystemParameters.MinimumVerticalDragDistance) return;
        fileDragOrigin = null;
        if (Current is not { } current || Selected is not { Length: > 0 } selected) return;
        if (current.IsArchive)
        {
            await FileBoxArchiveDrag.DragAsync(list, () => SendToFileBoxAsync(current, selected), secondaryActive ? "right" : "left");
        }
        else
        {
            var data = new DataObject(DataFormats.FileDrop, selected.Select(row => row.Path).ToArray());
            data.SetData(FileBoxWindow.WorkspaceDragFormat, secondaryActive ? "right" : "left", false);
            DragDrop.DoDragDrop(list, data, DragDropEffects.Copy | DragDropEffects.Move | DragDropEffects.Link);
        }
    }
}
