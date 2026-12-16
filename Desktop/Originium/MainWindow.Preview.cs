using System.IO;
using System.Text;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media.Imaging;

namespace Originium;

public partial class MainWindow
{
    private async Task ShowPreviewAsync(WorkspaceRow? row)
    {
        previewRequest?.Cancel();
        previewRow = row is { IsFolder: false } ? row : null;
        CancellationTokenSource request = CancellationTokenSource.CreateLinkedTokenSource(lifetime.Token);
        previewRequest = request;
        Location? location = Current;
        try
        {
            PreviewImage.Source = null;
            PreviewImage.Visibility = Visibility.Collapsed;
            PreviewText.Visibility = Visibility.Collapsed;
            PreviewText.Clear();
            PreviewMarkdown.Visibility = Visibility.Collapsed;
            PreviewMarkdown.Document = null;
            PreviewMessage.Visibility = Visibility.Visible;
            PreviewMessage.Text = row == null ? "选择文件或文件夹查看详细信息" : row.IsFolder ? "文件夹没有可预览内容" : "此文件类型暂不能预览";
            PreviewName.Text = row?.Name ?? (location?.Folder.Length > 0 ? location.Folder.Split('/')[^1] : location?.Caption ?? "");
            PreviewType.Text = row?.TypeLabel ?? (location?.IsArchive == true ? location.Folder.Length > 0 ? "归档目录" : "压缩包" : location == null ? "" : "文件夹");
            PreviewSection.Visibility = row != null && OfficePreview.Supports(row.Extension)
                ? Visibility.Collapsed : Visibility.Visible;
            PreviewFileIcon.Source = row == null ? null : FileBoxNative.FileIcon(row.Path, row.IsFolder);
            PreviewFileIcon.Visibility = PreviewFileIcon.Source == null ? Visibility.Collapsed : Visibility.Visible;
            InspectorActions.Visibility = previewRow != null && location?.IsArchive == true ? Visibility.Visible : Visibility.Collapsed;
            SetMetadata(row, location);
            if (previewRow == null || location == null || !inspector || quickView) return;
            row = previewRow;
            bool text = TextExtensions.Contains(row.Extension);
            bool image = ImageExtensions.Contains(row.Extension);
            bool pdf = row.Extension == "pdf";
            if (!text && !image && !pdf) { PreviewMessage.Text = "此文件类型暂不能预览"; return; }
            long maximum = text ? 512 * 1024 : 16 * 1024 * 1024;
            if (row.Size > maximum) { PreviewMessage.Text = "文件较大，请先解压后打开"; return; }
            if (location.IsArchive && row.Encrypted && Password(location.Path) == null)
            { PreviewMessage.Text = "加密文件，请先输入归档密码后解压"; return; }
            PreviewMessage.Text = "正在读取…";
            await Task.Delay(100, request.Token);
            byte[] data;
            if (location.IsArchive) data = await engine.PreviewAsync(location.Path, row.Path, Password(location.Path), request.Token);
            else
            {
                await using FileStream stream = File.OpenRead(row.Path);
                if (stream.Length > maximum) { PreviewMessage.Text = "文件较大，请在外部程序中打开"; return; }
                data = new byte[(int)stream.Length];
                int bytesRead = await stream.ReadAtLeastAsync(data, data.Length, false, request.Token);
                if (bytesRead != data.Length) Array.Resize(ref data, bytesRead);
            }
            request.Token.ThrowIfCancellationRequested();
            if (pdf)
            {
                BitmapImage? firstPage = await PdfPreview.FirstPageAsync(data, request.Token);
                request.Token.ThrowIfCancellationRequested();
                if (firstPage == null) { PreviewMessage.Text = "PDF 没有可预览页面"; return; }
                PreviewImage.Source = firstPage;
                PreviewImage.Visibility = Visibility.Visible;
            }
            else if (text)
            {
                using var input = new MemoryStream(data);
                using var reader = new StreamReader(input, Encoding.UTF8, detectEncodingFromByteOrderMarks: true);
                var buffer = new char[Math.Min(16000, data.Length + 1)];
                int length = await reader.ReadBlockAsync(buffer.AsMemory(), request.Token);
                string content = new string(buffer, 0, length) + (length == buffer.Length && data.Length > length ? "\n…" : "");
                if (row.Extension is "md" or "markdown")
                {
                    PreviewMarkdown.Document = MarkdownRenderer.Render(content);
                    PreviewMarkdown.Visibility = Visibility.Visible;
                }
                else
                {
                    PreviewText.Text = content;
                    PreviewText.Visibility = Visibility.Visible;
                }
            }
            else
            {
                using var input = new MemoryStream(data);
                var bitmap = new BitmapImage();
                bitmap.BeginInit();
                bitmap.CacheOption = BitmapCacheOption.OnLoad;
                bitmap.DecodePixelWidth = 950;
                bitmap.StreamSource = input;
                bitmap.EndInit();
                bitmap.Freeze();
                PreviewImage.Source = bitmap;
                PreviewImage.Visibility = Visibility.Visible;
            }
            PreviewMessage.Visibility = Visibility.Collapsed;
        }
        catch (OperationCanceledException) { }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or NotSupportedException or ArgumentException or FileFormatException or System.Runtime.InteropServices.COMException)
        {
            if (!request.IsCancellationRequested) PreviewMessage.Text = "无法预览此文件";
        }
        finally
        {
            if (previewRequest == request) previewRequest = null;
            request.Dispose();
        }
    }

    private void SetMetadata(WorkspaceRow? row, Location? location)
    {
        MetadataCard.Visibility = row == null && location == null ? Visibility.Collapsed : Visibility.Visible;
        Metadata.Children.Clear();
        Metadata.RowDefinitions.Clear();
        Metadata.ColumnDefinitions.Clear();
        if (row == null && location == null) return;
        Metadata.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        Metadata.ColumnDefinitions.Add(new ColumnDefinition());
        var values = new List<(string Caption, string Value)>();
        if (row == null && location != null)
        {
            values.Add(("类型", location.IsArchive ? location.Folder.Length > 0 ? "归档目录" : "压缩包" : "文件夹"));
            values.Add(("位置", location.Address));
            values.Add(("项目数", rows.Count.ToString()));
        }
        else if (row != null)
        {
            values.Add(("类型", row.TypeLabel));
            values.Add((location?.IsArchive == true ? "归档内路径" : "位置", row.Path));
            values.Add(("原始大小", row.SizeLabel));
            if (location?.IsArchive == true && !row.IsFolder)
            {
                values.Add(("压缩后", row.PackedLabel));
                values.Add(("压缩率", row.RatioLabel));
                values.Add(("压缩算法", row.MethodLabel));
                values.Add(("CRC32", row.CrcLabel));
                values.Add(("加密", row.EncryptedLabel));
            }
            values.Add(("修改日期", row.ModifiedLabel.Length > 0 ? row.ModifiedLabel : "–"));
            values.Add(("创建日期", row.CreatedLabel));
            values.Add(("属性", row.AttributesLabel));
        }
        foreach ((string caption, string value) in values)
        {
            int index = Metadata.RowDefinitions.Count;
            Metadata.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            var label = new TextBlock { Text = caption, Margin = new Thickness(0, 4, 8, 4), FontSize = 11, FontWeight = FontWeights.Medium };
            label.SetResourceReference(ForegroundProperty, "Muted");
            var detail = new TextBlock { Text = value, TextAlignment = TextAlignment.Right, TextTrimming = TextTrimming.CharacterEllipsis,
                Margin = new Thickness(0, 4, 0, 4), FontSize = 11, ToolTip = value };
            Grid.SetRow(label, index);
            Grid.SetRow(detail, index);
            Grid.SetColumn(detail, 1);
            Metadata.Children.Add(label);
            Metadata.Children.Add(detail);
        }
    }

}
