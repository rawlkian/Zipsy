using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Documents;
using System.Windows.Media;

namespace Originium;

internal static class MarkdownRenderer
{
    private static readonly Regex Heading = new(@"^(#{1,6})\s+(.+)$", RegexOptions.Compiled);
    private static readonly Regex Bullet = new(@"^\s{0,3}([-*+] |\d+\. )(.+)$", RegexOptions.Compiled);
    private static readonly Regex TableRule = new(@"^\s*\|?\s*:?-{3,}:?\s*(\|\s*:?-{3,}:?\s*)+\|?\s*$", RegexOptions.Compiled);
    private static readonly Regex Inline = new(@"(`[^`]+`|\*\*.+?\*\*|__.+?__|\*[^*]+\*|_[^_]+_|\[[^\]]+\]\([^)]+\))", RegexOptions.Compiled);

    internal static FlowDocument Render(string source)
    {
        var document = new FlowDocument
        {
            PagePadding = new Thickness(12),
            FontFamily = new FontFamily("Segoe UI Variable Text, Microsoft YaHei UI"),
            FontSize = 13,
            LineHeight = 20
        };
        document.SetResourceReference(TextElement.ForegroundProperty, "Ink");
        string[] lines = source.Replace("\r\n", "\n").Replace('\r', '\n').Split('\n');
        int index = 0;
        while (index < lines.Length)
        {
            string line = lines[index];
            if (string.IsNullOrWhiteSpace(line)) { index++; continue; }
            if (line.TrimStart().StartsWith("```", StringComparison.Ordinal))
            {
                index++;
                var code = new List<string>();
                while (index < lines.Length && !lines[index].TrimStart().StartsWith("```", StringComparison.Ordinal))
                    code.Add(lines[index++]);
                if (index < lines.Length) index++;
                var paragraph = new Paragraph(new Run(string.Join("\n", code)))
                {
                    FontFamily = new FontFamily("Cascadia Mono, Consolas"), FontSize = 12,
                    Margin = new Thickness(0, 4, 0, 12), Padding = new Thickness(10, 8, 10, 8),
                    LineHeight = 18
                };
                paragraph.SetResourceReference(TextElement.BackgroundProperty, "ControlSurface");
                document.Blocks.Add(paragraph);
                continue;
            }
            Match heading = Heading.Match(line);
            if (heading.Success)
            {
                int level = heading.Groups[1].Length;
                var paragraph = Paragraph(heading.Groups[2].Value, level == 1 ? 23 : level == 2 ? 19 : level == 3 ? 16 : 14);
                paragraph.FontWeight = FontWeights.SemiBold;
                paragraph.Margin = new Thickness(0, level <= 2 ? 12 : 8, 0, 7);
                document.Blocks.Add(paragraph);
                index++;
                continue;
            }
            if (line.Trim() is "---" or "***" or "___")
            {
                var rule = new Paragraph(new Run("────────────────────────")) { Margin = new Thickness(0, 8, 0, 10) };
                rule.SetResourceReference(TextElement.ForegroundProperty, "Muted");
                document.Blocks.Add(rule);
                index++;
                continue;
            }
            if (line.TrimStart().StartsWith(">", StringComparison.Ordinal))
            {
                var quote = new Section { BorderThickness = new Thickness(3, 0, 0, 0),
                    Padding = new Thickness(11, 3, 0, 3), Margin = new Thickness(0, 4, 0, 10) };
                quote.SetResourceReference(Section.BorderBrushProperty, "Accent");
                while (index < lines.Length && lines[index].TrimStart().StartsWith(">", StringComparison.Ordinal))
                    quote.Blocks.Add(Paragraph(lines[index++].TrimStart().TrimStart('>', ' ')));
                document.Blocks.Add(quote);
                continue;
            }
            Match bullet = Bullet.Match(line);
            if (index + 1 < lines.Length && line.Contains('|') && TableRule.IsMatch(lines[index + 1]))
            {
                string[] headers = TableCells(line);
                var table = new Table { CellSpacing = 0, Margin = new Thickness(0, 4, 0, 12) };
                foreach (string _ in headers) table.Columns.Add(new TableColumn());
                var group = new TableRowGroup();
                table.RowGroups.Add(group);
                AddTableRow(group, headers, true);
                index += 2;
                while (index < lines.Length && !string.IsNullOrWhiteSpace(lines[index]) && lines[index].Contains('|'))
                    AddTableRow(group, TableCells(lines[index++]), false);
                document.Blocks.Add(table);
                continue;
            }
            if (bullet.Success)
            {
                bool numbered = char.IsDigit(bullet.Groups[1].Value[0]);
                var list = new System.Windows.Documents.List { MarkerStyle = numbered ? TextMarkerStyle.Decimal : TextMarkerStyle.Disc,
                    Margin = new Thickness(0, 3, 0, 10), Padding = new Thickness(20, 0, 0, 0) };
                while (index < lines.Length && (bullet = Bullet.Match(lines[index])).Success &&
                    char.IsDigit(bullet.Groups[1].Value[0]) == numbered)
                {
                    list.ListItems.Add(new ListItem(Paragraph(bullet.Groups[2].Value)));
                    index++;
                }
                document.Blocks.Add(list);
                continue;
            }
            var paragraphLines = new List<string> { line.Trim() };
            index++;
            while (index < lines.Length && !string.IsNullOrWhiteSpace(lines[index]) &&
                   !Heading.IsMatch(lines[index]) && !Bullet.IsMatch(lines[index]) &&
                   !lines[index].TrimStart().StartsWith("```", StringComparison.Ordinal) &&
                   !lines[index].TrimStart().StartsWith(">", StringComparison.Ordinal))
                paragraphLines.Add(lines[index++].Trim());
            document.Blocks.Add(Paragraph(string.Join(" ", paragraphLines)));
        }
        if (document.Blocks.Count == 0) document.Blocks.Add(new Paragraph(new Run("空文档")));
        return document;
    }

    private static string[] TableCells(string line) => line.Trim().Trim('|').Split('|').Select(cell => cell.Trim()).ToArray();

    private static void AddTableRow(TableRowGroup group, string[] values, bool heading)
    {
        var row = new TableRow();
        foreach (string value in values)
        {
            var cell = new TableCell(Paragraph(value)) { BorderThickness = new Thickness(0, 0, 0, 1),
                Padding = new Thickness(7, 4, 7, 4) };
            cell.SetResourceReference(TableCell.BorderBrushProperty, "Divider");
            if (heading) cell.FontWeight = FontWeights.SemiBold;
            row.Cells.Add(cell);
        }
        group.Rows.Add(row);
    }

    private static Paragraph Paragraph(string value, double fontSize = 13)
    {
        var paragraph = new Paragraph { FontSize = fontSize, Margin = new Thickness(0, 0, 0, 10) };
        int cursor = 0;
        foreach (Match match in Inline.Matches(value))
        {
            if (match.Index > cursor) paragraph.Inlines.Add(new Run(value[cursor..match.Index]));
            string token = match.Value;
            if (token.StartsWith('`'))
            {
                var code = new Run(token[1..^1]) { FontFamily = new FontFamily("Cascadia Mono, Consolas") };
                code.SetResourceReference(TextElement.BackgroundProperty, "ControlSurface");
                paragraph.Inlines.Add(code);
            }
            else if (token.StartsWith("**") || token.StartsWith("__"))
                paragraph.Inlines.Add(new Bold(new Run(token[2..^2])));
            else if (token.StartsWith('*') || token.StartsWith('_'))
                paragraph.Inlines.Add(new Italic(new Run(token[1..^1])));
            else if (token.StartsWith('['))
            {
                int end = token.IndexOf("](", StringComparison.Ordinal);
                var link = new Underline(new Run(token[1..end]));
                link.SetResourceReference(TextElement.ForegroundProperty, "Accent");
                paragraph.Inlines.Add(link);
            }
            cursor = match.Index + match.Length;
        }
        if (cursor < value.Length) paragraph.Inlines.Add(new Run(value[cursor..]));
        return paragraph;
    }
}
