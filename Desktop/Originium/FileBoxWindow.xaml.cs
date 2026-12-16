using Microsoft.Win32;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

namespace Originium;

internal sealed record FileBoxItem(string Path, bool Exists, bool Directory, long Length, DateTime Modified)
{
    public string Name => System.IO.Path.GetFileName(System.IO.Path.TrimEndingDirectorySeparator(Path)) is { Length: > 0 } name ? name : Path;
    public string DisplayName => Exists ? Name : $"{Name}（找不到文件）";
    public string Icon => Directory ? "Folder" : "Document";
    public BitmapSource? FileTypeImage { get; } = FileBoxNative.TypeIcon(System.IO.Path.GetExtension(Path), Directory);

    internal static FileBoxItem Inspect(string path)
    {
        try
        {
            FileAttributes attributes = File.GetAttributes(path);
            bool directory = (attributes & FileAttributes.Directory) != 0;
            return new(path, true, directory, directory ? 0 : new FileInfo(path).Length, File.GetLastWriteTimeUtc(path));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException)
        {
            return new(path, false, false, 0, default);
        }
    }
}

internal sealed record FileBoxCard(FileBoxItem Item, bool Front, BitmapSource? Thumbnail);

public partial class FileBoxWindow : Window
{
    internal const string WorkspaceDragFormat = "Originium.Workspace.Selection";
    private const int StackLimit = 4;
    private const double OverviewMinHeight = 320;
    private const double ListHeight = 168;
    private readonly DispatcherTimer refresh = new() { Interval = TimeSpan.FromSeconds(2) };
    private FileBoxItem[] items = [];
    private FileBoxCard[] cards = [];
    private int revision, readCount;
    private bool closed;
    private double expandedHeight;
    private Point? dragOrigin;
    private FileBoxPreviewWindow? preview;

    internal FileBoxWindow()
    {
        InitializeComponent();
        WindowContent.SizeChanged += (_, _) => UpdateWindowCornerClip();
        SourceInitialized += (_, _) =>
        {
            FileBoxNative.Mark(this);
            HwndSource.FromHwnd(new WindowInteropHelper(this).Handle)?.AddHook(FileBoxWindowMessage);
        };
        refresh.Tick += (_, _) => Refresh();
        Loaded += (_, _) => { FileBoxNative.PositionNearPointer(this); Refresh(); refresh.Start(); };
        Activated += (_, _) => Refresh();
        Closed += (_, _) => { closed = true; refresh.Stop(); };
    }

    private void UpdateWindowCornerClip()
    {
        WindowContent.Clip = new RectangleGeometry(new Rect(0, 0,
            Math.Max(0, WindowContent.ActualWidth), Math.Max(0, WindowContent.ActualHeight)), 7, 7);
    }

    internal async void Refresh()
    {
        if (readCount == 0) await ApplyChangeAsync(FileBoxStore.Read, showError: false);
    }

    private nint FileBoxWindowMessage(nint hwnd, int message, nint wParam, nint lParam, ref bool handled)
    {
        if (message == FileBoxNative.ReferencesChangedMessage)
        {
            handled = true;
            _ = ApplyChangeAsync(FileBoxStore.Read, showError: false);
        }
        return 0;
    }

    private async Task ApplyChangeAsync(Func<string[]> change, bool showError = true)
    {
        int request = ++revision;
        readCount++;
        FileBoxCard[] previousCards = cards;
        try
        {
            var data = await Task.Run(() =>
            {
                FileBoxItem[] next = change().Select(FileBoxItem.Inspect).ToArray();
                FileBoxCard[] previews = next.Take(StackLimit).Select((item, index) =>
                {
                    FileBoxCard? oldCard = Array.Find(previousCards, old => old.Item == item);
                    BitmapSource? thumbnail = oldCard == null ? ReadThumbnail(item) : oldCard.Thumbnail;
                    return new FileBoxCard(item, index == 0, thumbnail);
                }).ToArray();
                return (Items: next, Cards: previews);
            });
            if (closed || request != revision) return;
            FileCount.Text = $"{data.Items.Length} 个文件";
            if (data.Items.SequenceEqual(items) && Files.ItemsSource != null) return;
            var selected = SelectedPaths().ToHashSet(FileBoxStore.PathComparer);
            items = data.Items;
            cards = data.Cards;
            Files.ItemsSource = items;
            OverviewCards.ItemsSource = cards;
            EmptyOverview.Visibility = items.Length == 0 ? Visibility.Visible : Visibility.Collapsed;
            int more = items.Length - StackLimit;
            MoreBadge.Visibility = more > 0 ? Visibility.Visible : Visibility.Collapsed;
            MoreLabel.Text = more > 0 ? $"+{more}" : "";
            foreach (FileBoxItem item in Files.Items)
                if (selected.Contains(item.Path)) Files.SelectedItems.Add(item);
            UpdateRemoveButton();
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or System.Security.SecurityException)
        {
            if (closed) return;
            if (showError) MessageBox.Show(this, ex.Message, Title, MessageBoxButton.OK, MessageBoxImage.Warning);
            else if (request == revision) FileCount.Text = "无法读取";
        }
        finally { readCount--; }
    }

    private static BitmapSource? ReadThumbnail(FileBoxItem item)
    {
        if (!item.Exists || item.Directory || item.Length > 16 * 1024 * 1024 ||
            !MainWindow.ImageExtensions.Contains(Path.GetExtension(item.Path).TrimStart('.').ToLowerInvariant())) return null;
        try
        {
            using FileStream stream = File.OpenRead(item.Path);
            var image = new BitmapImage();
            image.BeginInit();
            image.StreamSource = stream;
            image.DecodePixelWidth = 720;
            image.CacheOption = BitmapCacheOption.OnLoad;
            image.EndInit();
            image.Freeze();
            return image;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or NotSupportedException or ArgumentException or FileFormatException)
        {
            return null;
        }
    }

    private string[] SelectedPaths(bool existing = false) => Files.SelectedItems.OfType<FileBoxItem>()
        .Where(item => !existing || item.Exists).Select(item => item.Path).ToArray();

    private async void AddFilesClick(object sender, RoutedEventArgs e)
    {
        var dialog = new OpenFileDialog { Title = "添加文件引用", Multiselect = true };
        if (dialog.ShowDialog(this) == true) await ApplyChangeAsync(() => FileBoxStore.Add(dialog.FileNames));
    }

    private async void RemoveClick(object sender, RoutedEventArgs e)
    {
        if (!FilesPanel.IsVisible)
        {
            SetExpanded(true);
            return;
        }
        string[] selected = SelectedPaths();
        if (selected.Length != 0) await ApplyChangeAsync(() => FileBoxStore.Remove(selected));
    }

    private void ToggleClick(object sender, RoutedEventArgs e) => SetExpanded(!FilesPanel.IsVisible);

    private void PinClick(object sender, RoutedEventArgs e)
    {
        Topmost = !Topmost;
        PinButton.SetResourceReference(ForegroundProperty, Topmost ? "Accent" : "Ink");
        PinGlyph.Fill = Topmost ? (Brush)FindResource("Selected") : null;
        PinButton.ToolTip = Topmost ? "取消窗口置顶" : "窗口置顶";
        System.Windows.Automation.AutomationProperties.SetName(PinButton, (string)PinButton.ToolTip);
    }

    private void CloseBoxClick(object sender, RoutedEventArgs e) => Close();

    private void SetExpanded(bool expanded)
    {
        if (expanded && WindowState == WindowState.Maximized) WindowState = WindowState.Normal;
        double height = ActualHeight;
        if (expanded)
        {
            (expandedHeight, double top) = FileBoxNative.GetExpansion(this, ListHeight);
            if (expandedHeight <= 0) return;
            Top = top;
        }
        MinHeight = OverviewMinHeight + (expanded ? expandedHeight : 0);
        Height = Math.Max(MinHeight, height + (expanded ? expandedHeight : -expandedHeight));
        FilesRow.Height = new GridLength(expanded ? expandedHeight : 0);
        FilesPanel.Visibility = expanded ? Visibility.Visible : Visibility.Collapsed;
        ToggleButton.ToolTip = expanded ? "收起文件列表" : "查看文件";
        System.Windows.Automation.AutomationProperties.SetName(ToggleButton, (string)ToggleButton.ToolTip);
        ToggleGlyph.RenderTransformOrigin = new Point(.5, .5);
        ToggleGlyph.RenderTransform = expanded ? new ScaleTransform(1, -1) : Transform.Identity;
        ToggleButton.SetResourceReference(ForegroundProperty, expanded ? "Accent" : "Ink");
        UpdateRemoveButton();
        if (expanded) Files.Focus();
        else ToggleButton.Focus();
    }

    private void FilesSelectionChanged(object sender, SelectionChangedEventArgs e) => UpdateRemoveButton();

    private void UpdateRemoveButton()
    {
        RemoveButton.IsEnabled = FilesPanel.IsVisible ? Files.SelectedItems.Count > 0 : items.Length > 0;
        RemoveButton.ToolTip = FilesPanel.IsVisible ? "移除引用" : "在列表中管理文件";
        System.Windows.Automation.AutomationProperties.SetName(RemoveButton, (string)RemoveButton.ToolTip);
    }

    private void FilesDoubleClick(object sender, MouseButtonEventArgs e)
    {
        if (e.OriginalSource is DependencyObject source && ItemsControl.ContainerFromElement(Files, source) is ListBoxItem)
            OpenSelected();
    }

    private void OpenSelected()
    {
        if (Files.SelectedItem is not FileBoxItem item) return;
        try
        {
            if (!File.Exists(item.Path) && !Directory.Exists(item.Path)) throw new IOException("原文件可能已移动或删除。");
            Process.Start(new ProcessStartInfo(item.Path) { UseShellExecute = true });
        }
        catch (Exception ex) when (ex is IOException or Win32Exception)
        {
            MessageBox.Show(this, ex.Message, Title, MessageBoxButton.OK, MessageBoxImage.Information);
        }
    }

    private void FileBoxKeyDown(object sender, KeyEventArgs e)
    {
        switch (e.Key)
        {
            case Key.Escape:
                if (FilesPanel.IsVisible) SetExpanded(false);
                else Close();
                break;
            case Key.Delete when Files.IsKeyboardFocusWithin: RemoveClick(sender, e); break;
            case Key.Enter when Files.IsKeyboardFocusWithin: OpenSelected(); break;
            case Key.A when Keyboard.Modifiers == ModifierKeys.Control && Files.IsKeyboardFocusWithin: Files.SelectAll(); break;
            case Key.Space when !e.IsRepeat && Keyboard.Modifiers == ModifierKeys.None && Files.IsKeyboardFocusWithin:
                if (preview != null) preview.Close();
                else if (Files.SelectedItem is FileBoxItem item && !Directory.Exists(item.Path))
                {
                    preview = new FileBoxPreviewWindow(item.Path) { Owner = this };
                    preview.Closed += (_, _) => preview = null;
                    preview.Show();
                }
                break;
            default: return;
        }
        e.Handled = true;
    }

    private void FileBoxDragOver(object sender, DragEventArgs e)
    {
        bool supported = e.Data.GetDataPresent(DataFormats.FileDrop) || e.Data.GetDataPresent(FileBoxArchiveDrag.Format, false);
        e.Effects = !supported ? DragDropEffects.None : e.AllowedEffects.HasFlag(DragDropEffects.Link)
            ? DragDropEffects.Link : e.AllowedEffects & DragDropEffects.Copy;
        e.Handled = true;
    }

    private async void FileBoxDrop(object sender, DragEventArgs e)
    {
        e.Handled = true;
        if (e.Data.GetDataPresent(FileBoxArchiveDrag.Format, false))
        {
            if (await FileBoxArchiveDrag.ReceiveAsync(e.Data)) Refresh();
        }
        else if (e.Data.GetData(DataFormats.FileDrop) is string[] files)
            await ApplyChangeAsync(() => FileBoxStore.Add(files));
    }

    private void FilesMouseDown(object sender, MouseButtonEventArgs e)
    {
        dragOrigin = e.OriginalSource is DependencyObject source && ItemsControl.ContainerFromElement(Files, source) is ListBoxItem
            ? e.GetPosition(Files) : null;
    }

    private void FilesMouseMove(object sender, MouseEventArgs e)
    {
        if (e.LeftButton != MouseButtonState.Pressed || dragOrigin is not Point start) return;
        Vector distance = e.GetPosition(Files) - start;
        if (Math.Abs(distance.X) < SystemParameters.MinimumHorizontalDragDistance &&
            Math.Abs(distance.Y) < SystemParameters.MinimumVerticalDragDistance) return;
        dragOrigin = null;
        string[] selected = SelectedPaths(existing: true);
        if (selected.Length > 0)
            DragDrop.DoDragDrop(Files, new DataObject(DataFormats.FileDrop, selected), DragDropEffects.Copy | DragDropEffects.Link);
    }
}
