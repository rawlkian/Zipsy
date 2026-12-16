using System.Globalization;
using System.IO;
using System.Text.RegularExpressions;

namespace Originium;

internal static partial class FileVolumes
{
    [GeneratedRegex(@"\A([0-9]+)\s*([BKMGT])(?:B)?\z|\A([0-9]+)\z", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex SizePattern();

    internal static long[]? ParseSizes(string text)
    {
        string[] parts = text.Split([' ', ',', '，', '\t'], StringSplitOptions.RemoveEmptyEntries);
        var sizes = new List<long>();
        foreach (string part in parts)
        {
            Match match = SizePattern().Match(part);
            if (!match.Success ||
                !long.TryParse(match.Groups[1].Success ? match.Groups[1].Value : match.Groups[3].Value,
                    NumberStyles.None, CultureInfo.InvariantCulture, out long size)) return null;
            int shift = match.Groups[2].Value.ToUpperInvariant() switch { "K" => 10, "M" => 20, "G" => 30, "T" => 40, _ => 0 };
            if (size == 0 || size > (long.MaxValue >> shift)) return null;
            sizes.Add(size << shift);
        }
        return sizes.Count == 0 ? null : sizes.ToArray();
    }

    internal static bool IsFirstPart(string path)
    {
        string extension = Path.GetExtension(path);
        return extension.Length >= 4 && int.TryParse(extension.AsSpan(1), NumberStyles.None, CultureInfo.InvariantCulture, out int part) && part == 1;
    }

    internal static async Task<int> SplitAsync(string source, string destination, long[] sizes, CancellationToken token)
    {
        string name = Path.GetFileName(source);
        string staging = Path.Combine(destination, $".originium-split-{Guid.NewGuid():N}");
        Directory.CreateDirectory(staging);
        var created = new List<(string Source, string Target)>();
        try
        {
            await using var input = File.OpenRead(source);
            if (input.Length <= sizes[0]) throw new IOException("文件大小不超过首个分卷的大小。");
            long remaining = input.Length;
            long total = 0;
            foreach (long size in sizes)
            {
                if (remaining <= 0) break;
                remaining -= Math.Min(remaining, size);
                total++;
            }
            total += remaining / sizes[^1] + (remaining % sizes[^1] == 0 ? 0 : 1);
            if (total > int.MaxValue) throw new IOException("分卷数量过多，请增大分卷大小。");
            int digits = Math.Max(3, total.ToString(CultureInfo.InvariantCulture).Length);
            var buffer = new byte[131072];
            for (int index = 0; index < total; index++)
            {
                int part = index + 1;
                string file = name + "." + part.ToString($"D{digits}", CultureInfo.InvariantCulture);
                string target = Path.Combine(destination, file);
                if (File.Exists(target) || Directory.Exists(target)) throw new IOException($"分卷已存在：{file}");
                string partial = Path.Combine(staging, file);
                await using (var output = File.Open(partial, FileMode.CreateNew, FileAccess.Write))
                {
                    long bytes = Math.Min(sizes[Math.Min(index, sizes.Length - 1)], input.Length - input.Position);
                    while (bytes > 0)
                    {
                        int read = await input.ReadAsync(buffer.AsMemory(0, (int)Math.Min(buffer.Length, bytes)), token);
                        if (read == 0) throw new EndOfStreamException("原文件在分割期间发生变化。");
                        await output.WriteAsync(buffer.AsMemory(0, read), token);
                        bytes -= read;
                    }
                }
                created.Add((partial, target));
            }
            token.ThrowIfCancellationRequested();
            foreach (var part in created) File.Move(part.Source, part.Target);
            return created.Count;
        }
        finally
        {
            try { Directory.Delete(staging, recursive: true); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        }
    }

    internal static async Task<int> CombineAsync(string first, string destination, CancellationToken token)
    {
        if (!IsFirstPart(first)) throw new IOException("请选择第一个分卷。");
        string prefix = Path.GetFileNameWithoutExtension(first) + ".";
        int digits = Path.GetExtension(first).Length - 1;
        var parts = new SortedDictionary<int, string>();
        foreach (string path in Directory.EnumerateFiles(Path.GetDirectoryName(first)!))
        {
            string name = Path.GetFileName(path);
            if (name.StartsWith(prefix, StringComparison.OrdinalIgnoreCase) && name.Length == prefix.Length + digits &&
                int.TryParse(name.AsSpan(prefix.Length), NumberStyles.None, CultureInfo.InvariantCulture, out int index) && index > 0)
                if (!parts.TryAdd(index, path)) throw new IOException("分卷编号重复。");
        }
        if (parts.Count < 2 || parts.Keys.First() != 1 || parts.Keys.Last() != parts.Count)
            throw new IOException("分卷不完整，或分卷编号不连续。");
        if (parts.Values.Contains(destination, StringComparer.OrdinalIgnoreCase)) throw new IOException("合并目标不能是输入分卷。");
        string staging = Path.Combine(Path.GetDirectoryName(destination)!, $".originium-combine-{Guid.NewGuid():N}");
        try
        {
            await using (FileStream output = File.Open(staging, FileMode.CreateNew, FileAccess.Write))
                foreach (string part in parts.Values)
                {
                    token.ThrowIfCancellationRequested();
                    await using FileStream input = File.OpenRead(part);
                    await input.CopyToAsync(output, token);
                }
            token.ThrowIfCancellationRequested();
            File.Move(staging, destination, overwrite: true);
            return parts.Count;
        }
        finally
        {
            try { File.Delete(staging); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        }
    }
}
