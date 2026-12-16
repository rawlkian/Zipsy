#ifndef PAWZIP_CAPTION_H
#define PAWZIP_CAPTION_H

#include "../../Common/Defs.h"
#include "PawzipStyle.h"

#if defined(PAWZIP_GUI) && !defined(UNDER_CE)
namespace NPawzipStyle {

enum ETrafficButton
{
  kTrafficMinimize,
  kTrafficMaximize,
  kTrafficClose
};

inline bool CaptionGlyphContains(ETrafficButton buttonId, int x, int y, int radius, bool restoring)
{
  const int absX = x < 0 ? -x : x;
  const int absY = y < 0 ? -y : y;
  const int stroke = radius / 8;
  if (buttonId == kTrafficClose)
  {
    // Both diagonals share the same rounded ends and stroke width.
    const int offset = absX - absY;
    const int end = MyMax(0, absX + absY - radius * 4 / 5);
    return offset * offset + end * end <= 2 * stroke * stroke;
  }
  if (buttonId == kTrafficMinimize)
  {
    const int end = MyMax(0, absX - radius * 2 / 5);
    return end * end + y * y <= stroke * stroke;
  }
  if (x + y > 0)
  {
    x = -x;
    y = -y;
  }
  const int gap = radius * 3 / 16;
  const int extent = radius * 11 / 20;
  if (restoring)
    return x <= -gap && y <= -gap && x + y >= -(extent + 2 * gap);
  return x >= -extent && y >= -extent && x + y <= -gap;
}

static const DWORD kCaptionPressTime = 85;
static const DWORD kCaptionReleaseTime = 120;

struct CCaptionMotion
{
  int From;
  int To;
  DWORD Started;
  UINT Command;
  bool Hovered;

  CCaptionMotion() : From(0), To(0), Started(0), Command(0), Hovered(false) {}

  DWORD Duration() const { return To ? kCaptionPressTime : kCaptionReleaseTime; }

  int Amount(DWORD now) const
  {
    const DWORD elapsed = now - Started;
    const DWORD duration = Duration();
    if (From == To || elapsed >= duration)
      return To;
    const int remaining = (int)((duration - elapsed) * 100 / duration);
    return To + (From - To) * remaining * remaining * remaining / 1000000;
  }
};

inline bool CaptionAnimationsEnabled()
{
  BOOL enabled = FALSE;
  return ::SystemParametersInfo(0x1042 /* SPI_GETCLIENTAREAANIMATION */, 0, &enabled, 0) && enabled;
}

inline void DrawTrafficButton(HDC destination, const RECT &area, ETrafficButton button,
    COLORREF background, int pressure, bool showGlyph, bool restoring, bool enabled = true,
    bool paintBackground = true)
{
  const bool highContrast = IsHighContrast();
  const COLORREF color = button == kTrafficClose ? CaptionClose()
      : (button == kTrafficMinimize ? CaptionMinimize() : CaptionMaximize());
  const COLORREF face = !enabled ? Blend(background, MutedInk(), 42) :
      (highContrast ? ::GetSysColor(COLOR_HIGHLIGHT) : Blend(color, OnAccent(), pressure * 18 / 100));
  const COLORREF edge = highContrast ? face : Blend(face, OnAccent(), 16);
  const COLORREF ink = highContrast ? ::GetSysColor(COLOR_HIGHLIGHTTEXT) : Blend(color, OnAccent(), 86);
  // Present one complete frame so repainting the subpixel edges cannot flicker.
  const int width = area.right - area.left;
  const int height = area.bottom - area.top;
  HDC memory = ::CreateCompatibleDC(destination);
  HBITMAP bitmap = memory ? ::CreateCompatibleBitmap(destination,
      width, height) : NULL;
  const HGDIOBJ oldBitmap = bitmap ? ::SelectObject(memory, bitmap) : NULL;
  const HDC dc = oldBitmap ? memory : destination;
  if (oldBitmap)
    ::SetViewportOrgEx(dc, -area.left, -area.top, NULL);
  if (paintBackground)
    Fill(dc, area, background);
  else if (oldBitmap)
    ::BitBlt(dc, area.left, area.top, width, height, destination, area.left, area.top, SRCCOPY);

  // Use one subpixel center for the dot and every animation frame of its glyph.
  const int centerX = (area.left + area.right) * 4;
  const int centerY = (area.top + area.bottom) * 4;
  const int baseRadius = Scale(8) * 8;
  const int radius = baseRadius - baseRadius * pressure * 13 / 10000;
  const int edgeRadius = radius - 5;
  const int bounds = baseRadius / 8 + 1;
  for (int y = centerY / 8 - bounds; y <= centerY / 8 + bounds; ++y)
    for (int x = centerX / 8 - bounds; x <= centerX / 8 + bounds; ++x)
    {
      unsigned red = 0, green = 0, blue = 0;
      bool painted = false;
      for (int sy = 1; sy < 8; sy += 2)
        for (int sx = 1; sx < 8; sx += 2)
        {
          const int px = x * 8 + sx - centerX;
          const int py = y * 8 + sy - centerY;
          const int distance = px * px + py * py;
          COLORREF sample = background;
          if (distance < radius * radius)
          {
            if (showGlyph && CaptionGlyphContains(button, px, py, radius, restoring))
              sample = ink;
            else
              sample = distance < edgeRadius * edgeRadius ? face : edge;
            painted = true;
          }
          red += GetRValue(sample);
          green += GetGValue(sample);
          blue += GetBValue(sample);
        }
      if (painted)
        ::SetPixelV(dc, x, y, RGB((red + 8) / 16, (green + 8) / 16, (blue + 8) / 16));
    }

  if (oldBitmap)
  {
    ::BitBlt(destination, area.left, area.top,
        width, height,
        dc, area.left, area.top, SRCCOPY);
    ::SelectObject(memory, oldBitmap);
  }
  if (bitmap)
    ::DeleteObject(bitmap);
  if (memory)
    ::DeleteDC(memory);
}

void InstallDialogCaption(HWND window);
void InstallPropertySheetMaterial(HWND window);
void InstallPropertyPageMaterial(HWND window);
void CenterDialogEdits(HWND dialog);

class CDialogCaptionScope
{
  HHOOK _hook;
  CDialogCaptionScope(const CDialogCaptionScope &);
  CDialogCaptionScope &operator=(const CDialogCaptionScope &);
public:
  CDialogCaptionScope();
  ~CDialogCaptionScope();
};

}
#endif
#endif
