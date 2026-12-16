using System.IO;
using System.Windows;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

namespace Originium;

public partial class ImagePreviewWindow : Window
{
    private readonly IReadOnlyList<WorkspaceRow> images;
    private readonly Func<WorkspaceRow, CancellationToken, Task<byte[]>> readImage;
    private readonly CancellationTokenSource lifetime = new();
    private CancellationTokenSource? pending;
    private BitmapImage? bitmap;
    private int index;
    private double zoom = 1;
    private bool isPanning;
    private Point panStart;
    private double panHorizontalOffset;
    private double panVerticalOffset;

    internal int CurrentIndex => index;
    internal double ZoomFactor => zoom;

    internal ImagePreviewWindow(IReadOnlyList<WorkspaceRow> images, WorkspaceRow selected,
        Func<WorkspaceRow, CancellationToken, Task<byte[]>> readImage)
    {
        InitializeComponent();
        DialogChrome.Apply(this);
        this.images = images;
        this.readImage = readImage;
        index = Math.Max(0, images.ToList().FindIndex(item => ReferenceEquals(item, selected) ||
            string.Equals(item.Path, selected.Path, StringComparison.OrdinalIgnoreCase)));
        Loaded += async (_, _) => await ShowCurrentAsync();
        Closed += (_, _) => { pending?.Cancel(); lifetime.Cancel(); lifetime.Dispose(); };
    }

    private async Task ShowCurrentAsync()
    {
        pending?.Cancel();
        var request = CancellationTokenSource.CreateLinkedTokenSource(lifetime.Token);
        pending = request;
        WorkspaceRow row = images[index];
        EndPanning();
        Title = row.Name + " · 图片预览";
        PositionLabel.Text = $"{index + 1} / {images.Count}";
        PreviousButton.IsEnabled = index > 0;
        NextButton.IsEnabled = index + 1 < images.Count;
        PreviewStatus.Text = "正在读取图片…";
        PreviewStatus.Visibility = Visibility.Visible;
        PreviewImage.Source = null;
        bitmap = null;
        zoom = 1;
        ZoomLabel.Text = "100%";
        try
        {
            byte[] data = await readImage(row, request.Token);
            request.Token.ThrowIfCancellationRequested();
            using var input = new MemoryStream(data);
            var loaded = new BitmapImage();
            loaded.BeginInit();
            loaded.CacheOption = BitmapCacheOption.OnLoad;
            loaded.DecodePixelWidth = 3200;
            loaded.StreamSource = input;
            loaded.EndInit();
            loaded.Freeze();
            if (pending != request) return;
            bitmap = loaded;
            PreviewImage.Source = loaded;
            PreviewStatus.Visibility = Visibility.Collapsed;
            _ = Dispatcher.BeginInvoke(RefreshImageSize, DispatcherPriority.Loaded);
        }
        catch (OperationCanceledException) { }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or NotSupportedException or ArgumentException or FileFormatException or ArchiveException)
        {
            if (pending == request) PreviewStatus.Text = "无法预览图片：" + ex.Message;
        }
        finally
        {
            if (pending == request) pending = null;
            request.Dispose();
        }
    }

    private void RefreshImageSize()
    {
        ImageHost.MinWidth = ImageScroll.ViewportWidth;
        ImageHost.MinHeight = ImageScroll.ViewportHeight;
        if (bitmap == null) return;
        double availableWidth = Math.Max(1, ImageScroll.ViewportWidth - 16);
        double availableHeight = Math.Max(1, ImageScroll.ViewportHeight - 16);
        double fit = Math.Min(1, Math.Min(availableWidth / bitmap.PixelWidth, availableHeight / bitmap.PixelHeight));
        PreviewImage.Width = bitmap.PixelWidth * fit * zoom;
        PreviewImage.Height = bitmap.PixelHeight * fit * zoom;
        ZoomLabel.Text = $"{zoom * 100:0}%";
        _ = Dispatcher.BeginInvoke(() =>
            PreviewImage.Cursor = ImageScroll.ScrollableWidth > 0 || ImageScroll.ScrollableHeight > 0
                ? Cursors.Hand : Cursors.Arrow, DispatcherPriority.Loaded);
    }

    private void ChangeZoom(double factor)
    {
        if (bitmap == null) return;
        zoom = Math.Clamp(zoom * factor, .2, 8);
        RefreshImageSize();
    }

    private async Task MoveAsync(int offset)
    {
        int next = index + offset;
        if (next < 0 || next >= images.Count) return;
        index = next;
        await ShowCurrentAsync();
    }

    private async void PreviewWheel(object sender, MouseWheelEventArgs e)
    {
        e.Handled = true;
        if (Keyboard.Modifiers.HasFlag(ModifierKeys.Control)) ChangeZoom(e.Delta > 0 ? 1.2 : 1 / 1.2);
        else await MoveAsync(e.Delta > 0 ? -1 : 1);
    }

    private async void PreviewKey(object sender, KeyEventArgs e)
    {
        if (e.Key is Key.Escape or Key.Space)
        {
            e.Handled = true;
            if (!e.IsRepeat) Close();
            return;
        }
        if (Keyboard.Modifiers.HasFlag(ModifierKeys.Control))
        {
            if (e.Key is Key.OemMinus or Key.Subtract) ChangeZoom(1 / 1.2);
            else if (e.Key is Key.OemPlus or Key.Add) ChangeZoom(1.2);
            else if (e.Key is Key.D0 or Key.NumPad0) { zoom = 1; RefreshImageSize(); }
            else return;
            e.Handled = true;
            return;
        }
        if (e.Key is Key.Left or Key.Right)
        {
            e.Handled = true;
            await MoveAsync(e.Key == Key.Left ? -1 : 1);
        }
    }

    private async void PreviousClick(object sender, RoutedEventArgs e) => await MoveAsync(-1);
    private async void NextClick(object sender, RoutedEventArgs e) => await MoveAsync(1);
    private void ZoomOutClick(object sender, RoutedEventArgs e) => ChangeZoom(1 / 1.2);
    private void ZoomInClick(object sender, RoutedEventArgs e) => ChangeZoom(1.2);
    private void FitClick(object sender, RoutedEventArgs e) { zoom = 1; RefreshImageSize(); }
    private void ImageViewportChanged(object sender, SizeChangedEventArgs e) => RefreshImageSize();

    private void PreviewScroll(object sender, ScrollEventArgs e)
    {
        if (sender is not ScrollBar bar) return;
        if (bar.Orientation == System.Windows.Controls.Orientation.Vertical)
            ImageScroll.ScrollToVerticalOffset(e.NewValue);
        else ImageScroll.ScrollToHorizontalOffset(e.NewValue);
        e.Handled = true;
    }

    private void ImagePointerDown(object sender, MouseButtonEventArgs e)
    {
        if (bitmap == null || (ImageScroll.ScrollableWidth <= 0 && ImageScroll.ScrollableHeight <= 0)) return;
        panStart = e.GetPosition(ImageScroll);
        panHorizontalOffset = ImageScroll.HorizontalOffset;
        panVerticalOffset = ImageScroll.VerticalOffset;
        isPanning = PreviewImage.CaptureMouse();
        if (!isPanning) return;
        PreviewImage.Cursor = Cursors.SizeAll;
        e.Handled = true;
    }

    private void ImagePointerMove(object sender, MouseEventArgs e)
    {
        if (!isPanning) return;
        if (e.LeftButton != MouseButtonState.Pressed) { EndPanning(); return; }
        Point point = e.GetPosition(ImageScroll);
        ImageScroll.ScrollToHorizontalOffset(panHorizontalOffset + panStart.X - point.X);
        ImageScroll.ScrollToVerticalOffset(panVerticalOffset + panStart.Y - point.Y);
        e.Handled = true;
    }

    private void ImagePointerUp(object sender, MouseButtonEventArgs e)
    {
        if (!isPanning) return;
        EndPanning();
        e.Handled = true;
    }

    private void ImagePointerLostCapture(object sender, MouseEventArgs e) => EndPanning();

    private void EndPanning()
    {
        if (!isPanning) return;
        isPanning = false;
        if (PreviewImage.IsMouseCaptured) PreviewImage.ReleaseMouseCapture();
        PreviewImage.Cursor = ImageScroll.ScrollableWidth > 0 || ImageScroll.ScrollableHeight > 0
            ? Cursors.Hand : Cursors.Arrow;
    }
}
