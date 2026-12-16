using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;

namespace Originium;

public sealed class FileBoxStackPanel : Panel
{
    private const double CardHeight = 130;
    private const double FrameInset = 8;

    protected override Size MeasureOverride(Size availableSize)
    {
        int count = InternalChildren.Count;
        double scale = Scale(availableSize);
        foreach (UIElement child in InternalChildren)
        {
            FileBoxCard? card = (child as FrameworkElement)?.DataContext as FileBoxCard
                ?? (child as ContentPresenter)?.Content as FileBoxCard;
            child.Measure(CardSize(card, availableSize, count, scale));
        }
        return new Size(0, 0);
    }

    protected override Size ArrangeOverride(Size size)
    {
        int count = InternalChildren.Count;
        if (count == 0) return size;
        double scale = Scale(size);
        double[] offsets = count switch
        {
            1 => [0],
            2 => [-27, 27],
            3 => [-59, -8, 36],
            _ => [-78, -28, 30, 35]
        };
        var positions = new Rect[count];
        double leftEdge = double.PositiveInfinity, rightEdge = double.NegativeInfinity;
        double topEdge = double.PositiveInfinity, bottomEdge = double.NegativeInfinity;
        for (int i = 0; i < count; i++)
        {
            UIElement child = InternalChildren[i];
            FileBoxCard? card = (child as FrameworkElement)?.DataContext as FileBoxCard
                ?? (child as ContentPresenter)?.Content as FileBoxCard;
            Size dimensions = CardSize(card, size, count, scale);
            double width = dimensions.Width;
            double height = dimensions.Height;
            SetZIndex(child, count - i);
            child.RenderTransformOrigin = new Point(.5, .5);
            double angle = i == 0 ? -8 : i == 1 && count > 2 ? -4 : 0;
            if (child.RenderTransform is not RotateTransform rotation || rotation.Angle != angle)
                child.RenderTransform = new RotateTransform(angle);
            double left = (size.Width - width) / 2 + offsets[Math.Min(i, offsets.Length - 1)] * scale;
            double top = (size.Height - height) / 2 + (i < 2 ? 5 - i * 3 : -2) * scale;
            positions[i] = new Rect(left, top, width, height);

            // Center the visible, rotated stack as one object, rather than centering
            // each card and then leaving the fanned cards offset to the left.
            double radians = angle * Math.PI / 180;
            double rotatedWidth = Math.Abs(Math.Cos(radians)) * width + Math.Abs(Math.Sin(radians)) * height;
            double rotatedHeight = Math.Abs(Math.Sin(radians)) * width + Math.Abs(Math.Cos(radians)) * height;
            leftEdge = Math.Min(leftEdge, left + (width - rotatedWidth) / 2);
            rightEdge = Math.Max(rightEdge, left + (width + rotatedWidth) / 2);
            topEdge = Math.Min(topEdge, top + (height - rotatedHeight) / 2);
            bottomEdge = Math.Max(bottomEdge, top + (height + rotatedHeight) / 2);
        }
        double shiftX = size.Width / 2 - (leftEdge + rightEdge) / 2;
        double shiftY = size.Height / 2 - (topEdge + bottomEdge) / 2;
        for (int i = 0; i < count; i++)
        {
            Rect position = positions[i];
            InternalChildren[i].Arrange(new Rect(position.X + shiftX, position.Y + shiftY,
                position.Width, position.Height));
        }
        return size;
    }

    private static double Scale(Size space) => Math.Clamp(
        Math.Min(space.Width / 320, space.Height / 160), .5, 5);

    private static Size CardSize(FileBoxCard? card, Size space, int count, double scale)
    {
        double maxWidth = Math.Min((count == 1 ? 190 : 150) * scale, Math.Max(1, space.Width - 24 * scale));
        double maxHeight = Math.Min(CardHeight * scale, Math.Max(1, space.Height - 24 * scale));
        if (card?.Thumbnail is not { PixelWidth: > 0, PixelHeight: > 0 } image)
            return new Size(Math.Min(110 * scale, maxWidth), maxHeight);
        double innerWidth = Math.Max(1, maxWidth - FrameInset);
        double innerHeight = Math.Max(1, maxHeight - FrameInset);
        double imageScale = Math.Min(innerWidth / image.PixelWidth, innerHeight / image.PixelHeight);
        return new Size(image.PixelWidth * imageScale + FrameInset, image.PixelHeight * imageScale + FrameInset);
    }
}
