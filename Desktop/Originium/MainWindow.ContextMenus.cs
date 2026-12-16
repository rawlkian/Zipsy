using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;

namespace Originium;

public partial class MainWindow
{
    private ListBox? pendingContextList;
    private WorkspaceRow? pendingContextRow;

    private void InitializeFileContextMenus()
    {
        foreach (ListBox list in new ListBox[] { DetailsList, GridList, SecondaryList, SecondaryGridList })
        {
            list.ContextMenu = new ContextMenu { Style = (Style)FindResource("FileContextMenu") };
            list.PreviewMouseRightButtonDown += FileRowRightButtonDown;
            list.ContextMenuOpening += FileContextMenuOpening;
        }
    }

    private static WorkspaceRow? RowAt(ListBox list, DependencyObject? source)
    {
        if (source == null) return null;
        return ItemsControl.ContainerFromElement(list, source) is ListBoxItem { DataContext: WorkspaceRow row } ? row : null;
    }

    private void FileRowRightButtonDown(object sender, MouseButtonEventArgs e)
    {
        if (sender is not ListBox list) return;
        HideHoverPreview();
        pendingContextList = list;
        pendingContextRow = RowAt(list, e.OriginalSource as DependencyObject);
        if (pendingContextRow == null) return;

        ActivatePane(ReferenceEquals(list, SecondaryList) || ReferenceEquals(list, SecondaryGridList));
        if (!list.SelectedItems.Contains(pendingContextRow)) list.SelectedItem = pendingContextRow;
        activePreviewRow = pendingContextRow;
        UpdateSelection();
    }

    private void FileContextMenuOpening(object sender, ContextMenuEventArgs e)
    {
        if (sender is not ListBox list || list.ContextMenu is not { } menu) return;
        bool clickedEmptySpace = ReferenceEquals(pendingContextList, list) && pendingContextRow == null;
        WorkspaceRow? row = RowAt(list, e.OriginalSource as DependencyObject)
            ?? (ReferenceEquals(pendingContextList, list) ? pendingContextRow : null)
            ?? (clickedEmptySpace ? null : list.SelectedItem as WorkspaceRow);
        pendingContextList = null;
        pendingContextRow = null;
        if (clickedEmptySpace || row == null || !list.Items.Contains(row))
        {
            e.Handled = true;
            return;
        }

        ActivatePane(ReferenceEquals(list, SecondaryList) || ReferenceEquals(list, SecondaryGridList));
        if (!list.SelectedItems.Contains(row)) list.SelectedItem = row;
        activePreviewRow = row;
        UpdateSelection();
        PopulateFileContextMenu(menu, row);
    }

    private void PopulateFileContextMenu(ContextMenu menu, WorkspaceRow row)
    {
        menu.Items.Clear();
        bool archive = Current?.IsArchive == true;
        bool canAct = !busy;
        int count = Selected.Length;
        AddFileAction(menu, row.IsFolder ? "打开文件夹" : "打开", "Folder", canAct,
            (_, _) => OpenSelected(row));
        if (archive || Selected.Any(item => !item.IsFolder && IsArchiveFile(item.Name)))
            AddFileAction(menu, archive ? "解压选中项…" : "解压…", "Extract", canAct,
                archive ? ExtractSelectedClick : ExtractClick);
        if (!archive)
            AddFileAction(menu, "压缩为归档…", "Plus", canAct, CreateClick);
        menu.Items.Add(new Separator());
        AddFileAction(menu, "重命名…", "Document", canAct && count == 1, RenameClick, "F2");
        AddFileAction(menu, "复制到…", "Copy", canAct && count > 0, CopyToClick, "F5");
        AddFileAction(menu, "移动到…", "Move", canAct && count > 0, MoveToClick, "F6");
        AddFileAction(menu, "复制到文件盒", "Copy", canAct && count > 0, SendToFileBoxClick);
        menu.Items.Add(new Separator());
        AddFileAction(menu, "删除…", "Delete", canAct && count > 0, DeleteClick, "Del");
        AddFileAction(menu, "属性", "Info", canAct, PropertiesClick);
    }

    private static void AddFileAction(ContextMenu menu, string label, string icon, bool enabled,
        RoutedEventHandler action, string shortcut = "")
    {
        var item = new MenuItem
        {
            Header = label,
            Icon = new KubaiIcon { NameKey = icon, Width = 15, Height = 15 },
            IsEnabled = enabled,
            InputGestureText = shortcut
        };
        item.Click += action;
        menu.Items.Add(item);
    }
}
