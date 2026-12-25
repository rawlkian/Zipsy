using Microsoft.Win32;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

namespace Zipsy;

public partial class MainWindow : Window
{
    private const double DetailsColumnInsets = 20;
    private const string ArchiveFilter = "压缩包|*.7z;*.zip;*.7z.001;*.zip.001;*.rar;*.tar;*.gz;*.tgz;*.bz2;*.xz;*.zst;*.cab;*.iso;*.wim;*.vhd|所有文件|*.*";
    private static readonly HashSet<string> ArchiveExtensions = new(StringComparer.OrdinalIgnoreCase)
        { ".7z", ".zip", ".rar", ".tar", ".gz", ".tgz", ".bz2", ".xz", ".zst", ".cab", ".iso", ".wim", ".vhd" };
    private static bool IsArchiveFile(string path) => ArchiveExtensions.Contains(Path.GetExtension(path)) ||
        Path.GetExtension(path).Equals(".001", StringComparison.OrdinalIgnoreCase) &&
        ArchiveExtensions.Contains(Path.GetExtension(Path.GetFileNameWithoutExtension(path)));
    internal static readonly HashSet<string> ImageExtensions = ["png", "jpg", "jpeg", "bmp", "gif", "tiff", "tif", "ico"];
    internal static readonly HashSet<string> TextExtensions =
        ["txt", "md", "markdown", "json", "xml", "csv", "log", "yml", "yaml", "ini", "toml", "cs", "cpp", "c", "h", "js", "ts", "html", "css", "py", "rs", "sh", "sql", "java"];
    private static readonly HashSet<string> MediaExtensions = ["mp3", "wav", "flac", "aac", "m4a", "mp4", "mkv", "mov", "webm", "avi", "ogg"];
    private static readonly HashSet<string> BinaryExtensions = ["exe", "dll", "bin", "msi", "sys", "so", "apk", "obj", "lib"];

    private readonly ArchiveEngine engine = new();
    private AppPreferences preferences = AppPreferencesStore.Read();
    private readonly List<WorkspaceTab> tabs = [];
    private readonly Dictionary<string, string> passwords = new(StringComparer.OrdinalIgnoreCase);
    private readonly HashSet<string> nestedArchiveDirectories = new(StringComparer.OrdinalIgnoreCase);
    private readonly CancellationTokenSource lifetime = new();
    private CancellationTokenSource? previewRequest;
    private WorkspaceTab? active;
    private WorkspaceTab? secondaryTab;
    private IReadOnlyList<ArchiveEntry> primaryArchiveEntries = [], secondaryArchiveEntries = [];
    private List<WorkspaceRow> primaryRows = [], secondaryRows = [];
    private bool twoPanes, secondaryActive;
    private IReadOnlyList<ArchiveEntry> archiveEntries
    {
        get => secondaryActive ? secondaryArchiveEntries : primaryArchiveEntries;
        set { if (secondaryActive) secondaryArchiveEntries = value; else primaryArchiveEntries = value; }
    }
    private List<WorkspaceRow> rows
    {
        get => secondaryActive ? secondaryRows : primaryRows;
        set { if (secondaryActive) secondaryRows = value; else primaryRows = value; }
    }
    private bool busy, closeWhenIdle, gridView, secondaryGridView, thumbnailView, sidebar = true, inspector = true, quickView, fullGridView, rebuildingTree, applyingRows;
    private bool narrowSidebar;
    private bool treeIsArchive;
    private readonly HashSet<TreeViewItem> loadingTreeNodes = [];
    private double navigationWidth = 224, inspectorWidth = 300;
    private string primaryTypeFilter = "all", secondaryTypeFilter = "all";
    private bool rememberTypeFilter = ReadRememberTypeFilter();
    private static bool ReadRememberTypeFilter()
    {
        using RegistryKey? key = Registry.CurrentUser.OpenSubKey(@"Software\Zipsy\Options");
        return key?.GetValue("RememberTypeFilter") is not 0;
    }
    private string primarySearchFilter = "", secondarySearchFilter = "";
    private bool syncingPaneFilters;
    private string typeFilter
    {
        get => secondaryActive ? secondaryTypeFilter : primaryTypeFilter;
        set { if (secondaryActive) secondaryTypeFilter = value; else primaryTypeFilter = value; }
    }
    private string searchFilter
    {
        get => secondaryActive ? secondarySearchFilter : primarySearchFilter;
        set { if (secondaryActive) secondarySearchFilter = value; else primarySearchFilter = value; }
    }
    private string primarySortKey = "名称", secondarySortKey = "名称";
    private bool primaryAscending = true, secondaryAscending = true;
    private string sortKey
    {
        get => secondaryActive ? secondarySortKey : primarySortKey;
        set { if (secondaryActive) secondarySortKey = value; else primarySortKey = value; }
    }
    private bool ascending
    {
        get => secondaryActive ? secondaryAscending : primaryAscending;
        set { if (secondaryActive) secondaryAscending = value; else primaryAscending = value; }
    }
    private ColorTheme theme;
    private WorkspaceRow? previewRow;
    private WorkspaceRow? activePreviewRow;
    private Rect fullBounds;
    private WindowState fullWindowState;
    private double detailsViewportWidth;

    public MainWindow()
    {
        InitializeComponent();
        WindowContent.SizeChanged += (_, _) => UpdateWindowCornerClip();
        InitializePaneFilterBars();
        UpdateRememberFilterButton();
        InitializeFloatingPreview();
        InitializeDetailColumns();
        InitializeFileContextMenus();
        if (preferences.DefaultGridView)
        {
            gridView = true;
            DetailsList.Visibility = Visibility.Collapsed;
            GridList.Visibility = Visibility.Visible;
            UpdateViewControls();
        }
        ApplyRowDensity();
        AddHandler(UIElement.PreviewMouseDownEvent,
            new MouseButtonEventHandler(WindowHeaderRightClick), handledEventsToo: true);
        InitializeChecksumMenu();
        InitializeNavigationHistory();
        UpdateArchiveOpenMenu();
        theme = Themes.Read();
        ApplyTheme();
        SystemParameters.StaticPropertyChanged += SystemSettingsChanged;
        SizeChanged += (_, _) => LayoutPanes();
        StateChanged += (_, _) =>
        {
            MaximizeIcon.NameKey = CompactMaximizeIcon.NameKey = WindowState == WindowState.Maximized ? "Restore" : "Maximize";
            UpdateWindowCornerClip();
        };
        Closing += OnClosing;
        Closed += (_, _) =>
        {
            SystemParameters.StaticPropertyChanged -= SystemSettingsChanged;
            lifetime.Cancel();
            previewRequest?.Cancel();
            SaveNavigationHistory();
            SaveDetailColumns();
            foreach (ArchiveUndo undo in archiveUndo.Values) undo.Dispose();
            foreach (string directory in nestedArchiveDirectories)
                try { Directory.Delete(directory, recursive: true); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        };
    }

    private void UpdateWindowCornerClip()
    {
        double radius = WindowState == WindowState.Maximized ? 0 : 7;
        WindowContent.Clip = new RectangleGeometry(new Rect(0, 0,
            Math.Max(0, WindowContent.ActualWidth), Math.Max(0, WindowContent.ActualHeight)), radius, radius);
    }

    private WorkspaceTab? CurrentTab => secondaryActive ? secondaryTab : active;
    private Location? Current => CurrentTab?.Location;
    private ListBox CurrentList => secondaryActive ? secondaryGridView ? SecondaryGridList : SecondaryList : gridView ? GridList : DetailsList;
    private WorkspaceRow[] Selected => CurrentList.SelectedItems.OfType<WorkspaceRow>().ToArray();
    private WorkspaceRow? PreviewSelection
    {
        get
        {
            WorkspaceRow[] selected = Selected;
            return activePreviewRow != null && selected.Contains(activePreviewRow)
                ? activePreviewRow : selected.LastOrDefault();
        }
    }
    private string? Password(string archive) => passwords.GetValueOrDefault(archive);

    private async void OnLoaded(object sender, RoutedEventArgs e)
    {
        if (active != null) return;
        string[] args = Environment.GetCommandLineArgs().Skip(1).ToArray();
        string path = args.FirstOrDefault(arg => !arg.StartsWith("--")) ?? Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        if (path.Length == 0) path = Environment.CurrentDirectory;
        ArchiveOpenAction openAction = args.Contains("--quick-view") ? ArchiveOpenAction.QuickView : App.OpenAction();
        if (openAction == ArchiveOpenAction.ExtractHere && File.Exists(path))
        {
            await ExtractOnStartupAsync(path);
            return;
        }
        await RunWorkAsync("正在打开…", async token =>
        {
            await OpenPathAsync(path, true, token);
            if (args.Contains("--quick-view") || (Current?.IsArchive == true && openAction == ArchiveOpenAction.QuickView))
                SetQuickView(true);
        });
        if (active == null)
            await RunWorkAsync("正在打开工作区…", token => OpenPathAsync(Environment.CurrentDirectory, true, token));
    }

    private void UpdateArchiveOpenMenu()
    {
        ArchiveOpenAction action = App.OpenAction();
        foreach (MenuItem option in ArchiveOpenMenu.Items.OfType<MenuItem>())
            option.IsChecked = Equals(option.Tag, action);
    }

    private void ArchiveOpenActionClick(object sender, RoutedEventArgs e)
    {
        try
        {
            if (sender is MenuItem { Tag: ArchiveOpenAction action }) App.SetOpenAction(action);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or System.Security.SecurityException)
        {
            MessageBox.Show(this, ex.Message, Title, MessageBoxButton.OK, MessageBoxImage.Warning);
        }
        finally { UpdateArchiveOpenMenu(); }
    }

    private async Task RunWorkAsync(string message, Func<CancellationToken, Task> action)
    {
        if (busy) return;
        busy = true;
        Status.Text = message;
        WorkProgress.Visibility = Visibility.Visible;
        UpdateButtons();
        try { await action(lifetime.Token); }
        catch (OperationCanceledException) when (lifetime.IsCancellationRequested) { }
        catch (OperationCanceledException) { UpdateStatus(); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException or Win32Exception)
        {
            UpdateStatus();
            MessageBox.Show(this, ex.Message, "Zipsy", MessageBoxButton.OK, MessageBoxImage.Warning);
        }
        finally
        {
            busy = false;
            WorkProgress.Visibility = Visibility.Collapsed;
            UpdateButtons();
            if (closeWhenIdle) Close();
        }
    }

    private async Task OpenPathAsync(string path, bool newTab, CancellationToken token)
    {
        string input = path.Trim().Trim('"');
        string full = Path.GetFullPath(input);
        Location location;
        if (Directory.Exists(full)) location = new(full);
        else if (File.Exists(full)) location = new(full, "", true);
        else if (Current is { IsArchive: true } current && full.StartsWith(current.Path + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))
            location = current with { Folder = full[(current.Path.Length + 1)..].Replace('\\', '/').Trim('/') };
        else
        {
            string? archive = Path.GetDirectoryName(full);
            while (archive != null && !File.Exists(archive)) archive = Path.GetDirectoryName(archive);
            if (archive == null) throw new IOException("找不到文件或目录：" + input);
            location = new(archive, full[(archive.Length + 1)..].Replace('\\', '/'), true);
        }
        await GoAsync(location, newTab, 0, token);
    }

    private async Task GoAsync(Location location, bool newTab, int historyStep, CancellationToken token, WorkspaceTab? existing = null, bool force = false)
    {
        HideHoverPreview();
        bool locationChanged = Current != location || newTab || existing != null;
        bool targetSecondary = twoPanes && secondaryActive && !newTab && existing == null;
        IReadOnlyList<ArchiveEntry> entries = [];
        List<WorkspaceRow> result;
        if (location.IsArchive)
        {
            if (!force && Current is { IsArchive: true } current &&
                string.Equals(location.Path, current.Path, StringComparison.OrdinalIgnoreCase))
                entries = archiveEntries;
            else
                entries = await WithPasswordAsync(location.Path, password => engine.ListAsync(location.Path, password, token));
            result = ArchiveRows(entries, location.Folder);
        }
        else
            result = await Task.Run(() => DirectoryRows(location.Path, preferences.ShowHiddenFiles), token);

        if (targetSecondary)
        {
            if (secondaryTab == null) secondaryTab = new(location);
            else if (historyStep != 0) secondaryTab.CommitHistory(historyStep);
            else secondaryTab.Append(location);
        }
        else if (newTab || active == null)
        {
            secondaryActive = false;
            active = new(location);
            tabs.Add(active);
        }
        else if (existing != null) { secondaryActive = false; active = existing; }
        else if (historyStep != 0) active.CommitHistory(historyStep);
        else active.Append(location);

        if (locationChanged && !rememberTypeFilter)
        {
            if (targetSecondary) secondaryTypeFilter = "all";
            else primaryTypeFilter = "all";
        }

        archiveEntries = entries;
        rows = result;
        if (locationChanged)
        {
            applyingRows = true;
            if (targetSecondary) { SecondaryList.UnselectAll(); SecondaryGridList.UnselectAll(); }
            else { DetailsList.UnselectAll(); GridList.UnselectAll(); }
            activePreviewRow = null;
            applyingRows = false;
        }
        Address.Text = location.Address;
        CompactTitle.Text = location.IsArchive && location.Folder.Length > 0
            ? location.Caption + "  /  " + location.Folder.Replace('/', '\\') : location.Caption;
        CompactTitle.ToolTip = location.Address;
        SyncPaneFilterControls();
        NoteLocation(location);
        if (!targetSecondary) RenderTabs();
        UpdateTree(location);
        Refilter();
        UpdateButtons();
    }

    private async Task<T> WithPasswordAsync<T>(string path, Func<string?, Task<T>> action, bool saveAfterExtraction = false)
    {
        string label = PasswordBook.ArchiveLabel(path);
        string? savedPassword = PasswordBook.ReadArchive(label);
        string? password = Password(path) ?? savedPassword;
        while (true)
        {
            try
            {
                T result = await action(password);
                if (password != null)
                {
                    passwords[path] = password;
                    if (saveAfterExtraction && password != savedPassword)
                    {
                        try { PasswordBook.Write(label, password); }
                        catch (Exception ex) when (ex is Win32Exception or ArgumentException)
                        {
                            MessageBox.Show(this, $"解压成功，但无法保存密码。{ex.Message}", "密码簿",
                                MessageBoxButton.OK, MessageBoxImage.Warning);
                        }
                    }
                }
                return result;
            }
            catch (ArchiveException ex) when (ex.NeedsPassword)
            {
                passwords.Remove(path);
                var dialog = new ArchivePasswordWindow("归档密码",
                    password == null ? $"请输入 {Path.GetFileName(path)} 的密码。" : $"密码未通过验证。请重新输入 {Path.GetFileName(path)} 的密码。",
                    offerBook: true) { Owner = this };
                if (dialog.ShowDialog() != true) throw new OperationCanceledException();
                password = dialog.EnteredPassword;
            }
        }
    }

    private void PasswordBookClick(object sender, RoutedEventArgs e) => new PasswordBookWindow { Owner = this }.ShowDialog();

    private static List<WorkspaceRow> DirectoryRows(string path, bool showHiddenFiles)
    {
        var result = new List<WorkspaceRow>();
        foreach (FileSystemInfo item in new DirectoryInfo(path).EnumerateFileSystemInfos())
        {
            try
            {
                bool folder = item.Attributes.HasFlag(FileAttributes.Directory);
                if (!showHiddenFiles && (item.Attributes.HasFlag(FileAttributes.Hidden) ||
                    item.Attributes.HasFlag(FileAttributes.System))) continue;
                result.Add(new(item.Name, item.FullName, folder, folder ? null : ((FileInfo)item).Length,
                    null, item.LastWriteTime.ToString("yyyy-MM-dd HH:mm"), "", "", false)
                {
                    Created = item.CreationTime.ToString("yyyy-MM-dd HH:mm"),
                    Attributes = FormatAttributes(item.Attributes)
                });
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }
        return result;
    }

    private static string FormatAttributes(FileAttributes attributes)
    {
        var labels = new List<string>();
        if (attributes.HasFlag(FileAttributes.ReadOnly)) labels.Add("只读");
        if (attributes.HasFlag(FileAttributes.Hidden)) labels.Add("隐藏");
        if (attributes.HasFlag(FileAttributes.System)) labels.Add("系统");
        if (attributes.HasFlag(FileAttributes.ReparsePoint)) labels.Add("链接");
        return labels.Count == 0 ? "普通" : string.Join("、", labels);
    }

    private static List<WorkspaceRow> ArchiveRows(IReadOnlyList<ArchiveEntry> entries, string folder)
    {
        string prefix = folder.Length == 0 ? "" : folder + "/";
        var directories = new Dictionary<string, (long Size, long Packed, string Modified)>(StringComparer.Ordinal);
        var result = new List<WorkspaceRow>();
        foreach (ArchiveEntry entry in entries)
        {
            if (!entry.Path.StartsWith(prefix, StringComparison.Ordinal) || entry.Path.Length == prefix.Length) continue;
            string tail = entry.Path[prefix.Length..];
            int split = tail.IndexOf('/');
            if (split < 0 && !entry.IsFolder)
            {
                result.Add(new(tail, entry.Path, false, entry.Size, entry.PackedSize, entry.Modified, entry.Crc, entry.Method, entry.Encrypted)
                    { Created = entry.Created, Attributes = entry.Attributes });
                continue;
            }
            string child = split < 0 ? tail : tail[..split];
            if (child.Length == 0) continue;
            var previous = directories.GetValueOrDefault(child);
            long size = entry.IsFolder ? 0 : entry.Size ?? 0;
            long compressed = entry.IsFolder ? 0 : entry.PackedSize ?? 0;
            string modified = string.CompareOrdinal(previous.Modified, entry.Modified) > 0 ? previous.Modified : entry.Modified;
            directories[child] = (SafeAdd(previous.Size, size), SafeAdd(previous.Packed, compressed), modified);
        }
        result.AddRange(directories.Select(pair => new WorkspaceRow(pair.Key, prefix + pair.Key, true, pair.Value.Size,
            pair.Value.Packed, pair.Value.Modified, "", "", false)));
        return result;
    }

    private static long SafeAdd(long a, long b) => b > long.MaxValue - a ? long.MaxValue : a + b;

    private void RenderTabs()
    {
        Tabs.Children.Clear();
        foreach (WorkspaceTab tab in tabs)
        {
            var button = new RadioButton
            {
                IsChecked = tab == active, GroupName = "ArchiveTabs", Style = (Style)FindResource("ArcTab"),
                Height = 41, MaxWidth = 215, MinWidth = 92, ToolTip = tab.Location.Address, Tag = tab
            };
            bool working = workingCopies.ContainsKey(tab.Location.Path);
            string tabCaption = working ? "副本 · " + tab.Location.Caption : tab.Location.Caption;
            AutomationProperties.SetName(button, tabCaption);
            var title = new StackPanel { Orientation = Orientation.Horizontal };
            var icon = new KubaiIcon { NameKey = tab.Location.IsArchive ? "Document" : "Folder", Width = 15, Height = 15, Margin = new Thickness(0, 0, 6, 0) };
            icon.SetResourceReference(ForegroundProperty, "Accent");
            title.Children.Add(icon);
            title.Children.Add(new TextBlock { Text = tabCaption, MaxWidth = tabs.Count > 1 ? 124 : 154, TextTrimming = TextTrimming.CharacterEllipsis });
            if (tabs.Count > 1)
            {
                var close = new Button { Width = 21, Height = 22, Padding = new Thickness(0), ToolTip = "关闭标签页",
                    Margin = new Thickness(4, 0, 0, 0), Tag = tab,
                    Content = new KubaiIcon { NameKey = "Close", Width = 12, Height = 12 } };
                close.Style = (Style)FindResource(tab == active ? "TabClose" : "InactiveTabClose");
                close.Click += CloseTabClick;
                title.Children.Add(close);
            }
            button.Content = title;
            button.Click += async (_, _) =>
            {
                if (tab == active && !secondaryActive) return;
                secondaryActive = false;
                await RunWorkAsync("正在切换标签页…", token => GoAsync(tab.Location, false, 0, token, tab));
                RenderTabs();
            };
            Tabs.Children.Add(button);
            if (tab == active) Dispatcher.BeginInvoke(() => button.BringIntoView());
        }
    }

    private void UpdateTree(Location location)
    {
        rebuildingTree = true;
        if (location.IsArchive)
        {
            treeIsArchive = true;
            DirectoryTree.Items.Clear();
            TreeHeading.Text = "目录树";
            var root = NewTreeNode("根目录", "", true);
            DirectoryTree.Items.Add(root);
            var branches = new Dictionary<string, TreeViewItem>(StringComparer.Ordinal) { [""] = root };
            // Populate the current branch and its siblings without materializing a control for every archive entry.
            foreach (string level in FolderLevels(location.Folder))
            {
                if (!branches.TryGetValue(level, out TreeViewItem? node)) continue;
                foreach (WorkspaceRow child in ArchiveRows(archiveEntries, level).Where(row => row.IsFolder))
                {
                    var item = NewTreeNode(child.Name, child.Path, false);
                    node.Items.Add(item);
                    branches[child.Path] = item;
                }
                node.IsExpanded = true;
            }
            if (branches.TryGetValue(location.Folder, out TreeViewItem? selected)) selected.IsSelected = true;
        }
        else
        {
            TreeHeading.Text = "位置";
            if (treeIsArchive || DirectoryTree.Items.Count == 0) BuildDiskTreeRoots();
            treeIsArchive = false;
            SelectDiskTreePath(location.Path);
        }
        rebuildingTree = false;
        if (secondaryActive) ConfigureSecondaryDetailColumns(location.IsArchive);
        else ConfigureDetailColumns(location.IsArchive);
    }

    private void BuildDiskTreeRoots()
    {
        DirectoryTree.Items.Clear();
        var shortcuts = new[] { ("桌面", Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory)),
            ("文档", Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments)),
            ("下载", Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Downloads")) };
        foreach ((string name, string path) in shortcuts)
            if (Directory.Exists(path)) DirectoryTree.Items.Add(NewDiskTreeNode(name, path, true));
        foreach (DriveInfo drive in DriveInfo.GetDrives())
            DirectoryTree.Items.Add(NewDiskTreeNode(drive.Name, drive.Name, true));
    }

    private TreeViewItem NewDiskTreeNode(string label, string path, bool systemIcon = false)
    {
        TreeViewItem node = NewTreeNode(label, path, false, systemIcon);
        node.Items.Add(new TreeViewItem { Header = "", IsEnabled = false });
        node.Expanded += DiskTreeNodeExpanded;
        return node;
    }

    private void SelectDiskTreePath(string path)
    {
        string target = Path.TrimEndingDirectorySeparator(Path.GetFullPath(path));
        TreeViewItem? root = DirectoryTree.Items.OfType<TreeViewItem>()
            .Where(node => node.Tag is string rootPath && IsAtOrUnder(target, rootPath))
            .OrderByDescending(node => ((string)node.Tag).Length).FirstOrDefault();
        if (root == null)
        {
            string? rootPath = Path.GetPathRoot(target);
            if (rootPath == null) return;
            root = NewDiskTreeNode(rootPath, rootPath, true);
            DirectoryTree.Items.Add(root);
        }
        var selected = root;
        string relative = Path.GetRelativePath((string)root.Tag, target);
        if (relative != ".")
            foreach (string part in relative.Split(Path.DirectorySeparatorChar, StringSplitOptions.RemoveEmptyEntries))
            {
                string childPath = Path.Combine((string)selected.Tag, part);
                TreeViewItem? child = selected.Items.OfType<TreeViewItem>().FirstOrDefault(item =>
                    item.Tag is string existing && string.Equals(existing, childPath, StringComparison.OrdinalIgnoreCase));
                if (child == null)
                {
                    child = NewDiskTreeNode(part, childPath);
                    selected.Items.Add(child);
                }
                selected.IsExpanded = true;
                selected = child;
            }
        selected.IsSelected = true;
        selected.BringIntoView();
    }

    private static bool IsAtOrUnder(string path, string root)
    {
        string normalized = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root));
        return string.Equals(path, normalized, StringComparison.OrdinalIgnoreCase) ||
            path.StartsWith(Path.EndsInDirectorySeparator(normalized) ? normalized : normalized + Path.DirectorySeparatorChar,
                StringComparison.OrdinalIgnoreCase);
    }

    private async void DiskTreeNodeExpanded(object sender, RoutedEventArgs e)
    {
        if (treeIsArchive || sender is not TreeViewItem node || !ReferenceEquals(e.OriginalSource, node) ||
            node.Tag is not string path || !loadingTreeNodes.Add(node)) return;
        try
        {
            string[] children = await Task.Run(() =>
            {
                try
                {
                    return new DirectoryInfo(path).EnumerateDirectories()
                        .Where(folder => preferences.ShowHiddenFiles ||
                            !folder.Attributes.HasFlag(FileAttributes.Hidden) && !folder.Attributes.HasFlag(FileAttributes.System))
                        .Select(folder => folder.FullName).OrderBy(name => name, StringComparer.CurrentCultureIgnoreCase).ToArray();
                }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return []; }
            });
            if (treeIsArchive || !DirectoryTree.Items.OfType<TreeViewItem>().Any()) return;
            rebuildingTree = true;
            foreach (TreeViewItem placeholder in node.Items.OfType<TreeViewItem>().Where(item => item.Tag == null).ToArray())
                node.Items.Remove(placeholder);
            var existing = node.Items.OfType<TreeViewItem>().Where(item => item.Tag is string)
                .ToDictionary(item => (string)item.Tag, StringComparer.OrdinalIgnoreCase);
            foreach (string childPath in children)
                if (!existing.ContainsKey(childPath))
                    node.Items.Add(NewDiskTreeNode(Path.GetFileName(childPath), childPath));
            rebuildingTree = false;
        }
        finally { loadingTreeNodes.Remove(node); rebuildingTree = false; }
    }

    private static IEnumerable<string> FolderLevels(string folder)
    {
        yield return "";
        for (int i = folder.IndexOf('/'); i >= 0; i = folder.IndexOf('/', i + 1)) yield return folder[..i];
        if (folder.Length > 0) yield return folder;
    }

    private static TreeViewItem NewTreeNode(string label, string path, bool root, bool systemIcon = false)
    {
        var node = new TreeViewItem { Tag = path, FontWeight = root ? FontWeights.SemiBold : FontWeights.Normal };
        var header = new Grid { Margin = new Thickness(0, 3, 0, 3), MinWidth = 0 };
        header.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        header.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star), MinWidth = 0 });
        // The archive root is a container, not a document. Give it a compact
        // archive glyph and use the same Windows folder icon as the file list
        // for its child directories.
        if (root)
        {
            var archiveIcon = new System.Windows.Shapes.Path
            {
                Width = 16, Height = 16,
                Data = Geometry.Parse("M 2,3.5 L 14,3.5 L 14,6 L 2,6 Z M 3,6 L 3,13.5 L 13,13.5 L 13,6 M 6.5,9.5 L 9.5,9.5 M 8,8 L 8,11"),
                StrokeThickness = 1.45,
                StrokeLineJoin = PenLineJoin.Round,
                Margin = new Thickness(0, 0, 6, 0)
            };
            archiveIcon.SetResourceReference(System.Windows.Shapes.Shape.StrokeProperty, "Accent");
            header.Children.Add(archiveIcon);
        }
        var image = root ? null : systemIcon ? FileBoxNative.NavigationIcon(path) : FileBoxNative.TypeIcon("", true);
        if (image != null)
            header.Children.Add(new Image { Source = image, Width = 16, Height = 16, Margin = new Thickness(0, 0, 6, 0) });
        else if (!root)
        {
            var icon = new KubaiIcon { NameKey = "Folder", Width = 14, Height = 14, Margin = new Thickness(0, 0, 6, 0) };
            icon.SetResourceReference(ForegroundProperty, "Accent");
            header.Children.Add(icon);
        }
        var name = new TextBlock { Text = label, TextTrimming = TextTrimming.CharacterEllipsis,
            TextWrapping = TextWrapping.NoWrap, ToolTip = label, MinWidth = 0 };
        Grid.SetColumn(name, 1);
        header.Children.Add(name);
        node.Header = header;
        return node;
    }

    private void Refilter()
    {
        if (DetailsList == null || GridList == null) return;
        string query = searchFilter.Trim();
        var contents = rows.Where(row => (row.IsFolder || MatchesType(row)) &&
            (query.Length == 0 || row.Name.Contains(query, StringComparison.CurrentCultureIgnoreCase)));
        IOrderedEnumerable<WorkspaceRow> ordered = contents.OrderByDescending(row => row.IsFolder);
        Func<WorkspaceRow, IComparable> key = sortKey switch
        {
            "原始大小" => row => row.Size ?? -1,
            "压缩后" => row => row.PackedSize ?? -1,
            "压缩率" => row => row.Ratio ?? -1,
            "CRC32" => row => row.Crc,
            "类型" => row => row.TypeLabel,
            "修改时间" => row => row.Modified,
            "创建时间" => row => row.Created,
            "属性" => row => row.Attributes,
            "压缩算法" => row => row.Method,
            "加密" => row => row.Encrypted ? 1 : 0,
            _ => row => row.Name.ToUpperInvariant()
        };
        List<WorkspaceRow> visible = (ascending ? ordered.ThenBy(key) : ordered.ThenByDescending(key)).ToList();
        if (thumbnailView && Current is { } location)
            foreach (WorkspaceRow row in visible.Where(item => !item.IsFolder && ImageExtensions.Contains(item.Extension) && item.Size is < 16 * 1024 * 1024))
                row.ThumbnailReader ??= location.IsArchive
                    ? token => engine.PreviewAsync(location.Path, row.Path, null, token)
                    : token => File.ReadAllBytesAsync(row.Path, token);
        applyingRows = true;
        if (secondaryActive) { SecondaryList.ItemsSource = visible; SecondaryGridList.ItemsSource = visible; }
        else { DetailsList.ItemsSource = visible; GridList.ItemsSource = visible; }
        applyingRows = false;
        UpdateStatus();
        UpdateSelection();
    }

    private bool MatchesType(WorkspaceRow row) => typeFilter switch
    {
        "archive" => IsArchiveFile(row.Name),
        "image" => ImageExtensions.Contains(row.Extension) || row.Extension is "webp" or "svg" or "avif",
        "doc" => TextExtensions.Contains(row.Extension) || row.Extension is "pdf" or "docx" or "xlsx" or "pptx",
        "media" => MediaExtensions.Contains(row.Extension),
        "binary" => BinaryExtensions.Contains(row.Extension),
        _ => true
    };

    private void UpdateStatus() => Status.Text = $"{CurrentList.Items.Count} 个项目";
    private void UpdateSelection()
    {
        if (applyingRows || SelectionStrip == null) return;
        WorkspaceRow[] selected = Selected;
        WorkspaceRow[] primarySelected = (gridView ? GridList : DetailsList).SelectedItems.OfType<WorkspaceRow>().ToArray();
        WorkspaceRow[] secondarySelected = (secondaryGridView ? SecondaryGridList : SecondaryList).SelectedItems.OfType<WorkspaceRow>().ToArray();
        SelectionStrip.Visibility = primarySelected.Length == 0 || quickView ? Visibility.Collapsed : Visibility.Visible;
        SecondarySelectionStrip.Visibility = secondarySelected.Length == 0 || !twoPanes || quickView ? Visibility.Collapsed : Visibility.Visible;
        ExtractSelection.Visibility = active?.Location.IsArchive == true ? Visibility.Visible : Visibility.Collapsed;
        SecondaryExtractSelection.Visibility = secondaryTab?.Location.IsArchive == true ? Visibility.Visible : Visibility.Collapsed;
        SelectionSummary.Text = $"已选定 {primarySelected.Length} 项（{WorkspaceRow.ByteSize(primarySelected.Aggregate(0L, (sum, row) => SafeAdd(sum, row.Size ?? 0)))}）";
        SecondarySelectionSummary.Text = $"已选定 {secondarySelected.Length} 项（{WorkspaceRow.ByteSize(secondarySelected.Aggregate(0L, (sum, row) => SafeAdd(sum, row.Size ?? 0)))}）";
        if (HeaderSelect != null)
        {
            ListBox primaryList = gridView ? GridList : DetailsList;
            HeaderSelect.IsChecked = primaryList.SelectedItems.Count != 0 && primaryList.SelectedItems.Count == primaryList.Items.Count;
        }
        if (SecondaryHeaderSelect != null)
        {
            ListBox secondaryList = secondaryGridView ? SecondaryGridList : SecondaryList;
            SecondaryHeaderSelect.IsChecked = secondaryList.SelectedItems.Count != 0 && secondaryList.SelectedItems.Count == secondaryList.Items.Count;
        }
        UpdateButtons();
        _ = ShowPreviewAsync(activePreviewRow != null && selected.Contains(activePreviewRow)
            ? activePreviewRow : selected.LastOrDefault());
    }

    private void UpdateButtons()
    {
        if (Extract == null) return;
        bool archive = Current?.IsArchive == true;
        WorkspaceRow[] selection = Selected;
        bool selectedArchive = selection.Any(row => !row.IsFolder && IsArchiveFile(row.Name));
        Extract.IsEnabled = Verify.IsEnabled = !busy && (archive || selectedArchive);
        CompactExtract.IsEnabled = Extract.IsEnabled;
        CompactMore.IsEnabled = !busy && Current != null;
        Add.IsEnabled = !busy && archive;
        Delete.IsEnabled = !busy && selection.Length > 0;
        Properties.IsEnabled = !busy && (archive || selection.Length > 0);
        Back.IsEnabled = !busy && CurrentTab?.CanBack == true;
        Forward.IsEnabled = !busy && CurrentTab?.CanForward == true;
        InspectorActions.IsEnabled = !busy;
        SettingsMenu.IsEnabled = !busy;
        CloseTabMenu.IsEnabled = !busy && tabs.Count > 1;
        SelectAllMenu.IsEnabled = !busy && CurrentList.Items.Count > 0;
        ClearSelectionMenu.IsEnabled = !busy && selection.Length > 0;
        SendToFileBoxMenu.IsEnabled = !busy && selection.Length > 0;
        RenameMenu.IsEnabled = !busy && selection.Length == 1;
        CopyToMenu.IsEnabled = MoveToMenu.IsEnabled = ChecksumMenu.IsEnabled = !busy && selection.Length > 0;
        CreateFolderMenu.IsEnabled = CreateFileMenu.IsEnabled = !busy && Current != null;
        bool singleDiskFile = !busy && !archive && selection is [{ IsFolder: false }];
        SplitFileMenu.IsEnabled = singleDiskFile;
        CombineFilesMenu.IsEnabled = singleDiskFile && FileVolumes.IsFirstPart(selection[0].Path);
        bool working = Current is { IsArchive: true } location && workingCopies.ContainsKey(location.Path);
        StartWorkingCopyMenu.IsEnabled = !busy && archive && !working;
        SaveWorkingCopyMenu.IsEnabled = DiscardWorkingCopyMenu.IsEnabled = !busy && working;
        UndoArchiveEditMenu.IsEnabled = !busy && Current is { IsArchive: true } undoLocation && archiveUndo.ContainsKey(undoLocation.Path);
    }

    private void LayoutPanes()
    {
        if (NavigationColumn == null) return;
        bool narrow = ActualWidth < 880;
        bool left = !quickView && (!twoPanes || ActualWidth >= 1100) && (narrow ? narrowSidebar : sidebar);
        bool right = inspector && !quickView && (!twoPanes || ActualWidth >= 1300) && !(narrow && left);
        NavigationColumn.MinWidth = left ? 170 : 0;
        NavigationColumn.MaxWidth = left ? 360 : 0;
        InspectorColumn.MinWidth = right ? 220 : 0;
        InspectorColumn.MaxWidth = right ? 440 : 0;
        double navigation = left ? Math.Clamp(navigationWidth, 170, 360) : 0;
        double details = right ? Math.Clamp(inspectorWidth, 220, 440) : 0;
        double available = ActualWidth - 300 - (left ? 6 : 0) - (right ? 6 : 0);
        double overflow = Math.Max(0, navigation + details - available);
        if (overflow > 0)
        {
            double navRoom = left ? navigation - 170 : 0;
            double detailsRoom = right ? details - 220 : 0;
            double navReduction = navRoom + detailsRoom > 0 ? Math.Min(navRoom, overflow * navRoom / (navRoom + detailsRoom)) : 0;
            navigation -= navReduction;
            details -= Math.Min(detailsRoom, overflow - navReduction);
        }
        NavigationColumn.Width = new GridLength(navigation);
        InspectorColumn.Width = new GridLength(details);
        NavigationDividerColumn.Width = new GridLength(left ? 6 : 0);
        InspectorDividerColumn.Width = new GridLength(right ? 6 : 0);
        NavigationDivider.Visibility = left ? Visibility.Visible : Visibility.Collapsed;
        InspectorDivider.Visibility = right ? Visibility.Visible : Visibility.Collapsed;
        NavigationPanel.Visibility = left ? Visibility.Visible : Visibility.Collapsed;
        InspectorPanel.Visibility = right ? Visibility.Visible : Visibility.Collapsed;
        PreviewButton.IsEnabled = !quickView;
        NavigationButton.IsEnabled = !quickView;
        PreviewButton.Visibility = NavigationButton.Visibility = quickView ? Visibility.Collapsed : Visibility.Visible;
        NavigationMenu.IsChecked = left;
        PreviewMenu.IsChecked = right;
        QuickViewMenu.IsChecked = quickView;
        TwoPaneMenu.IsChecked = twoPanes;
        TabStrip.MaxWidth = Math.Max(100, Math.Min(820, ActualWidth - 224));
        Visibility compactLabels = ActualWidth >= 750 ? Visibility.Visible : Visibility.Collapsed;
        foreach (TextBlock label in new[] { AddLabel, VerifyLabel, DeleteLabel, PropertiesLabel, PreviewButtonLabel })
            label.Visibility = compactLabels;
        FitCompactColumns();
    }

    private void NavigationDividerDragCompleted(object sender, System.Windows.Controls.Primitives.DragCompletedEventArgs e)
    {
        navigationWidth = Math.Clamp(NavigationColumn.ActualWidth, 170, 360);
        MainColumn.Width = new GridLength(1, GridUnitType.Star);
    }

    private void InspectorDividerDragCompleted(object sender, System.Windows.Controls.Primitives.DragCompletedEventArgs e)
    {
        inspectorWidth = Math.Clamp(InspectorColumn.ActualWidth, 220, 440);
        MainColumn.Width = new GridLength(1, GridUnitType.Star);
    }

    private void ApplyTheme()
    {
        ResourceDictionary resources = Application.Current.Resources;
        Themes.Apply(resources, theme);
        resources[SystemColors.MenuBrushKey] = resources["Raised"];
        resources[SystemColors.MenuTextBrushKey] = resources["Ink"];
        resources[SystemColors.ControlTextBrushKey] = resources["Ink"];
        resources[SystemColors.HighlightBrushKey] = resources["Selected"];
        resources[SystemColors.HighlightTextBrushKey] = resources["Ink"];
        resources[SystemColors.GrayTextBrushKey] = resources["Muted"];
        foreach (MenuItem option in AppearanceMenu.Items.OfType<MenuItem>())
            option.IsChecked = Equals(option.Tag, theme.ToString());
    }

    private void SystemSettingsChanged(object? sender, PropertyChangedEventArgs args)
    {
        if (args.PropertyName == nameof(SystemParameters.HighContrast)) ApplyTheme();
    }

    private void SetGridView(bool enabled)
    {
        if (secondaryActive ? secondaryGridView == enabled : gridView == enabled) return;
        ListBox oldList = CurrentList;
        WorkspaceRow[] selection = oldList.SelectedItems.OfType<WorkspaceRow>().ToArray();
        applyingRows = true;
        if (secondaryActive)
        {
            secondaryGridView = enabled;
            SecondaryList.Visibility = enabled ? Visibility.Collapsed : Visibility.Visible;
            SecondaryGridList.Visibility = enabled ? Visibility.Visible : Visibility.Collapsed;
        }
        else
        {
            gridView = enabled;
            DetailsList.Visibility = enabled ? Visibility.Collapsed : Visibility.Visible;
            GridList.Visibility = enabled ? Visibility.Visible : Visibility.Collapsed;
        }
        oldList.UnselectAll();
        foreach (WorkspaceRow row in selection) CurrentList.SelectedItems.Add(row);
        applyingRows = false;
        UpdateViewControls();
        UpdateSelection();
    }

    private void UpdateViewControls()
    {
        bool icons = secondaryActive ? secondaryGridView : gridView;
        DetailsMenu.IsChecked = !icons;
        GridMenu.IsChecked = icons;
        ThumbnailMenu.IsChecked = icons && thumbnailView;
        GridMenu.IsChecked = icons && !thumbnailView;
        DetailsToggle.Style = (Style)FindResource(icons ? typeof(Button) : "SubtleButton");
        GridToggle.Style = (Style)FindResource(icons && !thumbnailView ? "SubtleButton" : typeof(Button));
        ThumbnailToggle.Style = (Style)FindResource(icons && thumbnailView ? "SubtleButton" : typeof(Button));
        CompactDetailsToggle.Style = (Style)FindResource(icons ? typeof(Button) : "SubtleButton");
        CompactGridToggle.Style = (Style)FindResource(icons ? "SubtleButton" : typeof(Button));
    }

    private void SetQuickView(bool enabled)
    {
        if (quickView == enabled) return;
        if (enabled && twoPanes) TwoPaneClick(this, new RoutedEventArgs());
        if (enabled)
        {
            fullWindowState = WindowState;
            fullBounds = WindowState == WindowState.Normal ? new Rect(Left, Top, Width, Height) : RestoreBounds;
            if (WindowState == WindowState.Maximized) WindowState = WindowState.Normal;
            fullGridView = gridView;
            quickView = true;
            SetCompactColumns(true);
            SetGridView(true);
            MinWidth = 520;
            MinHeight = 320;
            Width = 532;
            Height = 380;
            Left = fullBounds.Left + (fullBounds.Width - Width) / 2;
            Top = fullBounds.Top + (fullBounds.Height - Height) / 2;
        }
        else
        {
            quickView = false;
            SetCompactColumns(false);
            SetGridView(fullGridView);
            if (WindowState == WindowState.Maximized) WindowState = WindowState.Normal;
            MinWidth = 780;
            MinHeight = 490;
            Width = fullBounds.Width;
            Height = fullBounds.Height;
            Left = fullBounds.Left;
            Top = fullBounds.Top;
            if (fullWindowState == WindowState.Maximized) WindowState = WindowState.Maximized;
        }
        TitleRow.Height = new GridLength(41);
        MenuRow.Height = new GridLength(enabled ? 44 : 35);
        ToolbarRow.Height = new GridLength(enabled ? 0 : 47);
        AddressRow.Height = new GridLength(enabled ? 0 : 43);
        FooterRow.Height = new GridLength(enabled ? 0 : 32);
        WorkspaceTitleBar.Visibility = WorkspaceMenuBar.Visibility = WorkspaceToolbar.Visibility =
            WorkspaceAddressBar.Visibility = WorkspaceFooter.Visibility = enabled ? Visibility.Collapsed : Visibility.Visible;
        CompactTitleBar.Visibility = CompactCommandBar.Visibility = enabled ? Visibility.Visible : Visibility.Collapsed;
        ApplyRowDensity();
        LayoutPanes();
        UpdateViewControls();
        UpdateSelection();
    }

    private void CompactMoreClick(object sender, RoutedEventArgs e)
    {
        if (CompactMore.ContextMenu is not { } menu) return;
        menu.PlacementTarget = CompactMore;
        menu.Placement = System.Windows.Controls.Primitives.PlacementMode.Bottom;
        menu.IsOpen = true;
    }

    private void ApplyRowDensity()
    {
        if (quickView) DetailsList.ItemContainerStyle = (Style)FindResource("CompactListItem");
        else if (preferences.DenseRows) DetailsList.ItemContainerStyle = (Style)FindResource("DenseListItem");
        else DetailsList.ClearValue(ItemsControl.ItemContainerStyleProperty);
    }

    private void MinimizeClick(object sender, RoutedEventArgs e) => SystemCommands.MinimizeWindow(this);
    private void MaximizeClick(object sender, RoutedEventArgs e)
    {
        if (WindowState == WindowState.Maximized) SystemCommands.RestoreWindow(this);
        else SystemCommands.MaximizeWindow(this);
    }
    private void CloseClick(object sender, RoutedEventArgs e) => Close();

    private void OnClosing(object? sender, CancelEventArgs e)
    {
        if (!busy)
        {
            if (workingCopies.Count == 0) return;
            e.Cancel = true;
            if (!resolvingEdits)
            {
                resolvingEdits = true;
                Dispatcher.BeginInvoke(() => _ = ResolveEditsBeforeClosingAsync());
            }
            return;
        }
        e.Cancel = true;
        if (workingCopies.Count > 0)
        {
            if (!resolvingEdits)
                MessageBox.Show(this, "归档操作仍在运行。请等待当前操作完成后再关闭工作副本。", Title);
            return;
        }
        if (closeWhenIdle || MessageBox.Show(this, "归档操作仍在运行。是否中止操作并关闭窗口？", Title,
                MessageBoxButton.YesNo, MessageBoxImage.Warning, MessageBoxResult.No) != MessageBoxResult.Yes) return;
        closeWhenIdle = true;
        lifetime.Cancel();
    }
    private void FindClick(object sender, RoutedEventArgs e) { SearchBox.Focus(); SearchBox.SelectAll(); }
    private void ClearSearchClick(object sender, RoutedEventArgs e) { SearchBox.Clear(); SearchBox.Focus(); }
    private void ClearSelectionClick(object sender, RoutedEventArgs e) => CurrentList.UnselectAll();
    private void SelectAllClick(object sender, RoutedEventArgs e) => CurrentList.SelectAll();
    private void DetailsClick(object sender, RoutedEventArgs e) { thumbnailView = false; SetGridView(false); UpdateViewControls(); }
    private void GridClick(object sender, RoutedEventArgs e) { thumbnailView = false; UpdateTileMode(); SetGridView(true); UpdateViewControls(); }
    private void ThumbnailClick(object sender, RoutedEventArgs e)
    {
        thumbnailView = true;
        SetGridView(true);
        UpdateTileMode();
        Refilter();
        UpdateViewControls();
    }

    private void UpdateTileMode()
    {
        DataTemplate template = (DataTemplate)FindResource(thumbnailView ? "ThumbnailTileTemplate" : "IconTileTemplate");
        foreach (ListBox list in new[] { GridList, SecondaryGridList })
        {
            list.ItemTemplate = template;
            list.Tag = thumbnailView;
            list.InvalidateMeasure();
        }
    }
    private void QuickViewClick(object sender, RoutedEventArgs e) => SetQuickView(!quickView);
    private void TwoPaneClick(object sender, RoutedEventArgs e)
    {
        if (busy || quickView) return;
        twoPanes = !twoPanes;
        if (twoPanes)
        {
            if (secondaryTab == null)
            {
                secondaryTab = new(Current ?? new(Environment.CurrentDirectory));
                secondaryRows = [.. rows];
                secondaryArchiveEntries = archiveEntries;
            }
            SecondaryList.ItemsSource = secondaryRows;
            SecondaryGridList.ItemsSource = secondaryRows;
            ConfigureSecondaryDetailColumns(secondaryTab.Location.IsArchive);
            SecondaryPaneColumn.Width = new GridLength(1, GridUnitType.Star);
            PaneDividerColumn.Width = new GridLength(5);
            PaneDivider.Visibility = SecondaryPane.Visibility = Visibility.Visible;
            SidebarFilterPanel.Visibility = Visibility.Collapsed;
            PrimaryFilterStrip.Visibility = SecondaryFilterStrip.Visibility = Visibility.Visible;
            secondaryActive = true;
            Refilter();
            secondaryActive = false;
            UpdateStatus();
            UpdateSelection();
        }
        else
        {
            if (secondaryActive) ActivatePane(false);
            SecondaryPane.Visibility = PaneDivider.Visibility = Visibility.Collapsed;
            SecondaryPaneColumn.Width = PaneDividerColumn.Width = new GridLength(0);
            SidebarFilterPanel.Visibility = Visibility.Visible;
            PrimaryFilterStrip.Visibility = SecondaryFilterStrip.Visibility = Visibility.Collapsed;
        }
        LayoutPanes();
        UpdateButtons();
    }

    private void ActivatePane(bool secondary)
    {
        if (secondaryActive == secondary || (secondary && !twoPanes)) return;
        secondaryActive = secondary;
        UpdateViewControls();
        Address.Text = Current?.Address ?? "";
        SyncPaneFilterControls();
        if (Current is { } location) UpdateTree(location);
        UpdateSelection();
        UpdateStatus();
    }

    private async Task RefreshOppositePaneAsync(CancellationToken token)
    {
        if (!twoPanes) return;
        bool original = secondaryActive;
        secondaryActive = !original;
        try
        {
            if (Current is { } location)
                await GoAsync(location, false, 0, token, secondaryActive ? null : active, force: true);
        }
        finally
        {
            secondaryActive = original;
            Address.Text = Current?.Address ?? "";
            SyncPaneFilterControls();
            if (Current is { } location) UpdateTree(location);
            UpdateSelection();
        }
    }

    private void PrimaryPaneFocus(object sender, KeyboardFocusChangedEventArgs e) => ActivatePane(false);
    private void SecondaryPaneFocus(object sender, KeyboardFocusChangedEventArgs e) => ActivatePane(true);
    private void PrimaryPaneMouseDown(object sender, MouseButtonEventArgs e) => ActivatePane(false);
    private void SecondaryPaneMouseDown(object sender, MouseButtonEventArgs e) => ActivatePane(true);
    private void NavigationClick(object sender, RoutedEventArgs e)
    {
        if (quickView) return;
        if (ActualWidth < 880) narrowSidebar = !narrowSidebar;
        else sidebar = !sidebar;
        LayoutPanes();
        UpdateSelection();
    }

    private void PreviewClick(object sender, RoutedEventArgs e)
    {
        if (quickView) return;
        inspector = InspectorPanel.Visibility != Visibility.Visible;
        if (inspector && ActualWidth < 880) narrowSidebar = false;
        LayoutPanes();
        UpdateSelection();
    }
    private void AboutClick(object sender, RoutedEventArgs e) =>
        MessageBox.Show(this, "Zipsy\nWPF / .NET 10 · 7-Zip 26.06\n\n界面图标由 Kubai Icons 提供。", "关于 Zipsy");
    private void ThemeClick(object sender, RoutedEventArgs e)
    {
        if (sender is not FrameworkElement { Tag: string name } || !Enum.TryParse(name, out ColorTheme value)) return;
        theme = value;
        ApplyTheme();
        Themes.Write(theme);
    }

    private async void SettingsClick(object sender, RoutedEventArgs e)
    {
        if (busy) return;
        var dialog = new SettingsWindow { Owner = this };
        if (dialog.ShowDialog() != true) return;
        bool refresh = preferences.ShowHiddenFiles != dialog.Preferences.ShowHiddenFiles && Current is { IsArchive: false };
        try
        {
            AppPreferencesStore.Save(dialog.Preferences);
            App.SetOpenAction(dialog.ChosenAction);
            Themes.Write(dialog.ChosenTheme);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or System.Security.SecurityException)
        {
            MessageBox.Show(this, ex.Message, Title, MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }
        preferences = dialog.Preferences;
        theme = dialog.ChosenTheme;
        ApplyTheme();
        ApplyRowDensity();
        UpdateArchiveOpenMenu();
        if (refresh && Current is { } location)
            await RunWorkAsync("正在刷新…", token => GoAsync(location, false, 0, token, force: true));
    }

    private void FilterClick(object sender, RoutedEventArgs e)
    {
        if (sender is not Button { Tag: string value } button) return;
        if (button.Parent == PrimaryFilterBar) ActivatePane(false);
        else if (button.Parent == SecondaryFilterBar) ActivatePane(true);
        typeFilter = value;
        SyncPaneFilterControls();
        Refilter();
    }

    private void RememberFilterClick(object sender, RoutedEventArgs e)
    {
        rememberTypeFilter = !rememberTypeFilter;
        try
        {
            using RegistryKey key = Registry.CurrentUser.CreateSubKey(@"Software\Zipsy\Options");
            key.SetValue("RememberTypeFilter", rememberTypeFilter ? 1 : 0, RegistryValueKind.DWord);
        }
        catch (UnauthorizedAccessException) { }
        UpdateRememberFilterButton();
    }

    private void UpdateRememberFilterButton()
    {
        RememberFilterButton.Style = (Style)FindResource(rememberTypeFilter ? "SubtleButton" : typeof(Button));
        RememberFilterIcon.NameKey = "Bookmark";
        RememberFilterIcon.SetResourceReference(ForegroundProperty, rememberTypeFilter ? "Accent" : "Muted");
        string label = rememberTypeFilter ? "记住筛选：切换位置后保留" : "不记住筛选：切换位置后显示全部";
        RememberFilterButton.ToolTip = label;
        AutomationProperties.SetName(RememberFilterButton, label);
    }

    private void InitializePaneFilterBars()
    {
        (string Id, string Icon, string Label)[] filters =
        [
            ("all", "files", "全部"), ("archive", "file-archive", "压缩包"),
            ("image", "file-image", "图片"), ("doc", "file-code", "代码/文档"),
            ("media", "file-video", "媒体"), ("binary", "app-window", "程序")
        ];
        foreach (WrapPanel bar in new[] { PrimaryFilterBar, SecondaryFilterBar })
            foreach (var (id, icon, label) in filters)
            {
                var button = new Button { Tag = id, ToolTip = label, Width = 31, Height = 28, Padding = new Thickness(0), Margin = new Thickness(0, 0, 4, 0),
                    Content = new KubaiFilterIcon { NameKey = icon, Width = 16, Height = 16 } };
                button.Click += FilterClick;
                bar.Children.Add(button);
            }
    }

    private void SyncPaneFilterControls()
    {
        if (SearchBox == null || SearchCue == null || ClearSearchButton == null || FilterBar == null) return;
        syncingPaneFilters = true;
        try { SearchBox.Text = searchFilter; }
        finally { syncingPaneFilters = false; }
        SearchCue.Visibility = searchFilter.Length == 0 ? Visibility.Visible : Visibility.Collapsed;
        ClearSearchButton.Visibility = searchFilter.Length == 0 ? Visibility.Collapsed : Visibility.Visible;
        foreach (Button button in FilterBar.Children.OfType<Button>())
            button.Style = (Style)FindResource(Equals(button.Tag, typeFilter) ? "SubtleButton" : typeof(Button));
        foreach (Button button in PrimaryFilterBar.Children.OfType<Button>())
            button.Style = (Style)FindResource(Equals(button.Tag, primaryTypeFilter) ? "SubtleButton" : typeof(Button));
        foreach (Button button in SecondaryFilterBar.Children.OfType<Button>())
            button.Style = (Style)FindResource(Equals(button.Tag, secondaryTypeFilter) ? "SubtleButton" : typeof(Button));
    }

    private void SearchChanged(object sender, TextChangedEventArgs e)
    {
        if (SearchCue == null || ClearSearchButton == null) return;
        if (syncingPaneFilters) return;
        searchFilter = SearchBox.Text;
        SearchCue.Visibility = SearchBox.Text.Length == 0 ? Visibility.Visible : Visibility.Collapsed;
        ClearSearchButton.Visibility = SearchBox.Text.Length == 0 ? Visibility.Collapsed : Visibility.Visible;
        Refilter();
    }

    private void DetailsScrollChanged(object sender, ScrollChangedEventArgs e)
    {
        if (e.OriginalSource is not ScrollViewer { TemplatedParent: ListView owner } ||
            owner != DetailsList || e.ViewportWidth == detailsViewportWidth) return;
        detailsViewportWidth = e.ViewportWidth;
        UpdateDetailsHorizontalScroll();
    }

    private void DetailColumnChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (!configuringDetailColumns && (e.PropertyName is nameof(GridViewColumn.Width) or nameof(GridViewColumn.ActualWidth)))
            UpdateDetailsHorizontalScroll();
    }

    private void UpdateDetailsHorizontalScroll()
    {
        if (detailsViewportWidth <= 0) return;
        // Virtualized rows can retain their previous measured widths after the window shrinks.
        // Use the current columns to decide whether horizontal scrolling is needed.
        double columnWidth = DetailColumns.Columns.Sum(column => double.IsNaN(column.Width) ? column.ActualWidth : column.Width);
        var visibility = columnWidth + DetailsColumnInsets > detailsViewportWidth + 1
            ? ScrollBarVisibility.Auto : ScrollBarVisibility.Disabled;
        ScrollViewer.SetHorizontalScrollBarVisibility(DetailsList, visibility);
    }
    private void SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (applyingRows || sender is not ListBox { Visibility: Visibility.Visible } list) return;
        ActivatePane(ReferenceEquals(list, SecondaryList) || ReferenceEquals(list, SecondaryGridList));
        if (e.AddedItems.OfType<WorkspaceRow>().LastOrDefault() is { } added) activePreviewRow = added;
        else if (activePreviewRow != null && !list.SelectedItems.Contains(activePreviewRow))
            activePreviewRow = list.SelectedItems.OfType<WorkspaceRow>().LastOrDefault();
        UpdateSelection();
    }

    private void RowCheckClick(object sender, RoutedEventArgs e)
    {
        if (sender is not CheckBox box) return;
        for (DependencyObject? parent = box; parent != null; parent = VisualTreeHelper.GetParent(parent))
            if (parent is ListViewItem row)
            {
                if (ItemsControl.ItemsControlFromItemContainer(row) is ListBox list)
                    ActivatePane(ReferenceEquals(list, SecondaryList));
                row.IsSelected = box.IsChecked == true;
                activePreviewRow = row.IsSelected ? row.DataContext as WorkspaceRow : null;
                row.Focus();
                UpdateSelection();
                e.Handled = true;
                break;
            }
    }

    private void HeaderSelectClick(object sender, RoutedEventArgs e)
    {
        if (HeaderSelect.IsChecked == true) DetailsList.SelectAll();
        else DetailsList.UnselectAll();
        e.Handled = true;
    }

    private void SecondaryHeaderSelectClick(object sender, RoutedEventArgs e)
    {
        ActivatePane(true);
        if (SecondaryHeaderSelect.IsChecked == true) SecondaryList.SelectAll();
        else SecondaryList.UnselectAll();
        e.Handled = true;
    }

    private void ColumnClick(object sender, RoutedEventArgs e)
    {
        if (e.OriginalSource is not GridViewColumnHeader header || header.Column == null) return;
        bool secondary = HeaderBelongsTo(header, SecondaryList);
        ActivatePane(secondary);
        string key = header.Column == NameColumn || header.Column == SecondaryNameColumn ? "名称" : header.Content as string ?? "";
        if (key == sortKey) ascending = !ascending;
        else { sortKey = key; ascending = true; }
        Refilter();
    }

    private async void OpenClick(object sender, RoutedEventArgs e)
    {
        var dialog = new OpenFileDialog { Filter = ArchiveFilter };
        if (dialog.ShowDialog(this) == true)
            await RunWorkAsync("正在打开归档…", token => OpenPathAsync(dialog.FileName, true, token));
    }

    private async void NewTabClick(object sender, RoutedEventArgs e)
    {
        await RunWorkAsync("正在打开标签页…", token => GoAsync(Current ?? new(Environment.CurrentDirectory), true, 0, token));
    }

    private async void CloseTabClick(object sender, RoutedEventArgs e)
    {
        if (active == null || tabs.Count < 2 || busy) return;
        e.Handled = true;
        WorkspaceTab closing = sender is FrameworkElement { Tag: WorkspaceTab target } ? target : active;
        if (closing != active)
        {
            tabs.Remove(closing);
            ReleaseNestedArchives();
            RenderTabs();
            UpdateButtons();
            return;
        }
        int index = tabs.IndexOf(closing);
        WorkspaceTab next = index > 0 ? tabs[index - 1] : tabs[index + 1];
        await RunWorkAsync("正在关闭标签页…", async token =>
        {
            await GoAsync(next.Location, false, 0, token, next);
            tabs.Remove(closing);
            ReleaseNestedArchives();
            RenderTabs();
        });
    }

    private void ReleaseNestedArchives()
    {
        string[] referenced = tabs.SelectMany(tab => tab.ArchivePaths).ToArray();
        foreach (string directory in nestedArchiveDirectories.ToArray())
        {
            string prefix = Path.TrimEndingDirectorySeparator(directory) + Path.DirectorySeparatorChar;
            if (referenced.Any(path => path.StartsWith(prefix, StringComparison.OrdinalIgnoreCase))) continue;
            try
            {
                Directory.Delete(directory, recursive: true);
                nestedArchiveDirectories.Remove(directory);
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }
    }

    private async void BackClick(object sender, RoutedEventArgs e)
    {
        if (CurrentTab?.Back() is { } location) await RunWorkAsync("正在返回…", token => GoAsync(location, false, -1, token));
    }

    private async void ForwardClick(object sender, RoutedEventArgs e)
    {
        if (CurrentTab?.Forward() is { } location) await RunWorkAsync("正在前进…", token => GoAsync(location, false, 1, token));
    }

    private async void UpClick(object sender, RoutedEventArgs e)
    {
        if (Current is not { } current) return;
        Location? parent = current.IsArchive && current.Folder.Length > 0 ?
            current with { Folder = current.Folder.LastIndexOf('/') is int split && split >= 0 ? current.Folder[..split] : "" } :
            Path.GetDirectoryName(current.Path.TrimEnd('\\')) is { Length: > 0 } directory ? new(directory) : null;
        if (parent != null) await RunWorkAsync("正在打开上一级…", token => GoAsync(parent, false, 0, token));
    }

    private async void RefreshClick(object sender, RoutedEventArgs e)
    {
        if (Current is { } location) await RunWorkAsync("正在刷新…", token => GoAsync(location, false, 0, token, force: true));
    }

    private async void AddressKeyDown(object sender, KeyEventArgs e)
    {
        if (e.Key != Key.Enter) return;
        e.Handled = true;
        string path = Address.Text;
        await RunWorkAsync("正在打开…", token => OpenPathAsync(path, false, token));
        if (Current != null) Address.Text = Current.Address;
    }

    private async void TreeChanged(object sender, RoutedPropertyChangedEventArgs<object> e)
    {
        if (rebuildingTree || e.NewValue is not TreeViewItem { Tag: string path } || Current is not { } current) return;
        Location destination = current.IsArchive ? current with { Folder = path } : new(path);
        if (current != destination) await RunWorkAsync("正在打开目录…", token => GoAsync(destination, false, 0, token));
    }

    private void FileRowPointerDown(object sender, MouseButtonEventArgs e)
    {
        if (sender is ListBox clickedList && e.OriginalSource is DependencyObject clickedSource &&
            ItemsControl.ContainerFromElement(clickedList, clickedSource) is ListBoxItem { DataContext: WorkspaceRow clicked })
        {
            activePreviewRow = clicked;
            _ = Dispatcher.BeginInvoke(UpdateSelection, System.Windows.Threading.DispatcherPriority.Background);
        }
        if (e.ClickCount != 2 || sender is not ListBox list || e.OriginalSource is not DependencyObject source)
        {
            FileDragStart(sender, e);
            return;
        }
        for (DependencyObject? element = source; element != null && element != list; element = VisualTreeHelper.GetParent(element))
            if (element is CheckBox) return;
        if (ItemsControl.ContainerFromElement(list, source) is not ListBoxItem { DataContext: WorkspaceRow row }) return;
        fileDragOrigin = null;
        e.Handled = true;
        OpenSelected(row);
    }

    private async void OpenSelected(WorkspaceRow? clickedRow = null)
    {
        if (Current is not { } current || (clickedRow ?? PreviewSelection) is not { } row) return;
        if (row.IsFolder)
            await RunWorkAsync("正在打开目录…", token => GoAsync(current.IsArchive ? current with { Folder = row.Path } : new(row.Path), false, 0, token));
        else if (!current.IsArchive && IsArchiveFile(row.Path))
        {
            ArchiveOpenAction action = App.OpenAction();
            if (action == ArchiveOpenAction.ExtractHere)
                await RunWorkAsync("正在解压…", async token =>
                {
                    await ExtractBesideArchiveAsync(row.Path, token);
                    await GoAsync(current, false, 0, token, force: true);
                });
            else
                await RunWorkAsync("正在打开归档…", async token =>
                {
                    await OpenPathAsync(row.Path, true, token);
                    if (action == ArchiveOpenAction.QuickView) SetQuickView(true);
                });
        }
        else if (current.IsArchive)
        {
            if (IsArchiveFile(row.Path))
            {
                await RunWorkAsync("正在打开嵌套归档…", token => OpenNestedArchiveAsync(current, row, token));
                return;
            }
            inspector = true;
            LayoutPanes();
            await ShowPreviewAsync(row);
        }
        else Launch(row.Path);
    }

    private async Task OpenNestedArchiveAsync(Location current, WorkspaceRow row, CancellationToken token)
    {
        DirectoryInfo directory = AppPreferencesStore.CreateTempDirectory("zipsy-nested-");
        bool registered = false;
        try
        {
            await WithPasswordAsync(current.Path, async password =>
            {
                await engine.ExtractAsync(current.Path, directory.FullName, [row.Path], password, token);
                return true;
            }, saveAfterExtraction: true);
            string? extracted = Directory.EnumerateFiles(directory.FullName, "*", SearchOption.AllDirectories)
                .FirstOrDefault(path => string.Equals(Path.GetFileName(path), row.Name, StringComparison.OrdinalIgnoreCase))
                ?? Directory.EnumerateFiles(directory.FullName, "*", SearchOption.AllDirectories).FirstOrDefault();
            if (extracted == null) throw new IOException("未能提取嵌套压缩包：" + row.Name);
            nestedArchiveDirectories.Add(directory.FullName);
            registered = true;
            await OpenPathAsync(extracted, true, token);
        }
        catch
        {
            if (registered) nestedArchiveDirectories.Remove(directory.FullName);
            try { directory.Delete(recursive: true); } catch (IOException) { } catch (UnauthorizedAccessException) { }
            throw;
        }
    }

    private void Launch(string executable, string? argument = null)
    {
        try
        {
            var start = new ProcessStartInfo(executable) { UseShellExecute = true };
            if (argument != null) start.ArgumentList.Add(argument);
            Process.Start(start);
        }
        catch (Win32Exception ex) { MessageBox.Show(this, ex.Message, Title); }
    }

    private void WindowKeyDown(object sender, KeyEventArgs e)
    {
        if (RunFavoriteShortcut(e)) { e.Handled = true; return; }
        if (Keyboard.Modifiers.HasFlag(ModifierKeys.Control))
        {
            switch (e.Key)
            {
                case Key.O: OpenClick(sender, e); break;
                case Key.N: CreateClick(sender, e); break;
                case Key.W: CloseTabClick(sender, e); break;
                case Key.F: FindClick(sender, e); break;
                case Key.R: RefreshClick(sender, e); break;
                case Key.S when SaveWorkingCopyMenu.IsEnabled: SaveWorkingCopyClick(sender, e); break;
                case Key.Z when Keyboard.FocusedElement is not TextBox && UndoArchiveEditMenu.IsEnabled: UndoArchiveEditClick(sender, e); break;
                case Key.T: TestClick(sender, e); break;
                case Key.A when Keyboard.FocusedElement is not TextBox: CurrentList.SelectAll(); break;
                default: return;
            }
        }
        else if (Keyboard.Modifiers == ModifierKeys.Alt)
        {
            switch (e.SystemKey)
            {
                case Key.Left: BackClick(sender, e); break;
                case Key.Right: ForwardClick(sender, e); break;
                case Key.Up: UpClick(sender, e); break;
                case Key.P: PreviewClick(sender, e); break;
                case Key.E: ExtractClick(sender, e); break;
                case Key.F12: FolderHistoryClick(sender, e); break;
                default: return;
            }
        }
        else
        {
            switch (e.Key)
            {
                case Key.F9: TwoPaneClick(sender, e); break;
                case Key.F2 when CurrentList.IsKeyboardFocusWithin: RenameClick(sender, e); break;
                case Key.F4 when Keyboard.Modifiers == ModifierKeys.Shift && CurrentList.IsKeyboardFocusWithin: CreateFileClick(sender, e); break;
                case Key.F5 when Keyboard.Modifiers == ModifierKeys.None && CurrentList.IsKeyboardFocusWithin && Selected.Length > 0: CopyToClick(sender, e); break;
                case Key.F5: RefreshClick(sender, e); break;
                case Key.F6 when CurrentList.IsKeyboardFocusWithin: MoveToClick(sender, e); break;
                case Key.F7 when CurrentList.IsKeyboardFocusWithin: CreateFolderClick(sender, e); break;
                case Key.Delete when CurrentList.IsKeyboardFocusWithin: DeleteClick(sender, e); break;
                case Key.Space when PreviewSelection is { IsFolder: false } &&
                    Keyboard.FocusedElement is not TextBox and not PasswordBox and not ComboBox and
                        not Button and not MenuItem and not TreeViewItem: SpacePreview(); break;
                case Key.Enter when CurrentList.IsKeyboardFocusWithin: OpenSelected(); break;
                default: return;
            }
        }
        e.Handled = true;
    }

}
