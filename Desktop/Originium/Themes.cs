using Microsoft.Win32;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Effects;

namespace Originium;

internal enum ColorTheme { Aurora, Glacier, Frost, EndfieldDark, EndfieldLight }

internal static class Themes
{
    internal static string Label(ColorTheme theme) => theme switch
    {
        ColorTheme.Aurora => "极光",
        ColorTheme.Glacier => "冰川",
        ColorTheme.Frost => "霜白",
        ColorTheme.EndfieldDark => "终末地深色",
        _ => "终末地浅色"
    };

    internal static ColorTheme Read()
    {
        using RegistryKey? key = Registry.CurrentUser.OpenSubKey(@"SoftwarePawzip");
        if (key?.GetValue("LightTheme") is 1) return ColorTheme.Frost;
        if (key?.GetValue("GlacierTheme") is 1) return ColorTheme.Glacier;
        if (key?.GetValue("EndfieldTheme") is 1) return ColorTheme.EndfieldDark;
        return key?.GetValue("EndfieldLightTheme") is 1 ? ColorTheme.EndfieldLight : ColorTheme.Aurora;
    }

    internal static void Write(ColorTheme theme)
    {
        using RegistryKey? key = Registry.CurrentUser.CreateSubKey(@"SoftwarePawzip");
        key.SetValue("LightTheme", theme == ColorTheme.Frost ? 1 : 0);
        key.SetValue("GlacierTheme", theme == ColorTheme.Glacier ? 1 : 0);
        key.SetValue("EndfieldTheme", theme == ColorTheme.EndfieldDark ? 1 : 0);
        key.SetValue("EndfieldLightTheme", theme == ColorTheme.EndfieldLight ? 1 : 0);
    }

    internal static void Apply(ResourceDictionary r, ColorTheme theme)
    {
        bool light = theme is ColorTheme.Frost or ColorTheme.EndfieldLight;
        string[] colors = theme switch
        {
            ColorTheme.Frost => ["#E9F2FF", "#DCE8FF", "#EEE7FC", "#17243B", "#52617B", "#0067C0", "#FFFFFF", "#D2DDEF", "#F7FAFF"],
            ColorTheme.Glacier => ["#071524", "#0C2842", "#153F46", "#F2F8FF", "#AACDE2", "#66D7EF", "#102030", "#435F73", "#142C3B"],
            ColorTheme.EndfieldDark => ["#17191A", "#26292A", "#353422", "#F5F4ED", "#AFB4B0", "#F7D62C", "#211C09", "#494D4B", "#2F3231"],
            ColorTheme.EndfieldLight => ["#EEEDE6", "#F5F4EC", "#F0E6C2", "#202421", "#535750", "#9E7600", "#211C09", "#CECCC1", "#FBF9F1"],
            _ => ["#0E172E", "#172747", "#34214C", "#F5F8FF", "#ADC7E7", "#60CDFF", "#252A34", "#465371", "#1E2942"]
        };
        if (SystemParameters.HighContrast)
        {
            r["ControlDepth"] = r["PrimaryDepth"] = null;
            r["Backdrop"] = SystemColors.WindowBrush;
            r["Ink"] = SystemColors.WindowTextBrush;
            r["PresetBlue"] = r["PresetOrange"] = r["PresetPurple"] = r["PresetGreen"] = SystemColors.WindowTextBrush;
            r["Muted"] = SystemColors.WindowTextBrush;
            r["Line"] = SystemColors.WindowTextBrush;
            r["Divider"] = r["ColumnDivider"] = SystemColors.WindowTextBrush;
            r["Accent"] = SystemColors.HotTrackBrush;
            r["Primary"] = r["PrimaryHover"] = r["Selected"] = r["SelectedEdge"] = SystemColors.HighlightBrush;
            r["OnPrimary"] = SystemColors.HighlightTextBrush;
            r["FileBoxClose"] = SystemColors.ControlBrush;
            r["FileBoxCloseInk"] = SystemColors.ControlTextBrush;
            r["FileBoxDesk"] = SystemColors.ControlBrush;
            r["PhotoMat"] = SystemColors.WindowBrush;
            foreach (string key in new[] {"TitleSurface","TabBarSurface","TopMenuSurface","MenuSurface","ToolbarSurface","Pane","Input","Hover","Raised","ControlSurface","TabActive","FileBoxSurface","FileBoxCard"})
                r[key] = SystemColors.ControlBrush;
            return;
        }

        string primary = theme switch
        {
            ColorTheme.Frost => "#0067C0",
            ColorTheme.EndfieldDark or ColorTheme.EndfieldLight => "#F7D62C",
            _ => "#FFFFFF"
        };
        string[] keys = ["Ink", "Muted", "Accent", "OnPrimary", "Line", "Raised"];
        for (int i = 0; i < keys.Length; i++) r[keys[i]] = Brush(colors[i + 3]);
        r["Divider"] = Brush(light ? "#2619232E" : "#26FFFFFF");
        r["ColumnDivider"] = Brush(light ? "#4519232E" : "#45FFFFFF");
        r["Backdrop"] = new LinearGradientBrush(Parse(colors[1]), Parse(colors[2]), 24)
        {
            GradientStops = new GradientStopCollection { new(Parse(colors[1]), 0), new(Parse(colors[0]), .51), new(Parse(colors[2]), 1) }
        };
        r["Primary"] = Brush(primary);
        r["PrimaryHover"] = Brush(Mix(Parse(primary), Parse(colors[5]), .18));
        r["TitleSurface"] = Brush(light ? "#74FFFFFF" : "#65050B1A");
        r["TabBarSurface"] = Brush(Mix(Parse(colors[0]), Parse(colors[8]), light ? .18 : .12));
        r["TopMenuSurface"] = Brush(Mix(Parse(colors[0]), Parse(colors[8]), light ? .72 : .45));
        r["MenuSurface"] = Brush(light ? "#52FFFFFF" : "#10FFFFFF");
        r["ToolbarSurface"] = Brush(light ? "#72FFFFFF" : "#1AFFFFFF");
        r["Pane"] = Brush(light ? "#35FFFFFF" : "#10FFFFFF");
        r["Input"] = Brush(Mix(Parse(colors[8]), light ? Colors.White : Parse(colors[0]), light ? .85 : .38));
        r["ControlSurface"] = Brush(Mix(Parse(colors[8]), light ? Colors.White : Parse(colors[3]), light ? .78 : .16));
        r["Hover"] = Brush(Mix(Parse(colors[8]), light ? Colors.White : Parse(colors[3]), light ? .95 : .24));
        r["ControlDepth"] = Depth(light ? .16 : .28, 7, 2);
        r["PrimaryDepth"] = Depth(light ? .23 : .36, 10, 3);
        r["PresetBlue"] = Brush(light ? "#1687C9" : "#74CAFF");
        r["PresetOrange"] = Brush(light ? "#C47A18" : "#FFBD69");
        r["PresetPurple"] = Brush(light ? "#9564D3" : "#D1AAFF");
        r["PresetGreen"] = Brush(light ? "#229A7E" : "#6DDEBB");
        r["TabActive"] = r["TopMenuSurface"];
        r["FileBoxSurface"] = Brush(Mix(Parse(colors[8]), light ? Colors.White : Parse(colors[1]), .20));
        r["FileBoxCard"] = Brush(Mix(Parse(colors[8]), Parse(colors[0]), .38));
        r["FileBoxDesk"] = new LinearGradientBrush(
            Mix(Parse(colors[0]), Parse(colors[8]), light ? .64 : .46),
            Mix(Parse(colors[2]), Parse(colors[8]), light ? .68 : .54), 24);
        r["PhotoMat"] = Brush("#F8F7F2");
        r["FileBoxClose"] = Brush(light ? "#F4ACBD" : "#B84763");
        r["FileBoxCloseInk"] = Brush(light ? "#462032" : "#FFFFFF");
        Color accent = Parse(colors[5]);
        r["Selected"] = Brush(Color.FromArgb(light ? (byte)38 : (byte)64, accent.R, accent.G, accent.B));
        r["SelectedEdge"] = Brush(Color.FromArgb(115, accent.R, accent.G, accent.B));
    }

    private static Color Parse(string value) => (Color)ColorConverter.ConvertFromString(value);
    private static SolidColorBrush Brush(string value) => Brush(Parse(value));
    private static SolidColorBrush Brush(Color color)
    {
        var brush = new SolidColorBrush(color);
        brush.Freeze();
        return brush;
    }
    private static DropShadowEffect Depth(double opacity, double blur, double offset)
    {
        var effect = new DropShadowEffect { Color = Colors.Black, Direction = 270,
            BlurRadius = blur, ShadowDepth = offset, Opacity = opacity };
        effect.Freeze();
        return effect;
    }
    private static Color Mix(Color a, Color b, double amount) => Color.FromRgb(
        (byte)(a.R + (b.R - a.R) * amount), (byte)(a.G + (b.G - a.G) * amount), (byte)(a.B + (b.B - a.B) * amount));
}
