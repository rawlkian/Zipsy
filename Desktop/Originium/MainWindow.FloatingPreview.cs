using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace Originium;

public partial class MainWindow
{
    private Popup? hoverPopup;
    private Image? hoverImage;
    private Border? hoverSurface;
    private CancellationTokenSource? hoverRequest;
    private WorkspaceRow? hoveredRow;

    private void InitializeFloatingPreview()
    {
        hoverImage = new Image { Stretch = Stretch.Uniform };
        hoverSurface = new Border { CornerRadius = new CornerRadius(7), BorderThickness = new Thickness(1),
            Padding = new Thickness(4), Child = hoverImage };
        hoverSurface.SetResourceReference(Border.BackgroundProperty, "Raised");
        hoverSurface.SetResourceReference(Border.BorderBrushProperty, "Line");
        hoverPopup = new Popup { Child = hoverSurface, AllowsTransparency = true, StaysOpen = true,
            Placement = PlacementMode.Right, HorizontalOffset = 7, Focusable = false };
        foreach (ListBox list in new ListBox[] { DetailsList, GridList, SecondaryList, SecondaryGridList })
        {
            list.AddHandler(UIElement.PreviewMouseMoveEvent, new MouseEventHandler(FileHoverMove), true);
            list.MouseLeave += (_, _) => HideHoverPreview();
            list.AddHandler(ScrollViewer.ScrollChangedEvent, new ScrollChangedEventHandler((_, _) => HideHoverPreview()), true);
        }
    }

    private void FileHoverMove(object sender, MouseEventArgs e)
    {
        if (busy || sender is not ListBox list || e.OriginalSource is not DependencyObject source) return;
        if (ItemsControl.ContainerFromElement(list, source) is not ListBoxItem { DataContext: WorkspaceRow row } item ||
            row.IsFolder || !ImageExtensions.Contains(row.Extension))
        {
            HideHoverPreview();
            return;
        }
        if (ReferenceEquals(hoveredRow, row)) return;
        HideHoverPreview();
        hoveredRow = row;
        var request = CancellationTokenSource.CreateLinkedTokenSource(lifetime.Token);
        hoverRequest = request;
        _ = ShowHoverPreviewAsync(row, item, Current, request);
    }

    private void HideHoverPreview()
    {
        hoveredRow = null;
        hoverRequest?.Cancel();
        hoverRequest = null;
        if (hoverPopup != null) hoverPopup.IsOpen = false;
    }

    private async Task ShowHoverPreviewAsync(WorkspaceRow row, ListBoxItem item, Location? location, CancellationTokenSource request)
    {
        try
        {
            await Task.Delay(550, request.Token);
            if (location == null || !ReferenceEquals(hoveredRow, row) || hoverPopup == null ||
                hoverSurface == null || hoverImage == null) return;
            long maximum = 16 * 1024 * 1024;
            if (row.Size > maximum || location.IsArchive && row.Encrypted && Password(location.Path) == null) return;
            byte[] data = location.IsArchive
                ? await engine.PreviewAsync(location.Path, row.Path, Password(location.Path), request.Token)
                : await File.ReadAllBytesAsync(row.Path, request.Token);
            request.Token.ThrowIfCancellationRequested();
            using var input = new MemoryStream(data);
            var bitmap = new BitmapImage();
            bitmap.BeginInit();
            bitmap.CacheOption = BitmapCacheOption.OnLoad;
            bitmap.DecodePixelWidth = 550;
            bitmap.StreamSource = input;
            bitmap.EndInit();
            bitmap.Freeze();
            if (!ReferenceEquals(hoveredRow, row) || request.IsCancellationRequested) return;
            double scale = Math.Min(1, Math.Min(320.0 / bitmap.PixelWidth, 240.0 / bitmap.PixelHeight));
            hoverImage.Width = Math.Max(1, bitmap.PixelWidth * scale);
            hoverImage.Height = Math.Max(1, bitmap.PixelHeight * scale);
            hoverImage.Source = bitmap;
            hoverPopup.PlacementTarget = item;
            hoverPopup.IsOpen = true;
        }
        catch (OperationCanceledException) { }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or NotSupportedException or ArgumentException or FileFormatException) { }
        finally
        {
            if (hoverRequest == request) hoverRequest = null;
            request.Dispose();
        }
    }

    private async void SpacePreview()
    {
        if (busy || Current is not { } location || PreviewSelection is not { IsFolder: false } row) return;
        HideHoverPreview();
        try
        {
            if (ImageExtensions.Contains(row.Extension))
            {
                WorkspaceRow[] images = CurrentList.Items.OfType<WorkspaceRow>()
                    .Where(item => !item.IsFolder && ImageExtensions.Contains(item.Extension)).ToArray();
                var viewer = new ImagePreviewWindow(images, row, async (item, token) =>
                {
                    long maximum = location.IsArchive ? 16 * 1024 * 1024 : 32 * 1024 * 1024;
                    if (item.Size > maximum) throw new IOException($"文件超过预览大小限制（{maximum / 1024 / 1024} MB）。");
                    return location.IsArchive
                        ? await WithPasswordAsync(location.Path,
                            password => engine.PreviewAsync(location.Path, item.Path, password, token))
                        : await File.ReadAllBytesAsync(item.Path, token);
                }) { Owner = this };
                viewer.ShowDialog();
                return;
            }
            if (!location.IsArchive)
            {
                new FileBoxPreviewWindow(row.Path) { Owner = this }.ShowDialog();
                return;
            }
            if (row.Size is > 16 * 1024 * 1024)
            {
                MessageBox.Show(this, "文件超过速览预览大小限制（16 MB）。", Title);
                return;
            }
            using var staging = new TemporaryDirectory("originium-space-preview-");
            byte[] data = await WithPasswordAsync(location.Path,
                password => engine.PreviewAsync(location.Path, row.Path, password, lifetime.Token));
            string path = Path.Combine(staging.Path, Path.GetFileName(row.Path));
            await File.WriteAllBytesAsync(path, data, lifetime.Token);
            new FileBoxPreviewWindow(path) { Owner = this }.ShowDialog();
        }
        catch (OperationCanceledException) { }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArchiveException)
        {
            MessageBox.Show(this, ex.Message, Title, MessageBoxButton.OK, MessageBoxImage.Warning);
        }
    }
}
