using System.Diagnostics;
using System.IO;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Media.Animation;

namespace Originium;

public sealed class KubaiFilterIcon : Control
{
    private static readonly Lazy<Dictionary<string, Geometry[]>> Shapes = new(() =>
    {
        using Stream stream = Application.GetResourceStream(new Uri("Assets/KubaiFilters.json", UriKind.Relative)).Stream;
        var paths = JsonSerializer.Deserialize<Dictionary<string, string[]>>(stream) ?? [];
        return paths.ToDictionary(entry => entry.Key, entry => entry.Value.Select(path =>
        {
            Geometry geometry = Geometry.Parse(path);
            geometry.Freeze();
            return geometry;
        }).ToArray(), StringComparer.Ordinal);
    });
    private readonly ScaleTransform hoverScale = new(1, 1);
    private ButtonBase? button;

    public static readonly DependencyProperty NameKeyProperty = DependencyProperty.Register(
        nameof(NameKey), typeof(string), typeof(KubaiFilterIcon),
        new FrameworkPropertyMetadata("files", FrameworkPropertyMetadataOptions.AffectsRender));
    public string NameKey { get => (string)GetValue(NameKeyProperty); set => SetValue(NameKeyProperty, value); }

    public KubaiFilterIcon()
    {
        IsHitTestVisible = false;
        RenderTransform = hoverScale;
        RenderTransformOrigin = new Point(.5, .5);
        Loaded += (_, _) =>
        {
            for (DependencyObject? parent = VisualTreeHelper.GetParent(this); parent != null; parent = VisualTreeHelper.GetParent(parent))
                if (parent is ButtonBase owner)
                {
                    button = owner;
                    owner.MouseEnter += Animate;
                    owner.GotKeyboardFocus += Animate;
                    break;
                }
        };
        Unloaded += (_, _) =>
        {
            if (button == null) return;
            button.MouseEnter -= Animate;
            button.GotKeyboardFocus -= Animate;
            button = null;
        };
    }

    private void Animate(object sender, RoutedEventArgs e)
    {
        if (!SystemParameters.ClientAreaAnimation || SystemParameters.HighContrast) return;
        var animation = new DoubleAnimationUsingKeyFrames { Duration = TimeSpan.FromMilliseconds(360) };
        animation.KeyFrames.Add(new EasingDoubleKeyFrame(1, KeyTime.FromPercent(0)));
        animation.KeyFrames.Add(new EasingDoubleKeyFrame(1.12, KeyTime.FromPercent(.45)));
        animation.KeyFrames.Add(new EasingDoubleKeyFrame(1, KeyTime.FromPercent(1)));
        hoverScale.BeginAnimation(ScaleTransform.ScaleXProperty, animation);
        hoverScale.BeginAnimation(ScaleTransform.ScaleYProperty, animation);
    }

    protected override void OnRender(DrawingContext dc)
    {
        if (!Shapes.Value.TryGetValue(NameKey, out Geometry[]? paths)) return;
        var pen = new Pen(Foreground, 1.5) { StartLineCap = PenLineCap.Round,
            EndLineCap = PenLineCap.Round, LineJoin = PenLineJoin.Round };
        dc.PushTransform(new ScaleTransform(RenderSize.Width / 24, RenderSize.Height / 24));
        foreach (Geometry path in paths) dc.DrawGeometry(null, pen, path);
        dc.Pop();
    }
}

public sealed class MenuPopup : Popup
{
    public MenuPopup()
    {
        CustomPopupPlacementCallback = PlaceDropdown;
    }

    private CustomPopupPlacement[] PlaceDropdown(Size popupSize, Size targetSize, Point offset)
    {
        // WPF passes these bounds in device pixels and has already applied the popup offsets.
        double gap = VisualTreeHelper.GetDpi(PlacementTarget ?? this).DpiScaleY;
        double rightAligned = targetSize.Width - popupSize.Width;
        double below = targetSize.Height + gap;
        double above = -popupSize.Height - gap;

        return
        [
            new(new Point(0, below), PopupPrimaryAxis.Horizontal),
            new(new Point(rightAligned, below), PopupPrimaryAxis.Horizontal),
            new(new Point(0, above), PopupPrimaryAxis.Horizontal),
            new(new Point(rightAligned, above), PopupPrimaryAxis.Horizontal),
        ];
    }
}

public sealed class KubaiIcon : Control
{
    private const int Size = 48, Frames = 16;
    private sealed record IconData(int Duration, ushort[] Offsets, byte[] Runs);
    private static readonly Lazy<Dictionary<string, IconData>> Library = new(ReadLibrary);
    private static readonly Dictionary<(string, Color, int), BitmapSource> Cache = new();
    private ButtonBase? button;
    private long started;
    private bool animating;
    private int frame;

    public static readonly DependencyProperty NameKeyProperty = DependencyProperty.Register(
        nameof(NameKey), typeof(string), typeof(KubaiIcon),
        new FrameworkPropertyMetadata("Document", FrameworkPropertyMetadataOptions.AffectsRender));
    public string NameKey { get => (string)GetValue(NameKeyProperty); set => SetValue(NameKeyProperty, value); }

    public KubaiIcon()
    {
        IsHitTestVisible = false;
        Loaded += OnLoaded;
        Unloaded += OnUnloaded;
    }

    private void OnLoaded(object sender, RoutedEventArgs args)
    {
        for (DependencyObject? parent = VisualTreeHelper.GetParent(this); parent != null; parent = VisualTreeHelper.GetParent(parent))
            if (parent is ButtonBase control)
            {
                button = control;
                button.MouseEnter += Start;
                button.GotKeyboardFocus += Start;
                break;
            }
    }

    private void OnUnloaded(object sender, RoutedEventArgs args)
    {
        if (button != null)
        {
            button.MouseEnter -= Start;
            button.GotKeyboardFocus -= Start;
            button = null;
        }
        Stop();
    }

    private void Start(object sender, RoutedEventArgs args)
    {
        if (!SystemParameters.ClientAreaAnimation || SystemParameters.HighContrast || !IsEnabled ||
            !Library.Value.TryGetValue(NameKey, out IconData? icon) || icon.Duration == 0) return;
        started = Stopwatch.GetTimestamp();
        if (animating) return;
        animating = true;
        CompositionTarget.Rendering += Advance;
    }

    private void Advance(object? sender, EventArgs args)
    {
        int duration = Library.Value.GetValueOrDefault(NameKey)?.Duration ?? 0;
        double elapsed = Stopwatch.GetElapsedTime(started).TotalMilliseconds;
        if (elapsed >= duration || !IsVisible || !SystemParameters.ClientAreaAnimation)
        {
            Stop();
            return;
        }
        int next = Math.Min(Frames - 1, (int)(elapsed * Frames / duration));
        if (next == frame) return;
        frame = next;
        InvalidateVisual();
    }

    private void Stop()
    {
        if (!animating) return;
        CompositionTarget.Rendering -= Advance;
        animating = false;
        frame = 0;
        InvalidateVisual();
    }

    protected override void OnRender(DrawingContext dc)
    {
        if (!Library.Value.TryGetValue(NameKey, out IconData? data)) return;
        Color ink = (Foreground as SolidColorBrush)?.Color ?? Colors.White;
        var key = (NameKey, ink, frame);
        if (!Cache.TryGetValue(key, out BitmapSource? bitmap))
        {
            if (Cache.Count >= 384) Cache.Clear();
            byte[] pixels = new byte[Size * Size * 4];
            int cursor = data.Offsets[frame];
            int offset = 0;
            while (offset < pixels.Length)
            {
                int run = data.Runs[cursor++];
                int alpha = data.Runs[cursor++] * ink.A / 255;
                for (int i = 0; i < run; i++)
                {
                    pixels[offset++] = (byte)(ink.B * alpha / 255);
                    pixels[offset++] = (byte)(ink.G * alpha / 255);
                    pixels[offset++] = (byte)(ink.R * alpha / 255);
                    pixels[offset++] = (byte)alpha;
                }
            }
            bitmap = BitmapSource.Create(Size, Size, 96, 96, PixelFormats.Pbgra32, null, pixels, Size * 4);
            bitmap.Freeze();
            Cache.Add(key, bitmap);
        }
        dc.DrawImage(bitmap, new Rect(RenderSize));
    }

    private static Dictionary<string, IconData> ReadLibrary()
    {
        using Stream stream = Application.GetResourceStream(new Uri("Assets/Kubai.dat", UriKind.Relative)).Stream;
        using var reader = new BinaryReader(stream);
        int count = reader.ReadUInt16();
        var icons = new Dictionary<string, IconData>(count, StringComparer.Ordinal);
        for (int i = 0; i < count; i++)
        {
            string key = System.Text.Encoding.ASCII.GetString(reader.ReadBytes(reader.ReadByte()));
            int duration = reader.ReadUInt16();
            int size = reader.ReadUInt16();
            ushort[] offsets = new ushort[Frames];
            for (int j = 0; j < offsets.Length; j++) offsets[j] = reader.ReadUInt16();
            icons.Add(key, new IconData(duration, offsets, reader.ReadBytes(size)));
        }
        return icons;
    }
}

public sealed class TabCurve : FrameworkElement
{
    public static readonly DependencyProperty FillProperty = DependencyProperty.Register(nameof(Fill),
        typeof(Brush), typeof(TabCurve), new FrameworkPropertyMetadata(null, FrameworkPropertyMetadataOptions.AffectsRender));
    public static readonly DependencyProperty StrokeProperty = DependencyProperty.Register(nameof(Stroke),
        typeof(Brush), typeof(TabCurve), new FrameworkPropertyMetadata(null, FrameworkPropertyMetadataOptions.AffectsRender));
    public Brush? Fill { get => (Brush?)GetValue(FillProperty); set => SetValue(FillProperty, value); }
    public Brush? Stroke { get => (Brush?)GetValue(StrokeProperty); set => SetValue(StrokeProperty, value); }

    protected override void OnRender(DrawingContext dc)
    {
        if (Fill == null || ActualWidth < 32 || ActualHeight < 22) return;
        double w = ActualWidth, y = ActualHeight - .5;
        var path = new StreamGeometry();
        using (StreamGeometryContext shape = path.Open())
        {
            shape.BeginFigure(new Point(0, y), true, false);
            shape.BezierTo(new Point(5, y), new Point(9, y - 4), new Point(9, y - 9), true, false);
            shape.LineTo(new Point(9, 8), true, false);
            shape.QuadraticBezierTo(new Point(9, .5), new Point(17, .5), true, false);
            shape.LineTo(new Point(w - 17, .5), true, false);
            shape.QuadraticBezierTo(new Point(w - 9, .5), new Point(w - 9, 8), true, false);
            shape.LineTo(new Point(w - 9, y - 9), true, false);
            shape.BezierTo(new Point(w - 9, y - 4), new Point(w - 5, y), new Point(w, y), true, false);
            // Cover the title-bar divider through the baseline without stroking a bottom edge.
            shape.LineTo(new Point(w, ActualHeight + 1), false, false);
            shape.LineTo(new Point(0, ActualHeight + 1), false, false);
        }
        path.Freeze();
        dc.DrawGeometry(Fill, Stroke == null ? null : new Pen(Stroke, 1), path);
    }
}

