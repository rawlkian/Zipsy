using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Shell;

namespace Originium;

internal static class DialogChrome
{
    internal static void Apply(Window window)
    {
        if (window.Content is not UIElement content) return;
        window.Content = null;
        window.WindowStyle = WindowStyle.None;
        window.Icon = new BitmapImage(new Uri("pack://application:,,,/Assets/Originium.ico"));
        window.UseLayoutRounding = true;
        window.SnapsToDevicePixels = true;
        WindowChrome.SetWindowChrome(window, new WindowChrome
        {
            CaptionHeight = 40,
            ResizeBorderThickness = window.ResizeMode == ResizeMode.NoResize ? new Thickness(0) : new Thickness(6),
            CornerRadius = new CornerRadius(8),
            GlassFrameThickness = new Thickness(0),
            UseAeroCaptionButtons = false
        });

        var root = new Grid();
        root.RowDefinitions.Add(new RowDefinition { Height = new GridLength(40) });
        root.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
        var title = new Grid();
        title.SetResourceReference(Panel.BackgroundProperty, "TabBarSurface");
        Grid.SetRow(title, 0);
        var divider = new Border { Height = 1, VerticalAlignment = VerticalAlignment.Bottom };
        divider.SetResourceReference(Border.BackgroundProperty, "Divider");
        title.Children.Add(divider);
        var dock = new DockPanel { LastChildFill = true };
        title.Children.Add(dock);

        var actions = new StackPanel { Orientation = Orientation.Horizontal };
        DockPanel.SetDock(actions, Dock.Right);
        if (window.ResizeMode != ResizeMode.NoResize)
        {
            actions.Children.Add(CaptionButton("Minimize", "最小化", () => SystemCommands.MinimizeWindow(window)));
            actions.Children.Add(CaptionButton("Maximize", "最大化或还原", () =>
            {
                if (window.WindowState == WindowState.Maximized) SystemCommands.RestoreWindow(window);
                else SystemCommands.MaximizeWindow(window);
            }));
        }
        actions.Children.Add(CaptionButton("Close", "关闭", window.Close));
        dock.Children.Add(actions);
        var logo = new Image { Source = window.Icon, Width = 19, Height = 19,
            Margin = new Thickness(13, 0, 8, 0), VerticalAlignment = VerticalAlignment.Center };
        DockPanel.SetDock(logo, Dock.Left);
        dock.Children.Add(logo);
        var label = new TextBlock { FontSize = 13, FontWeight = FontWeights.Medium,
            VerticalAlignment = VerticalAlignment.Center, TextTrimming = TextTrimming.CharacterEllipsis };
        label.SetBinding(TextBlock.TextProperty, new Binding(nameof(Window.Title)) { Source = window });
        dock.Children.Add(label);

        root.Children.Add(title);
        Grid.SetRow(content, 1);
        root.Children.Add(content);
        var frame = new Border { Child = root, BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(8) };
        frame.SetResourceReference(Border.BackgroundProperty, "Backdrop");
        frame.SetResourceReference(Border.BorderBrushProperty, "Line");
        window.Content = frame;
    }

    private static Button CaptionButton(string icon, string tooltip, Action click)
    {
        var button = new Button
        {
            Width = 46, Height = 39, Padding = new Thickness(0), BorderThickness = new Thickness(0),
            ToolTip = tooltip, FocusVisualStyle = null,
            Content = new KubaiIcon { NameKey = icon, Width = 13, Height = 13 }
        };
        WindowChrome.SetIsHitTestVisibleInChrome(button, true);
        var template = new ControlTemplate(typeof(Button)) { VisualTree = CaptionTemplate() };
        var hover = new Trigger { Property = UIElement.IsMouseOverProperty, Value = true };
        hover.Setters.Add(new Setter(Border.BackgroundProperty, new DynamicResourceExtension("Hover"), "Surface"));
        template.Triggers.Add(hover);
        var style = new Style(typeof(Button));
        style.Setters.Add(new Setter(Control.TemplateProperty, template));
        button.Style = style;
        button.Click += (_, _) => click();
        return button;
    }

    private static FrameworkElementFactory CaptionTemplate()
    {
        var border = new FrameworkElementFactory(typeof(Border));
        border.Name = "Surface";
        border.SetValue(Border.BackgroundProperty, Brushes.Transparent);
        var content = new FrameworkElementFactory(typeof(ContentPresenter));
        content.SetValue(FrameworkElement.HorizontalAlignmentProperty, HorizontalAlignment.Center);
        content.SetValue(FrameworkElement.VerticalAlignmentProperty, VerticalAlignment.Center);
        border.AppendChild(content);
        return border;
    }
}
