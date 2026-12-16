using Microsoft.Win32;
using System.ComponentModel;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;

namespace Originium;

public partial class MainWindow
{
    private const string ColumnSettingsPath = @"Software\Originium\Workspace\Columns";
    private readonly HashSet<string> visibleDiskColumns = ["name", "size", "type", "modified", "created", "attributes"];
    private readonly HashSet<string> visibleArchiveColumns = ["name", "size", "type", "modified", "packed", "ratio", "crc", "method"];
    private bool configuringDetailColumns;
    private bool compactColumns;
    private readonly Dictionary<GridViewColumn, double> fullColumnWidths = new();

    private (string Key, string Label, GridViewColumn Column)[] DetailColumnDefinitions() =>
    [
        ("name", "名称", NameColumn), ("size", "原始大小", OriginalColumn),
        ("type", "类型", TypeColumn), ("modified", "修改时间", ModifiedColumn),
        ("created", "创建时间", CreatedColumn), ("attributes", "属性", AttributesColumn),
        ("packed", "压缩后", PackedColumn), ("ratio", "压缩率", RatioColumn),
        ("crc", "CRC32", CrcColumn), ("method", "压缩算法", MethodColumn),
        ("encrypted", "加密", EncryptedColumn)
    ];

    private (string Key, string Label, GridViewColumn Column)[] SecondaryColumnDefinitions() =>
    [
        ("name", "名称", SecondaryNameColumn), ("size", "原始大小", SecondarySizeColumn),
        ("type", "类型", SecondaryTypeColumn), ("modified", "修改时间", SecondaryModifiedColumn),
        ("created", "创建时间", SecondaryCreatedColumn), ("attributes", "属性", SecondaryAttributesColumn),
        ("packed", "压缩后", SecondaryPackedColumn), ("ratio", "压缩率", SecondaryRatioColumn),
        ("crc", "CRC32", SecondaryCrcColumn), ("method", "压缩算法", SecondaryMethodColumn),
        ("encrypted", "加密", SecondaryEncryptedColumn)
    ];

    private void InitializeDetailColumns()
    {
        using RegistryKey? key = Registry.CurrentUser.OpenSubKey(ColumnSettingsPath);
        var definitions = DetailColumnDefinitions();
        foreach (var (id, _, column) in definitions)
        {
            if (key?.GetValue("Width_" + id) is int width and >= 48 and <= 1200)
                column.Width = width;
            ((INotifyPropertyChanged)column).PropertyChanged += DetailColumnChanged;
        }
        foreach (var (id, _, column) in SecondaryColumnDefinitions())
            if (key?.GetValue("Width_Right_" + id) is int width and >= 48 and <= 1200)
                column.Width = width;
        ReadVisibility(key, "Disk", visibleDiskColumns, definitions);
        ReadVisibility(key, "Archive", visibleArchiveColumns, definitions);
        ConfigureDetailColumns(false);
        ConfigureSecondaryDetailColumns(false);
    }

    private static void ReadVisibility(RegistryKey? key, string name, HashSet<string> target,
        (string Key, string Label, GridViewColumn Column)[] definitions)
    {
        if (key?.GetValue(name) is not string stored) return;
        HashSet<string> known = definitions.Select(definition => definition.Key).ToHashSet(StringComparer.Ordinal);
        string[] parts = stored.Split(',', StringSplitOptions.RemoveEmptyEntries);
        target.Clear();
        target.Add("name");
        foreach (string part in parts)
            if (known.Contains(part)) target.Add(part);
    }

    private void SaveDetailColumns()
    {
        using RegistryKey key = Registry.CurrentUser.CreateSubKey(ColumnSettingsPath);
        key.SetValue("Disk", string.Join(',', visibleDiskColumns.OrderBy(id => id, StringComparer.Ordinal)));
        key.SetValue("Archive", string.Join(',', visibleArchiveColumns.OrderBy(id => id, StringComparer.Ordinal)));
        foreach (var (id, _, column) in DetailColumnDefinitions())
        {
            double width = compactColumns && fullColumnWidths.TryGetValue(column, out double saved) ? saved : column.Width;
            if (double.IsFinite(width) && width >= 48)
                key.SetValue("Width_" + id, (int)Math.Round(Math.Min(width, 1200)), RegistryValueKind.DWord);
        }
        foreach (var (id, _, column) in SecondaryColumnDefinitions())
            if (double.IsFinite(column.Width) && column.Width >= 48)
                key.SetValue("Width_Right_" + id, (int)Math.Round(Math.Min(column.Width, 1200)), RegistryValueKind.DWord);
    }

    private void ConfigureDetailColumns(bool archive)
    {
        if (compactColumns) return;
        HashSet<string> visible = archive ? visibleArchiveColumns : visibleDiskColumns;
        GridViewColumn[] desired = DetailColumnDefinitions()
            .Where(definition => visible.Contains(definition.Key)).Select(definition => definition.Column).ToArray();
        if (DetailColumns.Columns.SequenceEqual(desired)) return;
        configuringDetailColumns = true;
        try
        {
            DetailColumns.Columns.Clear();
            foreach (GridViewColumn column in desired) DetailColumns.Columns.Add(column);
        }
        finally { configuringDetailColumns = false; }
        UpdateDetailsHorizontalScroll();
    }

    private void ConfigureSecondaryDetailColumns(bool archive)
    {
        HashSet<string> visible = archive ? visibleArchiveColumns : visibleDiskColumns;
        GridViewColumn[] desired = SecondaryColumnDefinitions()
            .Where(definition => visible.Contains(definition.Key)).Select(definition => definition.Column).ToArray();
        if (SecondaryDetailColumns.Columns.SequenceEqual(desired)) return;
        SecondaryDetailColumns.Columns.Clear();
        foreach (GridViewColumn column in desired) SecondaryDetailColumns.Columns.Add(column);
    }

    private void SetCompactColumns(bool enabled)
    {
        configuringDetailColumns = true;
        try
        {
            if (enabled)
            {
                fullColumnWidths.Clear();
                foreach (var (_, _, column) in DetailColumnDefinitions()) fullColumnWidths[column] = column.Width;
                DetailColumns.Columns.Clear();
                DetailColumns.Columns.Add(NameColumn);
                DetailColumns.Columns.Add(OriginalColumn);
                DetailColumns.Columns.Add(ModifiedColumn);
                compactColumns = true;
            }
            else
            {
                compactColumns = false;
                foreach (var (column, width) in fullColumnWidths) column.Width = width;
                fullColumnWidths.Clear();
            }
        }
        finally { configuringDetailColumns = false; }
        if (enabled) FitCompactColumns();
        else ConfigureDetailColumns(Current?.IsArchive == true);
    }

    private void FitCompactColumns()
    {
        if (!compactColumns) return;
        configuringDetailColumns = true;
        try
        {
            NameColumn.Width = Math.Max(225, ActualWidth - 270);
            OriginalColumn.Width = 90;
            ModifiedColumn.Width = 140;
        }
        finally { configuringDetailColumns = false; }
        UpdateDetailsHorizontalScroll();
    }

    private void DetailsHeaderContextMenuOpening(object sender, ContextMenuEventArgs e)
    {
        if (compactColumns) { e.Handled = true; return; }
        if (sender is not GridViewColumnHeader header || header.Column == null) { e.Handled = true; return; }
        bool secondary = HeaderBelongsTo(header, SecondaryList);
        if (secondary) ActivatePane(true);
        PopulateHeaderMenu(header, secondary);
    }

    private static bool HeaderBelongsTo(DependencyObject header, ListView list)
    {
        for (DependencyObject? node = header; node != null; node = VisualTreeHelper.GetParent(node))
            if (node == list) return true;
        return false;
    }

    private void WindowHeaderRightClick(object sender, MouseButtonEventArgs e)
    {
        if (compactColumns) return;
        if (e.ChangedButton != MouseButton.Right) return;
        DependencyObject? node = e.OriginalSource as DependencyObject;
        GridViewColumnHeader? header = null;
        bool insideDetails = false, insideSecondary = false;
        while (node != null)
        {
            if (node is GridViewColumnHeader found) header = found;
            if (node == DetailsList) { insideDetails = true; break; }
            if (node == SecondaryList) { insideSecondary = true; break; }
            node = VisualTreeHelper.GetParent(node);
        }
        if ((!insideDetails && !insideSecondary) || header?.Column == null) return;
        ActivatePane(insideSecondary);
        PopulateHeaderMenu(header, insideSecondary);
        header.ContextMenu!.PlacementTarget = header;
        header.ContextMenu.Placement = PlacementMode.MousePoint;
        header.ContextMenu.IsOpen = true;
        e.Handled = true;
    }

    private void PopulateHeaderMenu(GridViewColumnHeader header, bool secondary)
    {
        bool archive = (secondary ? secondaryTab?.Location : active?.Location)?.IsArchive == true;
        HashSet<string> visible = archive ? visibleArchiveColumns : visibleDiskColumns;
        ContextMenu menu = header.ContextMenu ?? new ContextMenu();
        menu.Items.Clear();
        foreach (var (id, label, _) in secondary ? SecondaryColumnDefinitions() : DetailColumnDefinitions())
        {
            if (!archive && (id is "packed" or "ratio" or "crc" or "method" or "encrypted")) continue;
            var option = new MenuItem { Header = label, IsCheckable = true, IsChecked = visible.Contains(id), IsEnabled = id != "name" };
            option.Click += (_, _) =>
            {
                if (option.IsChecked) visible.Add(id);
                else visible.Remove(id);
                ConfigureDetailColumns(active?.Location.IsArchive == true);
                ConfigureSecondaryDetailColumns(secondaryTab?.Location.IsArchive == true);
            };
            menu.Items.Add(option);
        }
        if (header.ContextMenu == null) header.ContextMenu = menu;
    }
}
