using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Media;

namespace Originium;

// The stock WrapPanel creates every tile, even when only one screenful is visible.
public sealed class VirtualizingTilePanel : VirtualizingPanel, IScrollInfo
{
    public double TileWidth { get; set; } = 124;
    public double TileHeight { get; set; } = 97;
    private Size viewport;
    private Size extent;
    private double verticalOffset;
    private int columns = 1;

    protected override Size MeasureOverride(Size availableSize)
    {
        ItemsControl? owner = ItemsControl.GetItemsOwner(this);
        if (owner == null) return availableSize;
        TileWidth = owner.Tag is true ? 176 : 124;
        TileHeight = owner.Tag is true ? 160 : 97;
        double width = double.IsFinite(availableSize.Width) ? availableSize.Width : ScrollOwner?.ViewportWidth ?? TileWidth;
        double height = double.IsFinite(availableSize.Height) ? availableSize.Height : ScrollOwner?.ViewportHeight ?? TileHeight;
        width = Math.Max(TileWidth, width);
        height = Math.Max(0, height);
        columns = Math.Max(1, (int)(width / TileWidth));
        Size newViewport = new(width, height);
        Size newExtent = new(width, Math.Ceiling((double)owner.Items.Count / columns) * TileHeight);
        bool geometryChanged = newViewport != viewport || newExtent != extent;
        viewport = newViewport;
        extent = newExtent;
        verticalOffset = Math.Clamp(verticalOffset, 0, Math.Max(0, extent.Height - viewport.Height));
        if (geometryChanged) ScrollOwner?.InvalidateScrollInfo();

        int first = Math.Max(0, (int)(verticalOffset / TileHeight) - 1) * columns;
        int last = Math.Min(owner.Items.Count - 1,
            ((int)Math.Ceiling((verticalOffset + height) / TileHeight) + 1) * columns - 1);
        IItemContainerGenerator? generator = ItemContainerGenerator ?? owner.ItemContainerGenerator;
        if (generator == null) return availableSize;
        for (int child = InternalChildren.Count - 1; child >= 0; child--)
        {
            int item = generator.IndexFromGeneratorPosition(new GeneratorPosition(child, 0));
            if (item >= first && item <= last) continue;
            generator.Remove(new GeneratorPosition(child, 0), 1);
            RemoveInternalChildRange(child, 1);
        }
        if (last >= first)
        {
            GeneratorPosition start = generator.GeneratorPositionFromIndex(first);
            int childIndex = Math.Max(0, start.Offset == 0 ? start.Index : start.Index + 1);
            using (generator.StartAt(start, GeneratorDirection.Forward, true))
            {
                for (int item = first; item <= last; item++, childIndex++)
                {
                    UIElement element = (UIElement)generator.GenerateNext(out bool fresh);
                    if (fresh)
                    {
                        if (childIndex >= InternalChildren.Count) AddInternalChild(element);
                        else InsertInternalChild(childIndex, element);
                        generator.PrepareItemContainer(element);
                    }
                    element.Measure(new Size(TileWidth, TileHeight));
                }
            }
        }
        return availableSize;
    }

    protected override Size ArrangeOverride(Size finalSize)
    {
        IItemContainerGenerator? generator = ItemContainerGenerator ?? ItemsControl.GetItemsOwner(this)?.ItemContainerGenerator;
        if (generator == null) return finalSize;
        for (int child = 0; child < InternalChildren.Count; child++)
        {
            int item = generator.IndexFromGeneratorPosition(new GeneratorPosition(child, 0));
            InternalChildren[child].Arrange(new Rect((item % columns) * TileWidth,
                (item / columns) * TileHeight - verticalOffset, TileWidth, TileHeight));
        }
        return finalSize;
    }

    public bool CanHorizontallyScroll { get; set; }
    public bool CanVerticallyScroll { get; set; } = true;
    public double ExtentWidth => extent.Width;
    public double ExtentHeight => extent.Height;
    public double ViewportWidth => viewport.Width;
    public double ViewportHeight => viewport.Height;
    public double HorizontalOffset => 0;
    public double VerticalOffset => verticalOffset;
    public ScrollViewer? ScrollOwner { get; set; }
    public void LineUp() => SetVerticalOffset(verticalOffset - TileHeight);
    public void LineDown() => SetVerticalOffset(verticalOffset + TileHeight);
    public void LineLeft() { }
    public void LineRight() { }
    public void MouseWheelUp() => SetVerticalOffset(verticalOffset - 3 * TileHeight);
    public void MouseWheelDown() => SetVerticalOffset(verticalOffset + 3 * TileHeight);
    public void MouseWheelLeft() { }
    public void MouseWheelRight() { }
    public void PageUp() => SetVerticalOffset(verticalOffset - viewport.Height);
    public void PageDown() => SetVerticalOffset(verticalOffset + viewport.Height);
    public void PageLeft() { }
    public void PageRight() { }
    public void SetHorizontalOffset(double offset) { }
    public void SetVerticalOffset(double offset)
    {
        double next = Math.Clamp(offset, 0, Math.Max(0, extent.Height - viewport.Height));
        if (Math.Abs(next - verticalOffset) < .5) return;
        verticalOffset = next;
        InvalidateMeasure();
        ScrollOwner?.InvalidateScrollInfo();
    }
    public Rect MakeVisible(Visual visual, Rect rectangle)
    {
        UIElement? child = visual as UIElement;
        while (child != null && VisualTreeHelper.GetParent(child) != this)
            child = VisualTreeHelper.GetParent(child) as UIElement;
        if (child == null) return rectangle;
        int index = InternalChildren.IndexOf(child);
        if (index < 0) return rectangle;
        IItemContainerGenerator? generator = ItemContainerGenerator ?? ItemsControl.GetItemsOwner(this)?.ItemContainerGenerator;
        if (generator == null) return rectangle;
        int item = generator.IndexFromGeneratorPosition(new GeneratorPosition(index, 0));
        double top = item / columns * TileHeight;
        if (top < verticalOffset) SetVerticalOffset(top);
        else if (top + TileHeight > verticalOffset + viewport.Height)
            SetVerticalOffset(top + TileHeight - viewport.Height);
        return new Rect(item % columns * TileWidth, top - verticalOffset, TileWidth, TileHeight);
    }
}
