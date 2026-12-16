using System.IO;
using System.Windows.Media.Imaging;
using Windows.Data.Pdf;
using Windows.Storage.Streams;

namespace Originium;

internal static class PdfPreview
{
    internal static async Task<BitmapImage?> FirstPageAsync(byte[] data, CancellationToken token, uint width = 900)
    {
        using var input = new InMemoryRandomAccessStream();
        using Stream writer = input.AsStreamForWrite();
        await writer.WriteAsync(data, token);
        await writer.FlushAsync(token);
        input.Seek(0);
        PdfDocument pdf = await PdfDocument.LoadFromStreamAsync(input).AsTask(token);
        if (pdf.PageCount == 0) return null;
        using PdfPage page = pdf.GetPage(0);
        using var output = new InMemoryRandomAccessStream();
        await page.RenderToStreamAsync(output, new PdfPageRenderOptions { DestinationWidth = width }).AsTask(token);
        output.Seek(0);
        using Stream reader = output.AsStreamForRead();
        var bitmap = new BitmapImage();
        bitmap.BeginInit();
        bitmap.CacheOption = BitmapCacheOption.OnLoad;
        bitmap.StreamSource = reader;
        bitmap.EndInit();
        bitmap.Freeze();
        return bitmap;
    }
}
