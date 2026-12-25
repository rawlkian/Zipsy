using System.IO;
using System.ComponentModel;
using System.Windows;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

namespace Zipsy;

internal sealed record Location(string Path, string Folder = "", bool IsArchive = false)
{
    internal string Caption => IsArchive ? System.IO.Path.GetFileName(Path) :
        System.IO.Path.GetFileName(Path.TrimEnd('\\', '/')) is { Length: > 0 } name ? name : Path;
    internal string Address => IsArchive && Folder.Length > 0 ? Path + "\\" + Folder.Replace('/', '\\') : Path;
}

internal sealed class WorkspaceTab(Location initial)
{
    private readonly List<Location> history = [initial];
    private int position;
    internal Location Location => history[position];
    internal IEnumerable<string> ArchivePaths => history.Where(item => item.IsArchive).Select(item => item.Path);
    internal bool CanBack => position > 0;
    internal bool CanForward => position < history.Count - 1;
    internal void Append(Location location)
    {
        if (Location == location) return;
        history.RemoveRange(position + 1, history.Count - position - 1);
        history.Add(location);
        position++;
    }
    internal Location? Back() => CanBack ? history[position - 1] : null;
    internal Location? Forward() => CanForward ? history[position + 1] : null;
    internal void CommitHistory(int step) => position += step;

    internal void RewriteArchive(string current, string replacement)
    {
        for (int i = 0; i < history.Count; i++)
            if (history[i].IsArchive && string.Equals(history[i].Path, current, StringComparison.OrdinalIgnoreCase))
                history[i] = new(replacement, "", true);
    }
}

public sealed record WorkspaceRow(string Name, string Path, bool IsFolder, long? Size, long? PackedSize,
    string Modified, string Crc, string Method, bool Encrypted) : INotifyPropertyChanged
{
    private static readonly SemaphoreSlim IconLoadGate = new(3);
    private BitmapSource? fileTypeImage;
    private BitmapSource? thumbnailImage;
    private int thumbnailRequested;
    internal Func<CancellationToken, Task<byte[]>>? ThumbnailReader { get; set; }
    public BitmapSource? ThumbnailImage
    {
        get
        {
            if (ThumbnailReader != null && Interlocked.Exchange(ref thumbnailRequested, 1) == 0)
                _ = LoadThumbnailAsync();
            return thumbnailImage;
        }
    }

    private async Task LoadThumbnailAsync()
    {
        try
        {
            byte[] data = await ThumbnailReader!(CancellationToken.None);
            BitmapSource? image = await Task.Run(() =>
            {
                using var stream = new MemoryStream(data);
                var bitmap = new BitmapImage();
                bitmap.BeginInit();
                bitmap.CacheOption = BitmapCacheOption.OnLoad;
                bitmap.DecodePixelWidth = 240;
                bitmap.StreamSource = stream;
                bitmap.EndInit();
                bitmap.Freeze();
                return (BitmapSource)bitmap;
            });
            await Application.Current.Dispatcher.InvokeAsync(() =>
            {
                thumbnailImage = image;
                PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(ThumbnailImage)));
            });
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or NotSupportedException or FileFormatException or ArchiveException) { }
    }
    private int iconRequested;
    public event PropertyChangedEventHandler? PropertyChanged;
    public string Created { get; init; } = "";
    public string Attributes { get; init; } = "";
    public string Icon => IsFolder ? "Folder" : "Document";
    public BitmapSource? FileTypeImage
    {
        get
        {
            if (Interlocked.Exchange(ref iconRequested, 1) == 0)
            {
                fileTypeImage = FileBoxNative.TypeIcon("", IsFolder);
                Dispatcher? dispatcher = Application.Current?.Dispatcher;
                if (dispatcher != null) _ = LoadIconAsync(dispatcher);
            }
            return fileTypeImage;
        }
    }

    private async Task LoadIconAsync(Dispatcher dispatcher)
    {
        await IconLoadGate.WaitAsync();
        try
        {
            BitmapSource? icon = await Task.Run(() => FileBoxNative.FileIcon(Path, IsFolder));
            if (icon == null || dispatcher.HasShutdownStarted) return;
            await dispatcher.InvokeAsync(() =>
            {
                fileTypeImage = icon;
                PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(FileTypeImage)));
            }, DispatcherPriority.Background);
        }
        catch (TaskCanceledException) { }
        catch (InvalidOperationException) when (dispatcher.HasShutdownStarted) { }
        finally { IconLoadGate.Release(); }
    }
    public string TypeLabel => IsFolder ? "文件夹" : Extension.Length == 0 ? "文件" : Extension.ToUpperInvariant() + " 文件";
    public string CreatedLabel => Created.Length >= 16 ? Created[..16] : Created.Length > 0 ? Created : "–";
    public string AttributesLabel => Attributes.Length > 0 ? Attributes : "–";
    public string MethodLabel => Method.Length > 0 ? Method : "–";
    public string EncryptedLabel => IsFolder ? "–" : Encrypted ? "是" : "否";
    public string SizeLabel => Size.HasValue ? ByteSize(Size.Value) : "–";
    public string PackedLabel => PackedSize.HasValue ? ByteSize(PackedSize.Value) : "–";
    public double? Ratio => Size > 0 && PackedSize.HasValue ? 100.0 * PackedSize.Value / Size.Value : null;
    public double Rail => Math.Clamp(Ratio ?? 0, 0, 100);
    public string RatioLabel => Ratio is { } ratio ? $"{ratio:0}%" : "–";
    public string CrcLabel => Crc.Length > 0 && !IsFolder ? Crc : "–";
    public string ModifiedLabel => Modified.Length >= 16 ? Modified[..16] : Modified;
    public string Extension => System.IO.Path.GetExtension(Name).TrimStart('.').ToLowerInvariant();
    public static string ByteSize(long bytes)
    {
        string[] units = ["B", "KB", "MB", "GB", "TB", "PB"];
        double size = bytes;
        int unit = 0;
        while (size >= 1024 && unit < units.Length - 1) { size /= 1024; unit++; }
        return $"{size.ToString(unit == 0 || size >= 100 ? "0" : "0.#")} {units[unit]}";
    }
}
