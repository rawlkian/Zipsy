using Microsoft.Win32;
using System.IO;
using System.Windows;
using System.Windows.Input;

namespace Originium;

public partial class MainWindow
{
    private async Task ExtractOnStartupAsync(string path)
    {
        await RunWorkAsync("正在解压…", token => ExtractBesideArchiveAsync(path, token));
        if (!closeWhenIdle) Close();
    }

    private Task ExtractBesideArchiveAsync(string path, CancellationToken token)
    {
        string archive = Path.GetFullPath(path);
        return WithPasswordAsync(archive, async password =>
        {
            await engine.ExtractAsync(archive, Path.GetDirectoryName(archive)!, [], password, token);
            return true;
        }, saveAfterExtraction: true);
    }

    private (string Archive, string[] Entries)[] GetExtractionTargets(bool selectedOnly)
    {
        if (Current is { IsArchive: true } location)
            return [(location.Path, selectedOnly ? Selected.Select(row => row.Path).ToArray() : [])];
        return Selected.Where(row => !row.IsFolder && IsArchiveFile(row.Name))
            .Select(row => (row.Path, Array.Empty<string>())).ToArray();
    }

    private void ExtractClick(object sender, RoutedEventArgs e) => ExtractArchives(false);
    private void ExtractSelectedClick(object sender, RoutedEventArgs e) => ExtractArchives(true);

    private void ExtractArchives(bool selectedOnly, WorkspaceRow? single = null)
    {
        if (busy) return;
        var targets = single != null && Current is { IsArchive: true } current
            ? new[] { (Archive: current.Path, Entries: new[] { single.Path }) }
            : GetExtractionTargets(selectedOnly);
        if (targets.Length == 0 || (selectedOnly && targets[0].Entries.Length == 0)) return;
        var dialog = new ExtractionWindow(targets[0].Archive, targets.Length,
            Current?.IsArchive == true && Selected.Length > 0, selectedOnly) { Owner = this };
        if (dialog.ShowDialog() != true) return;
        if (Current is { IsArchive: true } opened)
            targets = dialog.SelectedOnly && single != null
                ? [(opened.Path, [single.Path])]
                : GetExtractionTargets(dialog.SelectedOnly);
        bool smart = dialog.Smart;
        string outputPath = dialog.DestinationPath;
        var progressWindow = new ExtractionProgressWindow(targets[0].Archive, targets.Length)
        {
            Owner = this,
            DeleteArchiveAfterFinish = dialog.DeleteArchiveAfterFinish
        };
        progressWindow.ExecuteAsync = async token =>
        {
            busy = true;
            Status.Text = "正在解压…";
            WorkProgress.Visibility = Visibility.Visible;
            UpdateButtons();
            try
            {
                for (int i = 0; i < targets.Length; i++)
                {
                    (string path, string[] entries) = targets[i];
                    progressWindow.Report(i + 1, targets.Length, Path.GetFileName(path));
                    int completed = i;
                    var progress = new Progress<int>(percent => progressWindow.ReportPercent(completed, targets.Length, percent));
                    string extractedTo = await WithPasswordAsync(path, async password =>
                    {
                        string output = smart
                            ? SmartDestination(outputPath, path, entries.Length == 0
                                ? await engine.ListAsync(path, password, token)
                                : entries.Select(entry => new ArchiveEntry(entry, false, null, null, "", "", "", false, "", "")).ToArray())
                            : outputPath;
                        progressWindow.ReportOutput(output);
                        await engine.ExtractAsync(path, output, entries, password, token, progress, () => progressWindow.LowPriority);
                        return output;
                    }, saveAfterExtraction: true);
                    if (progressWindow.DeleteArchiveAfterFinish && File.Exists(path))
                        Microsoft.VisualBasic.FileIO.FileSystem.DeleteFile(path,
                            Microsoft.VisualBasic.FileIO.UIOption.OnlyErrorDialogs,
                            Microsoft.VisualBasic.FileIO.RecycleOption.SendToRecycleBin);
                    Status.Text = $"已解压到 {extractedTo}";
                    progressWindow.ReportPercent(i + 1, targets.Length, 0);
                }
                if (dialog.DeleteArchiveAfterFinish && Current is { } location)
                {
                    ClearSelectionAfterDelete();
                    if (location.IsArchive && !File.Exists(location.Path))
                        await OpenPathAsync(Path.GetDirectoryName(location.Path)!, false, token);
                    else if (!location.IsArchive)
                        await GoAsync(location, false, 0, token, force: true);
                }
            }
            finally
            {
                busy = false;
                WorkProgress.Visibility = Visibility.Collapsed;
                UpdateButtons();
            }
        };
        progressWindow.ShowDialog();
    }

    private static string SmartDestination(string destination, string archive, IReadOnlyList<ArchiveEntry> entries)
    {
        var paths = entries.Where(entry => entry.Path.Length > 0).ToArray();
        if (paths.Length == 0 || paths.Length == 1) return destination;
        string first = paths[0].Path.Replace('\\', '/').Trim('/').Split('/')[0];
        bool oneRoot = first.Length > 0 && paths.All(entry =>
        {
            string path = entry.Path.Replace('\\', '/').Trim('/');
            return path.StartsWith(first + "/", StringComparison.OrdinalIgnoreCase) ||
                (entry.IsFolder && path.Equals(first, StringComparison.OrdinalIgnoreCase));
        });
        if (oneRoot) return destination;
        string basis = Path.Combine(destination, ArchiveFolderName(archive));
        if (!Directory.Exists(basis) && !File.Exists(basis)) return basis;
        for (int number = 2; ; number++)
        {
            string next = $"{basis} ({number})";
            if (!Directory.Exists(next) && !File.Exists(next)) return next;
        }
    }

    private static string ArchiveFolderName(string archive)
    {
        string name = Path.GetFileName(archive);
        foreach (string extension in new[] { ".tar.gz", ".tar.bz2", ".tar.xz", ".tar.zst", ".tar.lzma", ".tgz", ".tbz2", ".txz" })
            if (name.EndsWith(extension, StringComparison.OrdinalIgnoreCase))
                return name[..^extension.Length];
        return Path.GetFileNameWithoutExtension(name);
    }

    private void ExtractItemClick(object sender, RoutedEventArgs e)
    {
        if (previewRow != null) ExtractArchives(true, previewRow);
    }

    private async void TestClick(object sender, RoutedEventArgs e) => await TestAsync(null);
    private async void TestItemClick(object sender, RoutedEventArgs e)
    {
        if (previewRow != null) await TestAsync(previewRow);
    }

    private async Task TestAsync(WorkspaceRow? single)
    {
        var targets = GetExtractionTargets(false);
        if (targets.Length == 0) return;
        await RunWorkAsync("正在校验…", async token =>
        {
            foreach (var target in targets)
                await WithPasswordAsync(target.Archive, async password =>
                {
                    await engine.TestAsync(target.Archive, password, token, single?.Path);
                    return true;
                });
            Status.Text = "校验完成，归档未报告错误";
        });
    }

    private async void CreateClick(object sender, RoutedEventArgs e)
    {
        if (busy) return;
        string[] paths = Current?.IsArchive == false ? Selected.Select(row => row.Path).ToArray() : [];
        await CreateArchiveAsync(paths);
    }

    private async void CreateFromFolderClick(object sender, RoutedEventArgs e)
    {
        if (busy) return;
        await CreateArchiveAsync([]);
    }

    private async Task CreateArchiveAsync(string[] paths)
    {
        string directory = Current is { IsArchive: false } location ? location.Path :
            paths.Length > 0 ? Path.GetDirectoryName(paths[0]) ?? Environment.GetFolderPath(Environment.SpecialFolder.UserProfile) :
            Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        var optionsWindow = new CompressionOptionsWindow(paths, directory) { Owner = this };
        if (optionsWindow.ShowDialog() != true) return;
        paths = optionsWindow.Sources;
        string output = optionsWindow.OutputPath;
        string format = optionsWindow.Format;
        CompressionOptions options = optionsWindow.Options;
        await RunWorkAsync("正在创建归档…", async token =>
        {
            string outputDirectory = Path.GetDirectoryName(output)!;
            bool outputInsideSource = paths.Any(path => Directory.Exists(path) &&
                (string.Equals(outputDirectory, path, StringComparison.OrdinalIgnoreCase) ||
                 outputDirectory.StartsWith(path.TrimEnd(Path.DirectorySeparatorChar) + Path.DirectorySeparatorChar,
                     StringComparison.OrdinalIgnoreCase)));
            string stagingRoot = outputInsideSource ? Path.GetTempPath() : outputDirectory;
            if (paths.Any(path => Directory.Exists(path) &&
                (string.Equals(stagingRoot.TrimEnd(Path.DirectorySeparatorChar), path.TrimEnd(Path.DirectorySeparatorChar), StringComparison.OrdinalIgnoreCase) ||
                 stagingRoot.StartsWith(path.TrimEnd(Path.DirectorySeparatorChar) + Path.DirectorySeparatorChar,
                     StringComparison.OrdinalIgnoreCase))))
                throw new IOException("无法在待压缩文件夹之外创建临时文件，请选择其他保存位置。");
            string stagingDirectory = Path.Combine(stagingRoot, $".originium-create-{Guid.NewGuid():N}");
            Directory.CreateDirectory(stagingDirectory);
            string staging = Path.Combine(stagingDirectory, Path.GetFileName(output));
            string published = output;
            try
            {
                if (paths.Length == 0) await ArchiveEngine.CreateEmptyAsync(staging, format, token);
                else await engine.AddAsync(staging, paths, format, options.Password, token, options: options);
                if (options.VolumeSize == null)
                {
                    if (!outputInsideSource) File.Move(staging, output, overwrite: true);
                    else
                    {
                        string publishTemp = Path.Combine(outputDirectory, $".originium-publish-{Guid.NewGuid():N}");
                        try
                        {
                            File.Copy(staging, publishTemp);
                            File.Move(publishTemp, output, overwrite: true);
                        }
                        finally { if (File.Exists(publishTemp)) File.Delete(publishTemp); }
                    }
                }
                else
                {
                    string prefix = Path.GetFileName(output) + ".";
                    string[] parts = Directory.EnumerateFiles(stagingDirectory)
                        .Where(path => Path.GetFileName(path).StartsWith(prefix, StringComparison.OrdinalIgnoreCase) &&
                            Path.GetFileName(path)[prefix.Length..] is { Length: > 0 } suffix &&
                            suffix.All(char.IsAsciiDigit) && int.TryParse(suffix, out int number) && number > 0)
                        .OrderBy(path => int.Parse(Path.GetFileName(path)[prefix.Length..])).ToArray();
                    if (parts.Length == 0 || parts.Select((path, index) =>
                            int.Parse(Path.GetFileName(path)[prefix.Length..]) != index + 1).Any(invalid => invalid))
                        throw new IOException("压缩引擎没有生成完整的连续分卷。");
                    if (File.Exists(output) || Directory.Exists(output) ||
                        Directory.EnumerateFiles(outputDirectory, prefix + "*").Any(path =>
                            Path.GetFileName(path).StartsWith(prefix, StringComparison.OrdinalIgnoreCase) &&
                            Path.GetFileName(path)[prefix.Length..] is { Length: > 0 } suffix && suffix.All(char.IsAsciiDigit)))
                        throw new IOException("同名归档或分卷已存在，请更换输出名称。");
                    string[] targets = parts.Select(path => Path.Combine(outputDirectory, Path.GetFileName(path))).ToArray();
                    if (targets.Any(Directory.Exists)) throw new IOException("目标目录中已有同名分卷目录。");
                    var moved = new List<string>();
                    try
                    {
                        for (int index = 0; index < parts.Length; index++)
                        {
                            token.ThrowIfCancellationRequested();
                            if (!outputInsideSource) File.Move(parts[index], targets[index]);
                            else
                            {
                                string publishTemp = Path.Combine(outputDirectory, $".originium-publish-{Guid.NewGuid():N}");
                                try
                                {
                                    File.Copy(parts[index], publishTemp);
                                    File.Move(publishTemp, targets[index]);
                                }
                                finally { if (File.Exists(publishTemp)) File.Delete(publishTemp); }
                            }
                            moved.Add(targets[index]);
                        }
                    }
                    catch
                    {
                        foreach (string path in moved)
                            try { File.Delete(path); } catch (IOException) { } catch (UnauthorizedAccessException) { }
                        throw;
                    }
                    published = targets[0];
                }
            }
            finally
            {
                string safeDirectory = Path.GetFullPath(stagingDirectory);
                if (!safeDirectory.StartsWith(Path.GetFullPath(stagingRoot).TrimEnd(Path.DirectorySeparatorChar) + Path.DirectorySeparatorChar,
                        StringComparison.OrdinalIgnoreCase)) throw new IOException("临时目录越过输出目录。请手动检查。");
                try { Directory.Delete(safeDirectory, recursive: true); } catch (IOException) { } catch (UnauthorizedAccessException) { }
            }
            if (options.Password != null) passwords[published] = options.Password;
            else passwords.Remove(published);
            await GoAsync(new(published, "", true), true, 0, token, force: true);
            Status.Text = $"已创建 {Path.GetFileName(published)}";
        });
    }

    private async void AddClick(object sender, RoutedEventArgs e)
    {
        if (busy || Current is not { IsArchive: true } current) return;
        var picker = new OpenFileDialog { Multiselect = true, Title = "向归档添加文件", Filter = "所有文件|*.*" };
        if (picker.ShowDialog(this) == true) await AddPathsAsync(current, picker.FileNames);
    }

    private Task AddPathsAsync(Location current, string[] paths)
    {
        if (paths.Any(path => string.Equals(path, current.Path, StringComparison.OrdinalIgnoreCase))) return Task.CompletedTask;
        return RunWorkAsync("正在更新归档…", async token =>
        {
            await WithPasswordAsync(current.Path, async password =>
            {
                await MutateArchiveAsync(current.Path, () => engine.AddAsync(current.Path, paths, null, password, token, current.Folder), token);
                return true;
            });
            await GoAsync(current, false, 0, token, force: true);
        });
    }

    private async void DeleteClick(object sender, RoutedEventArgs e)
    {
        if (busy || Current is not { } current || Selected.Length == 0) return;
        string[] paths = Selected.Where(row => rows.Contains(row) &&
            (current.IsArchive || (row.IsFolder ? Directory.Exists(row.Path) : File.Exists(row.Path))))
            .Select(row => row.Path).ToArray();
        if (paths.Length == 0) { ClearSelectionAfterDelete(); return; }
        string question = current.IsArchive ? $"从归档中删除选中的 {paths.Length} 项？" : $"将选中的 {paths.Length} 项移入回收站？";
        if (MessageBox.Show(this, question, Title,
            MessageBoxButton.YesNo, MessageBoxImage.Warning, MessageBoxResult.No) != MessageBoxResult.Yes) return;
        await RunWorkAsync("正在删除…", async token =>
        {
            if (current.IsArchive) await WithPasswordAsync(current.Path, async password =>
            {
                await MutateArchiveAsync(current.Path, () => engine.DeleteAsync(current.Path, paths, password, token), token);
                return true;
            });
            else await RecycleAsync(paths, token);
            ClearSelectionAfterDelete();
            await GoAsync(current, false, 0, token, force: true);
        });
    }

    private void ClearSelectionAfterDelete()
    {
        applyingRows = true;
        try
        {
            if (secondaryActive)
            {
                SecondaryList.UnselectAll();
                SecondaryGridList.UnselectAll();
            }
            else
            {
                DetailsList.UnselectAll();
                GridList.UnselectAll();
            }
            activePreviewRow = null;
        }
        finally { applyingRows = false; }
        UpdateSelection();
    }

    private void PropertiesClick(object sender, RoutedEventArgs e)
    {
        if (Current is { IsArchive: true } current)
        {
            long original = archiveEntries.Where(entry => !entry.IsFolder).Aggregate(0L, (sum, entry) => SafeAdd(sum, entry.Size ?? 0));
            MessageBox.Show(this, $"{current.Path}\n\n文件数  {archiveEntries.Count(entry => !entry.IsFolder)}\n原始大小  {WorkspaceRow.ByteSize(original)}\n归档大小  {WorkspaceRow.ByteSize(new FileInfo(current.Path).Length)}",
                "归档属性");
        }
        else if (Selected.FirstOrDefault() is { } row)
            MessageBox.Show(this, $"{row.Path}\n\n大小  {row.SizeLabel}\n修改日期  {row.ModifiedLabel}", "属性");
    }

    private void WindowDragOver(object sender, DragEventArgs e)
    {
        if (e.Data.GetDataPresent(FileBoxWindow.WorkspaceDragFormat, false))
        {
            bool? target = DropPane(e);
            bool? source = e.Data.GetData(FileBoxWindow.WorkspaceDragFormat, false) switch
            {
                string marker when marker == "left" || marker.StartsWith("left:", StringComparison.Ordinal) => false,
                string marker when marker == "right" || marker.StartsWith("right:", StringComparison.Ordinal) => true,
                _ => null
            };
            if (!busy && twoPanes && target.HasValue && source.HasValue && target != source)
            {
                ActivatePane(target.Value);
                bool move = Keyboard.Modifiers.HasFlag(ModifierKeys.Shift);
                e.Effects = move && e.AllowedEffects.HasFlag(DragDropEffects.Move) ? DragDropEffects.Move : DragDropEffects.Copy;
            }
            else e.Effects = DragDropEffects.None;
            e.Handled = true;
            return;
        }
        ActivateDropPane(e);
        e.Effects = !busy && e.Data.GetDataPresent(DataFormats.FileDrop) ?
            (Current?.IsArchive == true ? DragDropEffects.Copy : DragDropEffects.Link) : DragDropEffects.None;
        e.Handled = true;
    }

    private async void WindowDrop(object sender, DragEventArgs e)
    {
        if (e.Data.GetDataPresent(FileBoxWindow.WorkspaceDragFormat, false))
        {
            e.Handled = true;
            object? data = e.Data.GetData(FileBoxWindow.WorkspaceDragFormat, false);
            bool? source = data switch
            {
                string marker when marker == "left" || marker.StartsWith("left:", StringComparison.Ordinal) => false,
                string marker when marker == "right" || marker.StartsWith("right:", StringComparison.Ordinal) => true,
                _ => null
            };
            bool? target = DropPane(e);
            if (busy || !twoPanes || !source.HasValue || !target.HasValue || source == target) return;
            if (data is string dragMarker) FileBoxArchiveDrag.AcceptInternalDrop(dragMarker);
            ActivatePane(source.Value);
            try { await TransferAsync(e.Effects.HasFlag(DragDropEffects.Move)); }
            finally { ActivatePane(target.Value); }
            return;
        }
        ActivateDropPane(e);
        if (busy || e.Data.GetData(DataFormats.FileDrop) is not string[] paths || paths.Length == 0) return;
        e.Handled = true;
        if (Current is { IsArchive: true } current && ActualWidth > 0 &&
            e.GetPosition(this).Y > 165 && !Keyboard.Modifiers.HasFlag(ModifierKeys.Control))
            await AddPathsAsync(current, paths);
        else if (paths.All(path => File.Exists(path) && IsArchiveFile(path) || Directory.Exists(path)))
            await RunWorkAsync("正在打开拖入的文件…", async token =>
            {
                foreach (string path in paths) await OpenPathAsync(path, true, token);
            });
        else await CreateArchiveAsync(paths);
    }

    private void ActivateDropPane(DragEventArgs e)
    {
        if (DropPane(e) is { } target) ActivatePane(target);
    }

    private bool? DropPane(DragEventArgs e)
    {
        if (!twoPanes || !SecondaryPane.IsVisible) return null;
        Point right = e.GetPosition(SecondaryPane);
        if (right.X >= 0 && right.X < SecondaryPane.ActualWidth && right.Y >= 0 && right.Y < SecondaryPane.ActualHeight) return true;
        Point left = e.GetPosition(PrimaryPane);
        if (left.X >= 0 && left.X < PrimaryPane.ActualWidth && left.Y >= 0 && left.Y < PrimaryPane.ActualHeight) return false;
        return null;
    }
}


