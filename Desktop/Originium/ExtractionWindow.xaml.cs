using Microsoft.Win32;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Input;
using System.Windows.Threading;

namespace Originium;

public partial class ExtractionWindow : Window
{
    internal bool Smart { get; private set; }
    internal bool DeleteArchiveAfterFinish { get; private set; }
    internal bool SelectedOnly => SelectedFiles.IsChecked == true;
    internal string DestinationPath { get; private set; } = "";

    internal ExtractionWindow(string archive, int count, bool canSelect = false, bool selectedOnly = false)
    {
        InitializeComponent();
        DialogChrome.Apply(this);
        var saved = ExtractionPreferences.Read();
        SmartMode.IsChecked = saved.Smart;
        DeleteArchive.IsChecked = saved.DeleteArchive;
        RememberSettings.IsChecked = saved.Remember;
        Destination.Text = Path.GetDirectoryName(archive) ?? "";
        SetShortcutIcon(DesktopShortcut, "桌面", Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory));
        SetShortcutIcon(DocumentsShortcut, "文档", Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments));
        SetShortcutIcon(PicturesShortcut, "图片", Environment.GetFolderPath(Environment.SpecialFolder.MyPictures));
        SetShortcutIcon(ComputerShortcut, "此电脑", "::{20D04FE0-3AEA-1069-A2D8-08002B30309D}");
        SelectedFiles.IsEnabled = canSelect;
        SelectedFiles.IsChecked = canSelect && selectedOnly;
        AllFiles.IsChecked = !canSelect || !selectedOnly;
        foreach (DriveInfo drive in DriveInfo.GetDrives())
            FolderTree.Items.Add(NewFolderNode(drive.Name, drive.Name));
        SelectInitialFolder(Destination.Text);
    }

    private void SetShortcutIcon(Button button, string label, string path)
    {
        var content = new StackPanel { Orientation = Orientation.Vertical, HorizontalAlignment = HorizontalAlignment.Center };
        content.Children.Add(new Image { Source = label == "此电脑"
                ? FileBoxNative.ComputerIcon() ?? FileBoxNative.NavigationIcon(Environment.SystemDirectory)
                : FileBoxNative.NavigationIcon(path) ?? FileBoxNative.TypeIcon("", true),
            Width = 27, Height = 27, HorizontalAlignment = HorizontalAlignment.Center });
        content.Children.Add(new TextBlock { Text = label, HorizontalAlignment = HorizontalAlignment.Center, Margin = new Thickness(0, 4, 0, 0) });
        button.Content = content;
    }

    private TreeViewItem? SelectInitialFolder(string path)
    {
        string root = Path.GetPathRoot(path) ?? "";
        var node = FolderTree.Items.OfType<TreeViewItem>().FirstOrDefault(item =>
            string.Equals(item.Tag as string, root, StringComparison.OrdinalIgnoreCase));
        if (node == null) return null;
        PopulateFolder(node);
        node.IsExpanded = true;
        string current = root;
        foreach (string segment in path[root.Length..].Split(Path.DirectorySeparatorChar, StringSplitOptions.RemoveEmptyEntries))
        {
            current = Path.Combine(current, segment);
            var child = node.Items.OfType<TreeViewItem>().FirstOrDefault(item =>
                string.Equals(item.Tag as string, current, StringComparison.OrdinalIgnoreCase));
            if (child == null && Directory.Exists(current))
            {
                child = NewFolderNode(segment, current);
                node.Items.Add(child);
            }
            if (child == null) break;
            node = child;
            PopulateFolder(node);
            node.IsExpanded = true;
        }
        node.IsSelected = true;
        return node;
    }

    private TreeViewItem NewFolderNode(string name, string path)
    {
        var header = new StackPanel { Orientation = Orientation.Horizontal };
        header.Children.Add(new Image { Source = Path.GetPathRoot(path) == path
                ? FileBoxNative.NavigationIcon(path) : FileBoxNative.TypeIcon("", true),
            Width = 16, Height = 16, Margin = new Thickness(0, 0, 6, 0) });
        header.Children.Add(new TextBlock { Text = name, TextTrimming = TextTrimming.CharacterEllipsis });
        var node = new TreeViewItem { Header = header, Tag = path };
        node.Items.Add(new TreeViewItem { Header = "…" });
        node.Expanded += FolderExpanded;
        node.PreviewMouseRightButtonDown += FolderRightMouseDown;
        node.ContextMenu = FolderMenu(node);
        return node;
    }

    private void FolderRightMouseDown(object sender, MouseButtonEventArgs e)
    {
        DependencyObject? source = e.OriginalSource as DependencyObject;
        while (source != null && source is not TreeViewItem) source = VisualTreeHelper.GetParent(source);
        if (ReferenceEquals(source, sender) && sender is TreeViewItem { Tag: string path } node)
        {
            node.IsSelected = true;
            Destination.Text = path;
        }
    }

    private ContextMenu FolderMenu(TreeViewItem node)
    {
        var menu = new ContextMenu { Style = (Style)FindResource("ExtractionFolderMenu") };
        MenuItem Add(string label, string icon, Action action)
        {
            var item = new MenuItem { Header = label, Icon = new KubaiIcon { NameKey = icon, Width = 15, Height = 15 } };
            item.Click += (_, _) => action();
            menu.Items.Add(item);
            return item;
        }
        Add("设为目标路径", "Folder", () =>
        {
            if (node.Tag is string path) { node.IsSelected = true; Destination.Text = path; }
        });
        Add("新建文件夹", "Plus", () => NewFolderClick(node, new RoutedEventArgs()));
        MenuItem rename = Add("重命名", "Details", () =>
        {
            if (node.Tag is string path) BeginRename(node, path);
        });
        MenuItem delete = Add("移到回收站", "Delete", () => DeleteFolder(node));
        menu.Items.Add(new Separator());
        Add("在资源管理器中打开", "Expand", () =>
        {
            if (node.Tag is not string path) return;
            try { Process.Start(new ProcessStartInfo(path) { UseShellExecute = true }); }
            catch (Exception ex) when (ex is Win32Exception or IOException)
            { MessageBox.Show(this, ex.Message, "打开文件夹失败"); }
        });
        Add("复制路径", "Copy", () =>
        {
            if (node.Tag is string path) Clipboard.SetText(path);
        });
        menu.Opened += (_, _) =>
        {
            string path = node.Tag as string ?? "";
            node.IsSelected = true;
            Destination.Text = path;
            bool editable = Directory.Exists(path) && !string.Equals(Path.GetPathRoot(path), path, StringComparison.OrdinalIgnoreCase);
            rename.IsEnabled = delete.IsEnabled = editable;
        };
        return menu;
    }

    private void DeleteFolder(TreeViewItem node)
    {
        if (node.Tag is not string path || node.Parent is not TreeViewItem parent || !Directory.Exists(path)) return;
        if (MessageBox.Show(this, $"将“{Path.GetFileName(path)}”移到回收站？", "删除文件夹",
                MessageBoxButton.YesNo, MessageBoxImage.Question, MessageBoxResult.No) != MessageBoxResult.Yes) return;
        try
        {
            Microsoft.VisualBasic.FileIO.FileSystem.DeleteDirectory(path,
                Microsoft.VisualBasic.FileIO.UIOption.OnlyErrorDialogs,
                Microsoft.VisualBasic.FileIO.RecycleOption.SendToRecycleBin);
            parent.Items.Remove(node);
            parent.IsSelected = true;
            Destination.Text = parent.Tag as string ?? "";
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        { MessageBox.Show(this, ex.Message, "删除文件夹失败"); }
    }

    private void FolderExpanded(object sender, RoutedEventArgs e)
    {
        if (e.OriginalSource != sender || sender is not TreeViewItem { Tag: string path } node) return;
        PopulateFolder(node);
    }

    private void PopulateFolder(TreeViewItem node)
    {
        if (node.Tag is not string path) return;
        if (node.Items.Count != 1 || node.Items[0] is not TreeViewItem { Header: string placeholder } || placeholder != "…") return;
        node.Items.Clear();
        try
        {
            foreach (string folder in Directory.EnumerateDirectories(path).OrderBy(Path.GetFileName, StringComparer.CurrentCultureIgnoreCase))
                node.Items.Add(NewFolderNode(Path.GetFileName(folder), folder));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
    }

    private void FolderSelected(object sender, RoutedPropertyChangedEventArgs<object> e)
    {
        if (e.NewValue is TreeViewItem { Tag: string path }) Destination.Text = path;
    }

    private void ShortcutClick(object sender, RoutedEventArgs e)
    {
        string path = (sender as Button)?.Tag switch
        {
            "Desktop" => Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory),
            "Documents" => Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments),
            "Pictures" => Environment.GetFolderPath(Environment.SpecialFolder.MyPictures),
            _ => Environment.GetFolderPath(Environment.SpecialFolder.UserProfile)
        };
        if (Directory.Exists(path)) { Destination.Text = path; SelectInitialFolder(path); }
    }

    private void DestinationEdited(object sender, RoutedEventArgs e)
    {
        if (Directory.Exists(Destination.Text)) SelectInitialFolder(Path.GetFullPath(Destination.Text));
    }

    private void DestinationKeyDown(object sender, KeyEventArgs e)
    {
        if (e.Key != Key.Enter || !Directory.Exists(Destination.Text)) return;
        SelectInitialFolder(Path.GetFullPath(Destination.Text));
        e.Handled = true;
    }

    private void NewFolderClick(object sender, RoutedEventArgs e)
    {
        string parent;
        try { parent = Path.GetFullPath(Destination.Text.Trim()); }
        catch (Exception ex) when (ex is ArgumentException or NotSupportedException or PathTooLongException)
        { MessageBox.Show(this, ex.Message, "目标路径无效"); return; }
        if (!Directory.Exists(parent)) return;
        string path = Path.Combine(parent, "新建文件夹");
        for (int i = 2; Directory.Exists(path) || File.Exists(path); i++) path = Path.Combine(parent, $"新建文件夹 ({i})");
        try
        {
            Directory.CreateDirectory(path);
            Destination.Text = path;
            TreeViewItem? node = SelectInitialFolder(path);
            if (node != null) BeginRename(node, path);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { MessageBox.Show(this, ex.Message, "新建文件夹失败"); }
    }

    private void BeginRename(TreeViewItem node, string oldPath)
    {
        var name = new TextBox
        {
            Text = Path.GetFileName(oldPath),
            MinWidth = 120,
            MaxWidth = 210,
            Padding = new Thickness(0),
            ToolTip = "输入文件夹名称，按 Enter 确认，Esc 取消"
        };
        var input = new Border
        {
            Child = name,
            MinHeight = 27,
            Padding = new Thickness(7, 2, 7, 2),
            CornerRadius = new CornerRadius(5),
            BorderThickness = new Thickness(2)
        };
        input.SetResourceReference(Border.BackgroundProperty, "Input");
        input.SetResourceReference(Border.BorderBrushProperty, "Accent");
        var editingHeader = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
        editingHeader.Children.Add(new Image
        {
            Source = FileBoxNative.TypeIcon("", true),
            Width = 16,
            Height = 16,
            Margin = new Thickness(0, 0, 6, 0)
        });
        editingHeader.Children.Add(input);
        node.Header = editingHeader;
        bool finished = false;
        void Commit(bool cancel)
        {
            if (finished) return;
            finished = true;
            string newPath = oldPath;
            string text = name.Text.Trim();
            if (!cancel && text.Length > 0 && text != Path.GetFileName(oldPath))
            {
                try
                {
                    if (text is "." or ".." || text.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0)
                        throw new IOException("文件夹名称无效。");
                    newPath = Path.Combine(Path.GetDirectoryName(oldPath)!, text);
                    if (Directory.Exists(newPath) || File.Exists(newPath)) throw new IOException("同名文件夹已存在。");
                    Directory.Move(oldPath, newPath);
                    node.IsExpanded = false;
                    node.Items.Clear();
                    node.Items.Add(new TreeViewItem { Header = "…" });
                }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
                { MessageBox.Show(this, ex.Message, "重命名失败"); newPath = oldPath; }
            }
            node.Tag = newPath;
            var header = new StackPanel { Orientation = Orientation.Horizontal };
            header.Children.Add(new Image { Source = FileBoxNative.TypeIcon("", true), Width = 16, Height = 16, Margin = new Thickness(0, 0, 6, 0) });
            header.Children.Add(new TextBlock { Text = Path.GetFileName(newPath) });
            node.Header = header;
            Destination.Text = newPath;
            node.IsSelected = true;
        }
        name.KeyDown += (_, e) =>
        {
            if (e.Key == Key.Enter) { Commit(false); e.Handled = true; }
            else if (e.Key == Key.Escape) { Commit(true); e.Handled = true; }
        };
        name.LostKeyboardFocus += (_, _) => Commit(false);
        Dispatcher.BeginInvoke(() =>
        {
            node.BringIntoView();
            FolderTree.UpdateLayout();
            Rect bounds = node.TransformToAncestor(FolderTree).TransformBounds(
                new Rect(new Size(node.ActualWidth, node.ActualHeight)));
            if (bounds.Bottom > FolderTree.ActualHeight - 8)
                FindTreeScroller(FolderTree)?.LineDown();
            name.Focus();
            Keyboard.Focus(name);
            name.SelectAll();
        }, DispatcherPriority.Loaded);
    }

    private static ScrollViewer? FindTreeScroller(DependencyObject parent)
    {
        if (parent is ScrollViewer scroller) return scroller;
        for (int i = 0; i < VisualTreeHelper.GetChildrenCount(parent); i++)
            if (FindTreeScroller(VisualTreeHelper.GetChild(parent, i)) is { } child)
                return child;
        return null;
    }

    private void BrowseClick(object sender, RoutedEventArgs e)
    {
        var picker = new OpenFolderDialog { Title = "选择解压位置", InitialDirectory = Destination.Text };
        if (picker.ShowDialog(this) == true) Destination.Text = picker.FolderName;
    }

    private void StartClick(object sender, RoutedEventArgs e)
    {
        try { DestinationPath = Path.GetFullPath(Destination.Text.Trim()); }
        catch (Exception ex) when (ex is ArgumentException or NotSupportedException or PathTooLongException)
        { MessageBox.Show(this, ex.Message, "解压位置无效"); return; }
        if (!Directory.Exists(DestinationPath)) { MessageBox.Show(this, "请选择已有的解压文件夹。", "解压位置无效"); return; }
        Smart = SmartMode.IsChecked == true;
        DeleteArchiveAfterFinish = DeleteArchive.IsChecked == true;
        new ExtractionPreferences(RememberSettings.IsChecked == true, Smart, DeleteArchiveAfterFinish).Save();
        DialogResult = true;
    }

    private void CancelClick(object sender, RoutedEventArgs e)
    {
        DialogResult = false;
    }
}
