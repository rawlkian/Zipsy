using System.IO;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Input;
using System.Windows.Media.Imaging;
using Windows.Data.Pdf;
using Windows.Storage;
using Windows.Storage.Streams;

namespace Originium;

public partial class FileBoxPreviewWindow : Window
{
    private readonly CancellationTokenSource lifetime = new();
    private PdfDocument? pdf;
    private uint page;
    private bool rendering;

    internal FileBoxPreviewWindow(string path)
    {
        InitializeComponent();
        DialogChrome.Apply(this);
        Title = Path.GetFileName(path);
        Loaded += async (_, _) => await ReadAsync(path);
        Closed += (_, _) => { lifetime.Cancel(); lifetime.Dispose(); };
    }

    private async Task ReadAsync(string path)
    {
        CancellationToken token = lifetime.Token;
        try
        {
            var file = new FileInfo(path);
            if (!file.Exists) { PreviewStatus.Text = "原文件可能已移动或删除。"; return; }
            string extension = file.Extension.TrimStart('.').ToLowerInvariant();
            if (file.Length > 32 * 1024 * 1024)
            {
                PreviewStatus.Text = "文件较大，请在默认应用中打开。";
                return;
            }
            if (extension == "pdf")
            {
                StorageFile document = await StorageFile.GetFileFromPathAsync(path).AsTask(token);
                pdf = await PdfDocument.LoadFromFileAsync(document).AsTask(token);
                if (pdf.PageCount > 0)
                {
                    PageControls.Visibility = pdf.PageCount > 1 ? Visibility.Visible : Visibility.Collapsed;
                    await RenderPageAsync(0);
                }
                else PreviewStatus.Text = "这个 PDF 没有可预览的页面。";
                return;
            }
            if (MainWindow.ImageExtensions.Contains(extension))
            {
                await using FileStream stream = File.OpenRead(path);
                PreviewImage.Source = DecodeImage(stream);
                PreviewStatus.Visibility = Visibility.Collapsed;
                return;
            }
            if (extension is "md" or "markdown")
            {
                string content = await Task.Run(() => ReadText(path, extension), token);
                token.ThrowIfCancellationRequested();
                PreviewMarkdown.Document = MarkdownRenderer.Render(content);
                PreviewMarkdown.Visibility = Visibility.Visible;
                PreviewStatus.Visibility = Visibility.Collapsed;
                return;
            }
            if (MainWindow.TextExtensions.Contains(extension) || OfficePreview.Supports(extension))
            {
                string content = await Task.Run(() => ReadText(path, extension), token);
                token.ThrowIfCancellationRequested();
                PreviewText.Text = content;
                PreviewText.Visibility = Visibility.Visible;
                PreviewStatus.Visibility = Visibility.Collapsed;
                return;
            }
            PreviewStatus.Text = "此文件类型需要使用默认应用打开。";
        }
        catch (OperationCanceledException) { }
        catch (Exception ex) when (IsPreviewError(ex))
        {
            PreviewStatus.Text = "无法预览此文件。";
        }
    }

    private static string ReadText(string path, string extension)
    {
        if (OfficePreview.Supports(extension)) return OfficePreview.Read(path, extension);
        using var reader = new StreamReader(path, detectEncodingFromByteOrderMarks: true);
        var chars = new char[48_000];
        int count = reader.ReadBlock(chars);
        return new string(chars, 0, count) + (reader.Peek() < 0 ? "" : "\n…");
    }

    private async Task RenderPageAsync(uint index)
    {
        if (pdf == null || index >= pdf.PageCount || rendering) return;
        rendering = true;
        PreviousPage.IsEnabled = NextPage.IsEnabled = false;
        CancellationToken token = lifetime.Token;
        try
        {
            using PdfPage source = pdf.GetPage(index);
            using var buffer = new InMemoryRandomAccessStream();
            await source.RenderToStreamAsync(buffer, new PdfPageRenderOptions { DestinationWidth = 1100 }).AsTask(token);
            buffer.Seek(0);
            using Stream stream = buffer.AsStreamForRead();
            PreviewImage.Source = DecodeImage(stream);
            PreviewStatus.Visibility = Visibility.Collapsed;
            page = index;
            PageLabel.Text = $"{page + 1} / {pdf.PageCount}";
        }
        catch (OperationCanceledException) { }
        catch (Exception ex) when (IsPreviewError(ex))
        {
            PreviewImage.Source = null;
            PreviewStatus.Text = "无法预览此页。";
            PreviewStatus.Visibility = Visibility.Visible;
            page = index;
        }
        finally
        {
            rendering = false;
            PreviousPage.IsEnabled = page > 0;
            NextPage.IsEnabled = page + 1 < pdf.PageCount;
        }
    }

    private static BitmapImage DecodeImage(Stream stream)
    {
        var image = new BitmapImage();
        image.BeginInit();
        image.StreamSource = stream;
        image.DecodePixelWidth = 1100;
        image.CacheOption = BitmapCacheOption.OnLoad;
        image.EndInit();
        image.Freeze();
        return image;
    }

    private static bool IsPreviewError(Exception ex) =>
        ex is IOException or UnauthorizedAccessException or NotSupportedException or ArgumentException or COMException
            or FileFormatException or InvalidDataException or System.Xml.XmlException;

    private async void PreviousClick(object sender, RoutedEventArgs e) { if (page > 0) await RenderPageAsync(page - 1); }
    private async void NextClick(object sender, RoutedEventArgs e) => await RenderPageAsync(page + 1);

    private async void HandlePreviewKey(object sender, KeyEventArgs e)
    {
        if (e.Key is Key.Escape or Key.Space)
        {
            e.Handled = true;
            if (!e.IsRepeat) Close();
        }
        else if (pdf != null && e.Key is Key.Left or Key.Right or Key.PageUp or Key.PageDown)
        {
            e.Handled = true;
            if (e.Key is Key.Right or Key.PageDown) await RenderPageAsync(page + 1);
            else if (page > 0) await RenderPageAsync(page - 1);
        }
    }
}
