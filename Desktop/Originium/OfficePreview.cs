using System.IO.Compression;
using System.Text;
using System.Xml;
using System.Xml.Linq;

namespace Originium;

internal static class OfficePreview
{
    internal static bool Supports(string extension) =>
        extension is "docx" or "docm" or "xlsx" or "xlsm" or "pptx" or "pptm";

    internal static string Read(string path, string extension)
    {
        using ZipArchive archive = ZipFile.OpenRead(path);
        var output = new StringBuilder();
        if (extension is "docx" or "docm")
        {
            if (archive.GetEntry("word/document.xml") is { } entry)
                foreach (XElement paragraph in ReadPart(entry).Descendants().Where(element => element.Name.LocalName == "p"))
                {
                    output.AppendLine(TextRuns(paragraph));
                    if (output.Length >= 48_000) break;
                }
        }
        else if (extension is "pptx" or "pptm")
        {
            int slide = 0;
            foreach (ZipArchiveEntry entry in NumberedParts(archive, "ppt/slides/slide"))
            {
                output.AppendLine($"幻灯片 {++slide}");
                output.AppendLine(string.Join("\n", ReadPart(entry).Descendants()
                    .Where(element => element.Name.LocalName == "p").Select(TextRuns)));
                output.AppendLine();
                if (output.Length >= 48_000) break;
            }
        }
        else
        {
            string[] shared = archive.GetEntry("xl/sharedStrings.xml") is { } strings
                ? ReadPart(strings).Descendants().Where(element => element.Name.LocalName == "si").Select(TextRuns).ToArray() : [];
            int sheet = 0;
            foreach (ZipArchiveEntry entry in NumberedParts(archive, "xl/worksheets/sheet"))
            {
                output.AppendLine($"工作表 {++sheet}");
                foreach (XElement row in ReadPart(entry).Descendants().Where(element => element.Name.LocalName == "row"))
                {
                    output.AppendLine(string.Join("    ", row.Elements().Where(element => element.Name.LocalName == "c")
                        .Select(cell => CellText(cell, shared))));
                    if (output.Length >= 48_000) break;
                }
                output.AppendLine();
                if (output.Length >= 48_000) break;
            }
        }
        return output.Length switch { 0 => "文档没有可预览的文本。", > 48_000 => output.ToString(0, 48_000) + "\n…", _ => output.ToString() };
    }

    private static XDocument ReadPart(ZipArchiveEntry entry)
    {
        using var stream = entry.Open();
        using XmlReader reader = XmlReader.Create(stream, new XmlReaderSettings { MaxCharactersInDocument = 2_000_000 });
        return XDocument.Load(reader);
    }

    private static IEnumerable<ZipArchiveEntry> NumberedParts(ZipArchive archive, string prefix) => archive.Entries
        .Where(entry => entry.FullName.StartsWith(prefix, StringComparison.Ordinal) && entry.FullName.EndsWith(".xml", StringComparison.Ordinal))
        .Select(entry => (Entry: entry, Number: int.TryParse(entry.FullName.AsSpan(prefix.Length, entry.FullName.Length - prefix.Length - 4),
            out int number) ? number : -1))
        .Where(part => part.Number > 0).OrderBy(part => part.Number).Select(part => part.Entry).Take(100);

    private static string TextRuns(XElement node) =>
        string.Concat(node.Descendants().Where(element => element.Name.LocalName == "t").Select(element => element.Value));

    private static string CellText(XElement cell, string[] shared)
    {
        string value = cell.Elements().FirstOrDefault(element => element.Name.LocalName == "v")?.Value ?? "";
        return (string?)cell.Attribute("t") switch
        {
            "s" when int.TryParse(value, out int index) && (uint)index < shared.Length => shared[index],
            "inlineStr" => TextRuns(cell),
            _ => value
        };
    }
}
