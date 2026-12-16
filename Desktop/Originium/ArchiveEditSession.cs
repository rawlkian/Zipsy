using System.IO;
using System.Security.Cryptography;

namespace Originium;

internal sealed class ArchiveEditSession : IDisposable
{
    private readonly string directory;
    private readonly byte[] originalDigest;
    internal string Original { get; }
    internal string Working { get; }

    private ArchiveEditSession(string original, string directory, byte[] originalDigest)
    {
        Original = original;
        this.directory = directory;
        Working = Path.Combine(directory, Path.GetFileName(original));
        this.originalDigest = originalDigest;
    }

    internal static async Task<ArchiveEditSession> StartAsync(string original, CancellationToken token)
    {
        await using var source = OpenArchive(original, FileShare.Read);
        byte[] digest = await SHA256.HashDataAsync(source, token);
        string directory = AppPreferencesStore.CreateTempDirectory("originium-working-").FullName;
        var session = new ArchiveEditSession(original, directory, digest);
        try
        {
            File.Copy(original, session.Working);
            token.ThrowIfCancellationRequested();
            return session;
        }
        catch { session.Dispose(); throw; }
    }

    internal async Task<bool> IsChangedAsync(CancellationToken token)
    {
        await using var working = OpenArchive(Working, FileShare.Read);
        byte[] digest = await SHA256.HashDataAsync(working, token);
        return !originalDigest.SequenceEqual(digest);
    }

    internal async Task<ArchiveUndo?> SaveAsync(CancellationToken token)
    {
        await using var working = OpenArchive(Working, FileShare.Read);
        byte[] digest = await SHA256.HashDataAsync(working, token);
        if (originalDigest.SequenceEqual(digest)) return null;
        await using var original = OpenArchive(Original, FileShare.Read | FileShare.Delete);
        byte[] currentDigest = await SHA256.HashDataAsync(original, token);
        if (!originalDigest.SequenceEqual(currentDigest))
            throw new IOException("原压缩包已经更改，工作副本仍然保留。");
        string staging = Path.Combine(Path.GetDirectoryName(Original)!, $".originium-save-{Guid.NewGuid():N}");
        string backup = Path.Combine(Path.GetDirectoryName(Original)!, $".originium-undo-{Guid.NewGuid():N}");
        try
        {
            File.Copy(Working, staging);
            token.ThrowIfCancellationRequested();
            File.Replace(staging, Original, backup);
            return new ArchiveUndo(Original, backup, digest);
        }
        finally { RemoveFile(staging); }
    }

    internal static FileStream OpenArchive(string path, FileShare share)
    {
        if ((File.GetAttributes(path) & (FileAttributes.ReadOnly | FileAttributes.ReparsePoint)) != 0)
            throw new IOException("压缩包为只读文件或重解析点，无法安全替换。");
        return new FileStream(path, FileMode.Open, FileAccess.Read, share, 131072, FileOptions.Asynchronous | FileOptions.SequentialScan);
    }

    internal static void RemoveFile(string path)
    {
        try { File.Delete(path); } catch (IOException) { } catch (UnauthorizedAccessException) { }
    }

    public void Dispose()
    {
        try { Directory.Delete(directory, recursive: true); } catch (IOException) { } catch (UnauthorizedAccessException) { }
    }
}

internal sealed class ArchiveUndo(string path, string backup, byte[] editedDigest) : IDisposable
{
    internal async Task RestoreAsync(CancellationToken token)
    {
        await using var archive = ArchiveEditSession.OpenArchive(path, FileShare.Read | FileShare.Delete);
        byte[] currentDigest = await SHA256.HashDataAsync(archive, token);
        if (!editedDigest.SequenceEqual(currentDigest))
            throw new IOException("压缩包在编辑后发生了更改，无法撤销。");
        token.ThrowIfCancellationRequested();
        File.Replace(backup, path, null);
    }

    public void Dispose() => ArchiveEditSession.RemoveFile(backup);
}

internal sealed class PendingArchiveUndo(string path, string backup, byte[] before) : IDisposable
{
    private bool transferred;

    internal static async Task<PendingArchiveUndo?> CaptureAsync(string path, CancellationToken token)
    {
        const int maxUndoSize = 128 * 1024 * 1024;
        string backup = Path.Combine(Path.GetDirectoryName(path)!, $".originium-undo-{Guid.NewGuid():N}");
        bool kept = false;
        try
        {
            await using var source = ArchiveEditSession.OpenArchive(path, FileShare.Read);
            if (source.Length > maxUndoSize) return null;
            byte[] digest = await SHA256.HashDataAsync(source, token);
            File.Copy(path, backup);
            token.ThrowIfCancellationRequested();
            kept = true;
            return new(path, backup, digest);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return null; }
        finally { if (!kept) ArchiveEditSession.RemoveFile(backup); }
    }

    internal async Task<ArchiveUndo?> CompleteAsync(CancellationToken token)
    {
        try
        {
            await using var edited = ArchiveEditSession.OpenArchive(path, FileShare.Read);
            byte[] digest = await SHA256.HashDataAsync(edited, token);
            if (before.SequenceEqual(digest)) return null;
            transferred = true;
            return new(path, backup, digest);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return null; }
    }

    public void Dispose()
    {
        if (!transferred) ArchiveEditSession.RemoveFile(backup);
    }
}
