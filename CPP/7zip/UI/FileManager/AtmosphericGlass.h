// AtmosphericGlass.h

#ifndef PAWZIP_ATMOSPHERIC_GLASS_H
#define PAWZIP_ATMOSPHERIC_GLASS_H

#include "../../../Windows/Control/PawzipStyle.h"

#ifndef UNDER_CE
#include <math.h>
#include "../../../Common/Defs.h"
#include "../../../Common/MyTypes.h"
#include "../../../Common/MyVector.h"

namespace NPawzipStyle {

enum EAtmosphericLayer { kAtmosphereCanvas, kAtmosphereGlass, kAtmosphereElevated,
  kAtmosphereShadow, kAtmosphereTitle, kAtmosphereCommand, kAtmosphereContent,
  kAtmosphereInput, kAtmosphereInputFocus, kAtmosphereTab, kAtmosphereSubtle, kAtmosphereNavigationHover,
  kAtmosphereNavigationActive, kAtmospherePreview, kAtmosphereTitleHover, kAtmosphereCommandHover,
  kAtmosphereFileSelected, kAtmosphereMenu, kAtmosphereLayerCount };

inline void DrawWorkspaceCheckbox(HDC dc, RECT box, bool selected)
{
  const COLORREF color = selected ? Accent() : RGB(255, 255, 255);
  Fill(dc, box, color);
  const COLORREF old = ::SetDCBrushColor(dc, selected ? color : RGB(153, 153, 153));
  ::FrameRect(dc, &box, (HBRUSH)::GetStockObject(DC_BRUSH));
  ::SetDCBrushColor(dc, old);
  if (selected)
  {
    const int x = box.left;
    const int y = box.top;
    const HPEN pen = ::CreatePen(PS_SOLID, Scale(2), IsLightTheme() ? RGB(255, 255, 255) : OnAccent());
    const HGDIOBJ previous = ::SelectObject(dc, pen);
    ::MoveToEx(dc, x + Scale(3), y + Scale(6), NULL);
    ::LineTo(dc, x + Scale(5), y + Scale(8));
    ::LineTo(dc, x + Scale(9), y + Scale(4));
    ::SelectObject(dc, previous);
    ::DeleteObject(pen);
  }
}

class CAtmosphericCanvas
{
  int _width = 0;
  int _height = 0;
  int _clientWidth = 0;
  int _clientHeight = 0;
  int _dpi = 0;
  unsigned _theme = 0;
  CRecordVector<UInt32> _layers[kAtmosphereLayerCount];
  struct CPixel
  {
    float R, G, B;

    static CPixel FromColor(COLORREF color)
    {
      return {(float)GetRValue(color), (float)GetGValue(color), (float)GetBValue(color)};
    }

    static unsigned Channel(float value)
    {
      return (unsigned)(MyMin(255.0f, MyMax(0.0f, value)) + 0.5f);
    }

    UInt32 DibPixel() const { return (Channel(R) << 16) | (Channel(G) << 8) | Channel(B); }

    CPixel Over(const CPixel &color, float alpha) const
    {
      return {R + (color.R - R) * alpha, G + (color.G - G) * alpha, B + (color.B - B) * alpha};
    }

    CPixel Saturate(float amount) const
    {
      // CSS saturate() operates on the sRGB channels with these luminance weights.
      const float luminance = .213f * R + .715f * G + .072f * B;
      return {
        MyMin(255.0f, MyMax(0.0f, luminance + (R - luminance) * amount)),
        MyMin(255.0f, MyMax(0.0f, luminance + (G - luminance) * amount)),
        MyMin(255.0f, MyMax(0.0f, luminance + (B - luminance) * amount))
      };
    }
  };

  struct CPalette
  {
    COLORREF Canvas;
    COLORREF Orb[4];
    COLORREF Content;
    COLORREF Title;
    COLORREF Input;
    COLORREF Dialog;
    float Window, TitleTint, Pane, Command, Subtle, Field, Hover, Active, Elevation, Shine;
  };

  static void BlurAxis(const CRecordVector<float> &source, CRecordVector<float> &target,
      int width, int height, int radius, bool vertical)
  {
    const int count = vertical ? width : height;
    const int length = vertical ? height : width;
    const int step = vertical ? width : 1;
    const float weight = 1.0f / (2 * radius + 1);
    for (int line = 0; line < count; ++line)
    {
      const int origin = vertical ? line : line * width;
      float sum = 0;
      for (int index = -radius; index <= radius; ++index)
        sum += source[origin + MyMax(0, MyMin(index, length - 1)) * step];
      for (int index = 0; index < length; ++index)
      {
        target[origin + index * step] = sum * weight;
        sum += source[origin + MyMin(index + radius + 1, length - 1) * step]
            - source[origin + MyMax(0, index - radius) * step];
      }
    }
  }

  static void Gaussian(CRecordVector<float> &image, CRecordVector<float> &scratch,
      int width, int height, float sigma)
  {
    // Three odd box kernels approximate the Gaussian used by CSS blur(), at its specified standard deviation.
    const float variance = sigma * sigma;
    const int small = ((int)sqrtf(4 * variance + 1) - 1) / 2;
    const int size = small * 2 + 1;
    const int smallCount = (int)(0.5f + (3.0f * size * size + 12 * (float)size + 9 - 12 * variance) / (4 * size + 4));
    for (int pass = 0; pass < 3; ++pass)
    {
      const int radius = small + (pass < smallCount ? 0 : 1);
      if (radius)
      {
        BlurAxis(image, scratch, width, height, radius, false);
        BlurAxis(scratch, image, width, height, radius, true);
      }
    }
  }

  static void AddOrb(CRecordVector<CPixel> &image, int width, int height, float step, COLORREF color,
      float centerX, float centerY, float diameter, float stop, float opacity, float zoom)
  {
    const float sigma = 95.0f * zoom / step;
    const float radius = diameter * zoom * .5f / step;
    const float falloff = radius * 1.41421356f * stop;
    const int extent = (int)ceilf(radius + 3.5f * sigma) + 1;
    const int left = (int)floorf(centerX / step) - extent;
    const int top = (int)floorf(centerY / step) - extent;
    const int size = extent * 2 + 1;
    const float cx = centerX / step - left;
    const float cy = centerY / step - top;
    CRecordVector<float> alpha, scratch;
    alpha.ClearAndSetSize(size * size);
    scratch.ClearAndSetSize(size * size);
    for (int y = 0; y < size; ++y)
      for (int x = 0; x < size; ++x)
      {
        const float dx = x + .5f - cx;
        const float dy = y + .5f - cy;
        const float distance = sqrtf(dx * dx + dy * dy);
        alpha[y * size + x] = distance < radius
            ? MyMax(0.0f, 1.0f - distance / falloff) * opacity : 0.0f;
      }
    Gaussian(alpha, scratch, size, size, sigma);
    const CPixel tint = CPixel::FromColor(color);
    for (int y = MyMax(0, top); y < MyMin(height, top + size); ++y)
      for (int x = MyMax(0, left); x < MyMin(width, left + size); ++x)
      {
        CPixel &pixel = image[y * width + x];
        pixel = pixel.Over(tint, alpha[(y - top) * size + x - left]);
      }
  }

  static void BlurBackground(const CRecordVector<CPixel> &source, CRecordVector<CPixel> &target,
      int width, int height, float sigma)
  {
    CRecordVector<float> values, scratch;
    values.ClearAndSetSize(width * height);
    scratch.ClearAndSetSize(width * height);
    target.ClearAndSetSize(width * height);
    float CPixel::*const channels[] = {&CPixel::R, &CPixel::G, &CPixel::B};
    for (unsigned c = 0; c < 3; ++c)
    {
      for (unsigned i = 0; i < values.Size(); ++i)
        values[i] = source[i].*channels[c];
      Gaussian(values, scratch, width, height, sigma);
      for (unsigned i = 0; i < values.Size(); ++i)
        target[i].*channels[c] = values[i];
    }
  }

  void Build(int width, int height)
  {
    const int dpi = Scale(96);
    const unsigned theme = CurrentGlassTheme();
    if (width == _clientWidth && height == _clientHeight && dpi == _dpi && theme == _theme)
      return;
    _clientWidth = width;
    _clientHeight = height;
    _dpi = dpi;
    _theme = theme;
    const float clientWidth = width * 96.0f / dpi;
    const float clientHeight = height * 96.0f / dpi;
    const float viewportWidth = clientWidth + 40.0f;
    const float viewportHeight = clientHeight + 40.0f;
    const float step = MyMax(2.0f, MyMax(viewportWidth / 720.0f, viewportHeight / 540.0f));
    const int columns = (int)ceilf(viewportWidth / step);
    const int rows = (int)ceilf(viewportHeight / step);
    _width = MyMax(1, (int)ceilf(clientWidth / step));
    _height = MyMax(1, (int)ceilf(clientHeight / step));
    for (CRecordVector<UInt32> &layer : _layers)
      layer.ClearAndSetSize(_width * _height);

    static const CPalette palettes[kGlassThemeCount] = {
      {RGB(11, 19, 38), {RGB(30, 58, 138), RGB(126, 34, 206), RGB(219, 39, 119), RGB(37, 99, 235)},
        RGB(15, 23, 42), RGB(11, 19, 38), RGB(11, 19, 38), RGB(15, 23, 42),
        .54f, .34f, .06f, .09f, .07f, .42f, .11f, .16f, .76f, .14f},
      {RGB(7, 21, 36), {RGB(3, 105, 161), RGB(15, 118, 110), RGB(79, 70, 229), RGB(2, 132, 199)},
        RGB(7, 21, 36), RGB(11, 19, 38), RGB(11, 19, 38), RGB(7, 24, 40),
        .56f, .34f, .06f, .09f, .07f, .42f, .11f, .16f, .80f, .14f},
      {RGB(220, 232, 248), {RGB(147, 197, 253), RGB(196, 181, 253), RGB(249, 168, 212), RGB(103, 232, 249)},
        RGB(248, 251, 255), RGB(236, 243, 253), RGB(255, 255, 255), RGB(248, 250, 255),
        .66f, .55f, .36f, .55f, .52f, .68f, .68f, .85f, .88f, .94f},
      {RGB(22, 24, 24), {RGB(100, 106, 106), RGB(127, 115, 50), RGB(77, 76, 65), RGB(76, 87, 91)},
        RGB(26, 28, 29), RGB(19, 21, 22), RGB(13, 15, 16), RGB(32, 35, 36),
        .65f, .46f, .06f, .10f, .08f, .53f, .12f, .17f, .84f, .16f},
      {RGB(238, 237, 230), {RGB(246, 221, 140), RGB(200, 205, 200), RGB(232, 224, 193), RGB(212, 218, 211)},
        RGB(239, 237, 228), RGB(249, 248, 243), RGB(253, 252, 246), RGB(251, 250, 245),
        .75f, .64f, .27f, .39f, .32f, .64f, .55f, .68f, .91f, .92f}
    };
    const CPalette &palette = palettes[theme];
    const CPixel base = CPixel::FromColor(palette.Canvas);
    const CPixel white = {255, 255, 255};
    CRecordVector<CPixel> canvas, frosted;
    canvas.ClearAndSetSize(columns * rows);
    for (unsigned i = 0; i < canvas.Size(); ++i)
      canvas[i] = base;

    const float first = MyMin(780.0f, viewportWidth * .58f);
    const float second = MyMin(720.0f, viewportWidth * .52f);
    const float third = MyMin(660.0f, viewportWidth * .48f);
    const float fourth = MyMin(480.0f, viewportWidth * .34f);
    AddOrb(canvas, columns, rows, step, palette.Orb[0], -.12f * viewportWidth + first * .5f,
        -.18f * viewportHeight + first * .5f, first, .72f, .78f, 1.0f);
    AddOrb(canvas, columns, rows, step, palette.Orb[1], 1.14f * viewportWidth - second * .5f,
        .10f * viewportHeight + second * .5f, second, .70f, .78f, 1.0f);
    AddOrb(canvas, columns, rows, step, palette.Orb[2], .28f * viewportWidth + third * .5f,
        1.20f * viewportHeight - third * .5f, third, .72f, .78f, 1.0f);
    AddOrb(canvas, columns, rows, step, palette.Orb[3], -.06f * viewportWidth + fourth * .44f,
        .88f * viewportHeight - fourth * .45f, fourth, .72f, .52f, 1.06f);

    // The grain is below the glass, so the backdrop filter softens it along with the orbs.
    unsigned grain = 0x6f379c21;
    for (unsigned i = 0; i < canvas.Size(); ++i)
    {
      grain = grain * 1664525u + 1013904223u;
      const float value = 64.0f + (float)(grain >> 24) * .5f;
      canvas[i] = canvas[i].Over({value, value, value}, .02f);
    }
    BlurBackground(canvas, frosted, columns, rows, 26.0f / step);
    const CPixel titleTint = CPixel::FromColor(palette.Title);
    const CPixel windowTint = CPixel::FromColor(palette.Content);
    const CPixel inputTint = CPixel::FromColor(palette.Input);
    const CPixel dialogTint = CPixel::FromColor(palette.Dialog);
    const CPixel black = {0, 0, 0};
    const float inset = 20.0f / step;
    for (int y = 0; y < _height; ++y)
      for (int x = 0; x < _width; ++x)
      {
        const unsigned px = y * _width + x;
        const unsigned src = MyMin(rows - 1, y + (int)inset) * columns + MyMin(columns - 1, x + (int)inset);
        const CPixel content = frosted[src].Saturate(1.50f).Over(windowTint, palette.Window);
        const CPixel title = content.Over(titleTint, palette.TitleTint);
        const CPixel pane = content.Over(white, palette.Pane);
        const CPixel command = content.Over(white, palette.Command);
        _layers[kAtmosphereCanvas][px] = canvas[src].DibPixel();
        _layers[kAtmosphereContent][px] = content.DibPixel();
        _layers[kAtmosphereTitle][px] = title.DibPixel();
        _layers[kAtmosphereGlass][px] = pane.DibPixel();
        _layers[kAtmosphereMenu][px] = content.Over(white,
            theme == kThemeFrost ? .35f : IsEndfieldTheme() ? palette.Pane : .04f).DibPixel();
        _layers[kAtmosphereCommand][px] = command.DibPixel();
        _layers[kAtmosphereInput][px] = pane.Over(inputTint, palette.Field).DibPixel();
        _layers[kAtmosphereInputFocus][px] = pane.Over(white, palette.Command).DibPixel();
        _layers[kAtmosphereTab][px] = title.Over(white, palette.Command).DibPixel();
        _layers[kAtmosphereSubtle][px] = command.Over(white, palette.Subtle).DibPixel();
        _layers[kAtmosphereNavigationHover][px] = pane.Over(white, palette.Hover).DibPixel();
        _layers[kAtmosphereNavigationActive][px] = pane.Over(white, palette.Active).DibPixel();
        _layers[kAtmospherePreview][px] = pane.Over(black, .25f).DibPixel();
        _layers[kAtmosphereTitleHover][px] = title.Over(white, palette.Hover).DibPixel();
        _layers[kAtmosphereCommandHover][px] = command.Over(white, palette.Hover).DibPixel();
        _layers[kAtmosphereFileSelected][px] = content.Over(CPixel::FromColor(Accent()), IsLightTheme() ? .12f : .16f).DibPixel();
        _layers[kAtmosphereElevated][px] = pane.Over(white, palette.Shine).Over(dialogTint, palette.Elevation).DibPixel();
        _layers[kAtmosphereShadow][px] = content.Over(black, .16f).DibPixel();
      }
  }

public:
  void DrawCommandShadow(HWND window, HDC dc, RECT button)
  {
    const int blur = Scale(5);
    const int offset = Scale(2);
    const int radius = Scale(6);
    const int spread = 3 * blur;
    RECT area = button;
    ::OffsetRect(&area, 0, offset);
    ::InflateRect(&area, spread, spread);
    if (!::RectVisible(dc, &area))
      return;
    RECT client;
    ::GetClientRect(window, &client);
    if (::IsRectEmpty(&client))
      return;
    Build(client.right, client.bottom);
    const int width = area.right - area.left;
    const int height = area.bottom - area.top;
    const int right = width - spread;
    const int bottom = height - spread;
    CRecordVector<float> alpha, scratch;
    alpha.ClearAndSetSize(width * height);
    scratch.ClearAndSetSize(width * height);
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x)
      {
        const float px = x + 0.5f;
        const float py = y + 0.5f;
        const float dx = px - MyMin((float)(right - radius), MyMax((float)(spread + radius), px));
        const float dy = py - MyMin((float)(bottom - radius), MyMax((float)(spread + radius), py));
        alpha[y * width + x] = MyMin(1.0f, MyMax(0.0f, radius + .5f - sqrtf(dx * dx + dy * dy)));
      }
    Gaussian(alpha, scratch, width, height, (float)blur);
    CRecordVector<UInt32> pixels;
    pixels.ClearAndSetSize(width * height);
    const CRecordVector<UInt32> &command = _layers[kAtmosphereCommand];
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x)
      {
        const int sx = MyMax(0, MyMin(_width - 1, (int)::MulDiv(area.left + x, _width, client.right)));
        const int sy = MyMax(0, MyMin(_height - 1, (int)::MulDiv(area.top + y, _height, client.bottom)));
        const UInt32 pixel = command[sy * _width + sx];
        const CPixel background = CPixel::FromColor(RGB(pixel >> 16, pixel >> 8, pixel));
        const float shade = alpha[y * width + x] * .16f;
        pixels[y * width + x] = background.Over({0, 0, 0}, shade).DibPixel();
      }
    BITMAPINFO bitmap = {};
    bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth = width;
    bitmap.bmiHeader.biHeight = -height;
    bitmap.bmiHeader.biPlanes = 1;
    bitmap.bmiHeader.biBitCount = 32;
    ::SetDIBitsToDevice(dc, area.left, area.top, width, height, 0, 0, 0, height, &pixels[0], &bitmap, DIB_RGB_COLORS);
  }

  COLORREF Sample(HWND window, EAtmosphericLayer layer)
  {
    const HWND root = ::GetAncestor(window, GA_ROOT);
    RECT client, area;
    if (!root || !::GetClientRect(root, &client) || ::IsRectEmpty(&client) || !::GetClientRect(window, &area))
      return Input();
    POINT center = {area.right / 2, area.bottom / 2};
    ::MapWindowPoints(window, root, &center, 1);
    Build(client.right, client.bottom);
    const int x = MyMax(0, MyMin(_width - 1, (int)::MulDiv(center.x, _width, client.right)));
    const int y = MyMax(0, MyMin(_height - 1, (int)::MulDiv(center.y, _height, client.bottom)));
    const UInt32 pixel = _layers[layer][y * _width + x];
    return RGB(pixel >> 16, pixel >> 8, pixel);
  }

  void Draw(HWND window, HDC dc, const RECT &area, EAtmosphericLayer layer, int corner, COLORREF edge)
  {
    const HWND root = ::GetAncestor(window, GA_ROOT);
    RECT client = {};
    if (!root || !::GetClientRect(root, &client) || ::IsRectEmpty(&client) || ::IsRectEmpty(&area))
      return;
    if (!::RectVisible(dc, &area))
      return;

    const int saved = ::SaveDC(dc);
    if (!saved)
      return;
    ::IntersectClipRect(dc, area.left, area.top, area.right, area.bottom);
    const HRGN shape = corner ? ::CreateRoundRectRgn(area.left, area.top, area.right, area.bottom, corner, corner) : NULL;
    if (shape && ::BeginPath(dc))
    {
      ::RoundRect(dc, area.left, area.top, area.right, area.bottom, corner, corner);
      if (::EndPath(dc))
        ::SelectClipPath(dc, RGN_AND);
    }

    POINT origin = {};
    ::MapWindowPoints(window, root, &origin, 1);
    Build(client.right, client.bottom);
    BITMAPINFO bitmap = {};
    bitmap.bmiHeader.biSize = sizeof(bitmap.bmiHeader);
    bitmap.bmiHeader.biWidth = _width;
    bitmap.bmiHeader.biHeight = -_height;
    bitmap.bmiHeader.biPlanes = 1;
    bitmap.bmiHeader.biBitCount = 32;
    ::SetStretchBltMode(dc, HALFTONE);
    ::SetBrushOrgEx(dc, 0, 0, NULL);
    const CRecordVector<UInt32> &pixels = _layers[layer];
    ::StretchDIBits(dc, -origin.x, -origin.y, client.right, client.bottom, 0, 0, _width, _height,
        &pixels[0], &bitmap, DIB_RGB_COLORS, SRCCOPY);
    ::RestoreDC(dc, saved);

    if (shape)
    {
      if (edge != CLR_INVALID)
      {
        const COLORREF old = ::SetDCBrushColor(dc, edge);
        ::FrameRgn(dc, shape, (HBRUSH)::GetStockObject(DC_BRUSH), 1, 1);
        ::SetDCBrushColor(dc, old);
        const RECT shine = {area.left + corner / 2, area.top + 1, area.right - corner / 2, area.top + 2};
        if ((layer == kAtmosphereTab || layer == kAtmosphereElevated) && !::IsRectEmpty(&shine))
        {
          const COLORREF color = Blend(edge, RGB(255, 255, 255), IsLightTheme() ? 72 : 23);
          Fill(dc, shine, color);
        }
      }
      ::DeleteObject(shape);
    }
  }
};

inline CAtmosphericCanvas &AtmosphericCanvas()
{
  static CAtmosphericCanvas canvas;
  return canvas;
}

inline void DrawAtmosphere(HWND window, HDC dc, const RECT &area, EAtmosphericLayer layer, int corner = 0,
    bool raised = false)
{
  CAtmosphericCanvas &canvas = AtmosphericCanvas();
  if (raised)
  {
    RECT shadow = area;
    ::OffsetRect(&shadow, 0, Scale(3));
    canvas.Draw(window, dc, shadow, kAtmosphereShadow, corner, CLR_INVALID);
  }
  const bool borderless = layer == kAtmosphereNavigationHover || layer == kAtmosphereNavigationActive;
  const COLORREF border = layer == kAtmosphereFileSelected
      ? Blend(canvas.Sample(window, kAtmosphereContent), Accent(), 32)
      : ThemeColor(RGB(58, 68, 92), RGB(211, 223, 240), RGB(79, 82, 80), RGB(200, 198, 185));
  canvas.Draw(window, dc, area, layer, corner, borderless ? CLR_INVALID : border);
}

}
#endif
#endif
