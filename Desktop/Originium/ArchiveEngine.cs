using Microsoft.Win32;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;

namespace Originium;

internal sealed record ArchiveEntry(string Path, bool IsFolder, long? Size, long? PackedSize, string Modified,
    string Crc, string Method, bool Encrypted, string Created, string Attributes);

internal sealed class ArchiveEngine
{
    private static readonly UTF8Encoding Utf8 = new(false);
    private static readonly string Executable = Path.Combine(AppContext.BaseDirectory, "Originium.CLI.exe");

    internal async Task<IReadOnlyList<ArchiveEntry>> ListAsync(string archive, string? password, CancellationToken token)
    {
        // A split ZIP is otherwise listed as an outer Split stream with one nested ZIP file.
        // Explicitly opening both layers exposes its actual entries.
        string[] type = archive.EndsWith(".zip.001", StringComparison.OrdinalIgnoreCase) ? ["-tzip.split"] : [];
        var result = await RunAsync(["l", "-slt", "-ba", .. type, .. Password(password), "--", archive], null, 64 * 1024 * 1024, token);
        return ParseEntries(Utf8.GetString(result));
    }

    internal async Task ExtractAsync(string archive, string folder, IReadOnlyList<string> entries,
        string? password, CancellationToken token, IProgress<int>? progress = null, Func<bool>? lowPriority = null)
    {
        // Validate a ZIP password before extraction creates an output file for an unreadable entry.
        if (archive.EndsWith(".zip", StringComparison.OrdinalIgnoreCase))
        {
            var archiveEntries = await ListAsync(archive, null, token);
            var encryptedEntry = archiveEntries.Where(item => item.Encrypted && !item.IsFolder &&
                (entries.Count == 0 || entries.Any(entry =>
                item.Path.Equals(entry, StringComparison.OrdinalIgnoreCase) ||
                item.Path.StartsWith(entry + "/", StringComparison.OrdinalIgnoreCase))))
                .MinBy(item => item.PackedSize ?? item.Size ?? long.MaxValue);
            if (encryptedEntry != null)
            {
                if (password == null) throw new ArchiveException(2, "", passwordPrompt: true);
                await TestAsync(archive, password, token, encryptedEntry.Path);
            }
        }

        using RegistryKey? options = Registry.CurrentUser.OpenSubKey(@"Software\Originium\Options");
        var arguments = new List<string> { "x", "-y", "-aou", "-o" + folder };
        if (options?.GetValue("WriteZoneIdExtract") is int zoneMode and >= 0 and <= 2)
            arguments.Add("-snz" + zoneMode.ToString(CultureInfo.InvariantCulture));
        arguments.AddRange(Password(password));
        await RunWithEntriesAsync(arguments, archive, entries, token, progress, lowPriority,
            capturePasswordPrompt: password == null);
    }

    internal Task TestAsync(string archive, string? password, CancellationToken token, string? entry = null) =>
        RunWithEntriesAsync(["t", .. Password(password)], archive, entry == null ? [] : [entry], token);

    internal Task DeleteAsync(string archive, IReadOnlyList<string> entries, string? password, CancellationToken token) =>
        RunWithEntriesAsync(["d", .. Password(password)], archive, entries, token);

    internal Task RenameAsync(string archive, string source, string destination, string? password, CancellationToken token)
    {
        string[] encoding = IsZipPath(archive) ? ["-mcu=on"] : [];
        return RunAsync(["rn", "-spd", "-bso0", "-bsp0", .. encoding, .. Password(password), "--", archive, source, destination],
            null, 1024 * 1024, token);
    }

    private static bool IsZipPath(string path) => Path.GetExtension(path).Equals(".zip", StringComparison.OrdinalIgnoreCase);

    internal async Task<string> HashAsync(IEnumerable<string> paths, string method, CancellationToken token)
    {
        string list = await CreateListAsync(paths, token);
        try
        {
            byte[] result = await RunAsync(["h", "-spd", "-scsUTF-8", "-bsp0", "-scrc" + method, "@" + list],
                null, 4 * 1024 * 1024, token);
            return Utf8.GetString(result).Trim();
        }
        finally { RemoveList(list); }
    }

    internal async Task AddAsync(string archive, IReadOnlyList<string> paths, string? format,
        string? password, CancellationToken token, string archiveFolder = "", CompressionOptions? options = null)
    {
        if (paths.Count == 0) return;
        string directory = Path.GetDirectoryName(paths[0])!;
        bool oneDirectory = paths.All(path => string.Equals(Path.GetDirectoryName(path), directory, StringComparison.OrdinalIgnoreCase));
        string[] names = paths.Select(path => oneDirectory ? "." + Path.DirectorySeparatorChar + Path.GetFileName(path) : path).ToArray();
        DirectoryInfo? staging = null;
        string? list = null;
        try
        {
            if (archiveFolder.Length > 0)
            {
                string[] segments = archiveFolder.Split('/');
                if (segments.Any(segment => segment.Length == 0 || segment is "." or ".." ||
                    segment.EndsWith(' ') || segment.EndsWith('.') || segment.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0))
                    throw new IOException("归档目录名在 Windows 中无法用于添加文件。");
                staging = AppPreferencesStore.CreateTempDirectory("originium-add-");
                directory = staging.FullName;
                string target = Path.Combine(directory, Path.Combine(segments));
                Directory.CreateDirectory(target);
                foreach (string path in paths)
                    await CopyForArchiveAsync(path, Path.Combine(target, Path.GetFileName(path)), token);
                // Adding the staged directory keeps its hierarchy in the archive.
                names = [Path.Combine(".", segments[0])];
                oneDirectory = true;
            }
            list = await CreateListAsync(names, token);
            var arguments = new List<string> { "a", "-y", "-spd", "-scsUTF-8", "-bso0", "-bsp0" };
            if (format != null) arguments.Add("-t" + format);
            if (format == "zip" || (format == null && IsZipPath(archive))) arguments.Add("-mcu=on");
            if (options != null)
            {
                arguments.Add("-mx" + options.Level);
                if (options.Level != "0")
                {
                    arguments.Add("-m0=" + options.Method);
                    if (options.DictionarySize != null) arguments.Add("-md=" + options.DictionarySize);
                    if (options.Threads != null) arguments.Add("-mmt=" + options.Threads);
                    if (format == "7z") arguments.Add(options.Solid ? "-ms=on" : "-ms=off");
                }
                if (options.EncryptNames) arguments.Add("-mhe=on");
                if (format == "zip" && password != null) arguments.Add("-mem=" + options.ZipEncryption);
                if (options.VolumeSize != null) arguments.Add("-v" + options.VolumeSize);
            }
            arguments.AddRange(Password(password));
            arguments.Add(archive);
            arguments.Add("@" + list);
            await RunAsync(arguments, oneDirectory ? directory : null, 1024 * 1024, token);
        }
        finally
        {
            RemoveList(list);
            if (staging != null)
                try { staging.Delete(recursive: true); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        }
    }

    internal static Task CreateEmptyAsync(string archive, string format, CancellationToken token)
    {
        // Both headers are valid zero-entry archives. The 7z header was verified with our CLI
        // and remains writable when the user adds files later.
        byte[] header = format switch
        {
            "zip" => Convert.FromHexString("504B0506000000000000000000000000000000000000"),
            "7z" => Convert.FromHexString("377ABCAF271C00048D9BD50F0000000000000000000000000000000000000000"),
            _ => throw new NotSupportedException("不支持创建此格式的空压缩包。")
        };
        return File.WriteAllBytesAsync(archive, header, token);
    }

    private static async Task CopyForArchiveAsync(string source, string destination, CancellationToken token)
    {
        token.ThrowIfCancellationRequested();
        FileAttributes attributes = File.GetAttributes(source);
        if (attributes.HasFlag(FileAttributes.ReparsePoint))
            throw new IOException("请先将符号链接中的文件复制到普通目录，再添加到归档子目录。");
        if (attributes.HasFlag(FileAttributes.Directory))
        {
            Directory.CreateDirectory(destination);
            foreach (string child in Directory.EnumerateFileSystemEntries(source))
                await CopyForArchiveAsync(child, Path.Combine(destination, Path.GetFileName(child)), token);
            Directory.SetLastWriteTimeUtc(destination, Directory.GetLastWriteTimeUtc(source));
            return;
        }
        await using (var input = new FileStream(source, FileMode.Open, FileAccess.Read, FileShare.Read, 65536, useAsync: true))
        await using (var output = new FileStream(destination, FileMode.CreateNew, FileAccess.Write, FileShare.None, 65536, useAsync: true))
            await input.CopyToAsync(output, token);
        File.SetLastWriteTimeUtc(destination, File.GetLastWriteTimeUtc(source));
    }

    internal Task<byte[]> PreviewAsync(string archive, string entry, string? password, CancellationToken token) =>
        RunAsync(["x", "-so", "-spd", "-bso0", "-bsp0", "-i!" + entry, .. Password(password), "--", archive],
            null, 16 * 1024 * 1024, token);

    private static async Task RunWithEntriesAsync(List<string> arguments, string archive, IReadOnlyList<string> entries, CancellationToken token,
        IProgress<int>? progress = null, Func<bool>? lowPriority = null, bool capturePasswordPrompt = false)
    {
        string? list = null;
        try
        {
            arguments.AddRange(["-spd", "-scsUTF-8", capturePasswordPrompt ? "-bso1" : "-bso0",
                progress == null ? "-bsp0" : "-bsp1"]);
            if (entries.Count > 0)
            {
                list = await CreateListAsync(entries, token);
                arguments.Add("-i@" + list);
            }
            arguments.AddRange(["--", archive]);
            await RunAsync(arguments, null, 1024 * 1024, token, progress, lowPriority);
        }
        finally { RemoveList(list); }
    }

    private static async Task<string> CreateListAsync(IEnumerable<string> entries, CancellationToken token)
    {
        string[] lines = entries.ToArray();
        if (lines.Any(name => name.Contains('\r') || name.Contains('\n')))
            throw new IOException("该操作无法处理名称中含换行符的条目。");
        string file = AppPreferencesStore.TempFilePath("originium-", ".lst");
        try
        {
            await File.WriteAllLinesAsync(file, lines, Utf8, token);
            return file;
        }
        catch
        {
            RemoveList(file);
            throw;
        }
    }

    private static void RemoveList(string? path)
    {
        if (path == null) return;
        try { File.Delete(path); } catch (IOException) { } catch (UnauthorizedAccessException) { }
    }

    private static string[] Password(string? password) => string.IsNullOrEmpty(password) ? [] : ["-p" + password];

    private static async Task<byte[]> RunAsync(IEnumerable<string> arguments, string? workingDirectory, int limit,
        CancellationToken token, IProgress<int>? progress = null, Func<bool>? lowPriority = null)
    {
        if (!File.Exists(Executable)) throw new FileNotFoundException("找不到 Originium.CLI.exe。");
        using var process = new Process
        {
            StartInfo = new ProcessStartInfo(Executable)
            {
                UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true,
                RedirectStandardError = true, RedirectStandardInput = true,
                StandardErrorEncoding = Utf8, WorkingDirectory = workingDirectory ?? AppContext.BaseDirectory
            }
        };
        foreach (string argument in arguments) process.StartInfo.ArgumentList.Add(argument);
        process.StartInfo.ArgumentList.Add("-sccUTF-8");
        // The console parser treats arguments after -- as literal paths.
        int end = process.StartInfo.ArgumentList.IndexOf("--");
        if (end >= 0)
        {
            process.StartInfo.ArgumentList.RemoveAt(process.StartInfo.ArgumentList.Count - 1);
            process.StartInfo.ArgumentList.Insert(end, "-sccUTF-8");
        }
        process.Start();
        bool priorityBelowNormal = false;
        UpdatePriority();
        process.StandardInput.Close();
        using CancellationTokenRegistration cancel = token.Register(() => StopProcess(process));
        Task<string> errors = process.StandardError.ReadToEndAsync(token);
        try
        {
            const string passwordPrompt = "Enter password (will not be echoed)";
            bool sawPasswordPrompt = false;
            using var bytes = new MemoryStream();
            var progressLine = new StringBuilder();
            byte[] buffer = new byte[32768];
            int count;
            while ((count = await process.StandardOutput.BaseStream.ReadAsync(buffer.AsMemory(), token)) != 0)
            {
                UpdatePriority();
                if (progress == null)
                {
                    if (bytes.Length + count > limit) throw new IOException("输出超过可预览的大小。");
                    bytes.Write(buffer, 0, count);
                }
                else
                {
                    foreach (char character in Utf8.GetString(buffer, 0, count))
                    {
                        if (character is '\r' or '\n')
                        {
                            string line = progressLine.ToString();
                            sawPasswordPrompt |= line.Contains(passwordPrompt, StringComparison.OrdinalIgnoreCase);
                            Match match = Regex.Match(line, @"^\s*(\d{1,3})%");
                            if (match.Success && int.TryParse(match.Groups[1].Value, out int percent))
                                progress.Report(Math.Clamp(percent, 0, 100));
                            progressLine.Clear();
                        }
                        else if (progressLine.Length < 256) progressLine.Append(character);
                    }
                }
            }
            await process.WaitForExitAsync(token);
            string error = (await errors).Trim();
            if (process.ExitCode != 0)
            {
                string output = Utf8.GetString(bytes.GetBuffer(), 0, (int)Math.Min(bytes.Length, 8192)).Trim();
                string description = error.Length == 0 ? output : error;
                sawPasswordPrompt |= output.Contains(passwordPrompt, StringComparison.OrdinalIgnoreCase) ||
                    progressLine.ToString().Contains(passwordPrompt, StringComparison.OrdinalIgnoreCase);
                throw new ArchiveException(process.ExitCode, description, sawPasswordPrompt);
            }
            return bytes.ToArray();
        }
        finally
        {
            if (!process.HasExited)
            {
                StopProcess(process);
                await process.WaitForExitAsync(CancellationToken.None);
            }
            try { await errors; } catch (OperationCanceledException) { }
        }

        void UpdatePriority()
        {
            if (lowPriority == null || process.HasExited) return;
            bool desired = lowPriority();
            if (desired == priorityBelowNormal) return;
            process.PriorityClass = desired ? ProcessPriorityClass.BelowNormal : ProcessPriorityClass.Normal;
            priorityBelowNormal = desired;
        }
    }

    private static void StopProcess(Process process)
    {
        if (process.HasExited) return;
        try { process.Kill(entireProcessTree: true); }
        catch (InvalidOperationException) when (process.HasExited) { }
        catch (System.ComponentModel.Win32Exception) when (process.HasExited) { }
    }

    private static IReadOnlyList<ArchiveEntry> ParseEntries(string output)
    {
        var entries = new List<ArchiveEntry>();
        var fields = new Dictionary<string, string>(StringComparer.Ordinal);
        foreach (string line in output.Split('\n'))
        {
            string clean = line.TrimEnd('\r');
            if (clean.Length == 0) { ReadEntry(); continue; }
            int separator = clean.IndexOf(" = ", StringComparison.Ordinal);
            if (separator > 0) fields[clean[..separator]] = clean[(separator + 3)..];
        }
        ReadEntry();
        return entries;

        void ReadEntry()
        {
            if (fields.TryGetValue("Path", out string? path))
            {
                string Get(string key) => fields.GetValueOrDefault(key, "");
                long? Number(string key) => long.TryParse(Get(key), NumberStyles.None, CultureInfo.InvariantCulture, out long n) ? n : null;
                bool directory = Get("Folder") == "+" || Get("Attributes").StartsWith('D') || path.EndsWith('/') || path.EndsWith('\\');
                entries.Add(new(path.Replace('\\', '/').TrimEnd('/'), directory, Number("Size"), Number("Packed Size"),
                    Get("Modified"), Get("CRC"), Get("Method"), Get("Encrypted") == "+", Get("Created"), Get("Attributes")));
            }
            fields.Clear();
        }
    }
}

internal sealed class ArchiveException(int code, string details, bool passwordPrompt = false) : IOException(
    string.IsNullOrWhiteSpace(details) ? $"归档操作失败（7-Zip 退出码 {code}）。" : details.Trim()[..Math.Min(details.Trim().Length, 1800)])
{
    internal bool NeedsPassword => passwordPrompt || details.Contains("password", StringComparison.OrdinalIgnoreCase) ||
        details.Contains("encrypted", StringComparison.OrdinalIgnoreCase);
}
