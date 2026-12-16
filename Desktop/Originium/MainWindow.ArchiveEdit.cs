using System.IO;
using System.Windows;

namespace Originium;

public partial class MainWindow
{
    private readonly Dictionary<string, ArchiveEditSession> workingCopies = new(StringComparer.OrdinalIgnoreCase);
    private readonly Dictionary<string, ArchiveUndo> archiveUndo = new(StringComparer.OrdinalIgnoreCase);
    private bool resolvingEdits;

    private async void StartWorkingCopyClick(object sender, RoutedEventArgs e)
    {
        if (busy || Current is not { IsArchive: true } current || workingCopies.ContainsKey(current.Path)) return;
        await RunWorkAsync("正在打开工作副本…", async token =>
        {
            ArchiveEditSession? edit = workingCopies.Values.FirstOrDefault(copy =>
                string.Equals(copy.Original, current.Path, StringComparison.OrdinalIgnoreCase));
            if (edit != null)
            {
                WorkspaceTab? tab = tabs.FirstOrDefault(candidate => candidate.Location.Path == edit.Working);
                await GoAsync(tab?.Location ?? current with { Path = edit.Working }, tab == null, 0, token, tab);
                return;
            }
            edit = await ArchiveEditSession.StartAsync(current.Path, token);
            workingCopies.Add(edit.Working, edit);
            try
            {
                if (Password(current.Path) is { } password) passwords[edit.Working] = password;
                await GoAsync(current with { Path = edit.Working }, true, 0, token);
            }
            catch
            {
                workingCopies.Remove(edit.Working);
                passwords.Remove(edit.Working);
                edit.Dispose();
                throw;
            }
        });
    }

    private async void SaveWorkingCopyClick(object sender, RoutedEventArgs e) => await FinishCurrentEditAsync(save: true);
    private async void DiscardWorkingCopyClick(object sender, RoutedEventArgs e) => await FinishCurrentEditAsync(save: false);

    private Task FinishCurrentEditAsync(bool save)
    {
        if (busy || Current is not { } current || !workingCopies.TryGetValue(current.Path, out ArchiveEditSession? edit))
            return Task.CompletedTask;
        return RunWorkAsync(save ? "正在保存工作副本…" : "正在放弃工作副本…", async token =>
        {
            if (!save && await edit.IsChangedAsync(token) &&
                MessageBox.Show(this, "放弃工作副本中的修改？", Title, MessageBoxButton.YesNo,
                    MessageBoxImage.Warning, MessageBoxResult.No) != MessageBoxResult.Yes) return;
            await FinishArchiveEditAsync(edit, save, token);
            await GoAsync(new(edit.Original, "", true), false, 0, token, force: true);
        });
    }

    private async Task FinishArchiveEditAsync(ArchiveEditSession edit, bool save, CancellationToken token)
    {
        if (save && await edit.SaveAsync(token) is { } undo)
            SaveUndo(edit.Original, undo);
        if (Password(edit.Working) is { } password && save) passwords[edit.Original] = password;
        passwords.Remove(edit.Working);
        foreach (WorkspaceTab tab in tabs) tab.RewriteArchive(edit.Working, edit.Original);
        workingCopies.Remove(edit.Working);
        if (archiveUndo.Remove(edit.Working, out ArchiveUndo? workingUndo)) workingUndo.Dispose();
        edit.Dispose();
    }

    private async Task MutateArchiveAsync(string path, Func<Task> mutation, CancellationToken token)
    {
        using PendingArchiveUndo? pending = await PendingArchiveUndo.CaptureAsync(path, token);
        await mutation();
        if (pending != null && await pending.CompleteAsync(token) is { } undo) SaveUndo(path, undo);
    }

    private void SaveUndo(string path, ArchiveUndo undo)
    {
        if (archiveUndo.Remove(path, out ArchiveUndo? previous)) previous.Dispose();
        archiveUndo.Add(path, undo);
    }

    private async void UndoArchiveEditClick(object sender, RoutedEventArgs e)
    {
        if (busy || Current is not { } current || !archiveUndo.TryGetValue(current.Path, out ArchiveUndo? undo)) return;
        await RunWorkAsync("正在撤销归档编辑…", async token =>
        {
            await undo.RestoreAsync(token);
            archiveUndo.Remove(current.Path);
            undo.Dispose();
            await GoAsync(current with { Folder = "" }, false, 0, token, force: true);
        });
    }

    private async Task ResolveEditsBeforeClosingAsync()
    {
        try
        {
            await RunWorkAsync("正在检查工作副本…", async token =>
            {
                Location? before = Current;
                foreach (ArchiveEditSession edit in workingCopies.Values.ToArray())
                {
                    bool save = false;
                    if (await edit.IsChangedAsync(token))
                    {
                        var choice = MessageBox.Show(this, $"保存对 {Path.GetFileName(edit.Original)} 的修改？",
                            Title, MessageBoxButton.YesNoCancel, MessageBoxImage.Question, MessageBoxResult.Cancel);
                        if (choice == MessageBoxResult.Cancel) break;
                        save = choice == MessageBoxResult.Yes;
                    }
                    await FinishArchiveEditAsync(edit, save, token);
                }
                if (workingCopies.Count > 0 && Current is { } current && current != before)
                    await GoAsync(current, false, 0, token, force: true);
            });
            if (workingCopies.Count == 0) Close();
            else RenderTabs();
        }
        finally { resolvingEdits = false; }
    }
}
