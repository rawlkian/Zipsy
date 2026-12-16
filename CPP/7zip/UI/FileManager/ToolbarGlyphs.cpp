// ToolbarGlyphs.cpp

#include "StdAfx.h"
#include "ToolbarGlyphs.h"

#ifndef UNDER_CE

#include <map>
#include <tuple>

#include "../../../Common/MyBuffer.h"
#include "../../../Windows/Control/PawzipStyle.h"
#include "../../../Windows/Control/PawzipCaption.h"

namespace {

#include "KubaiGlyphs.inc"

static_assert(Z7_ARRAY_SIZE(kKubaiGlyphs) == kGlyphCount, "Every toolbar glyph needs a Kubai icon.");

HBITMAP MakeDib(int width, int height, UInt32 *&pixels)
{
  BITMAPINFO format = {};
  format.bmiHeader.biSize = sizeof(format.bmiHeader);
  format.bmiHeader.biWidth = width;
  format.bmiHeader.biHeight = -height;
  format.bmiHeader.biPlanes = 1;
  format.bmiHeader.biBitCount = 32;
  format.bmiHeader.biCompression = BI_RGB;
  void *data = NULL;
  HBITMAP bitmap = ::CreateDIBSection(NULL, &format, DIB_RGB_COLORS, &data, NULL, 0);
  pixels = (UInt32 *)data;
  return bitmap;
}

HBITMAP CreateGlyph(EPawzipToolbarGlyph glyph, int width, int height, int size,
    COLORREF ink, unsigned frame, UInt32 *&pixels)
{
  HBITMAP output = MakeDib(width, height, pixels);
  if (!output)
    return NULL;

  const CKubaiGlyph &image = kKubaiGlyphs[glyph];
  const Byte *run = image.Runs + image.Offsets[frame];
  Byte coverage[kKubaiTile * kKubaiTile];
  for (unsigned offset = 0; offset < sizeof(coverage);)
  {
    const unsigned count = *run++;
    const Byte alpha = *run++;
    memset(coverage + offset, alpha, count);
    offset += count;
  }

  const int samples = 4;
  const int sampleSize = size * samples;
  const int startX = (width - size) * samples / 2;
  const int startY = (height - size) * samples / 2;
  UInt32 *pixel = pixels;
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x)
    {
      unsigned sum = 0;
      for (int sy = y * samples - startY; sy < (y + 1) * samples - startY; ++sy)
        for (int sx = x * samples - startX; sx < (x + 1) * samples - startX; ++sx)
          if (sx >= 0 && sy >= 0 && sx < sampleSize && sy < sampleSize)
            sum += coverage[(sy * kKubaiTile / sampleSize) * kKubaiTile + sx * kKubaiTile / sampleSize];
      const UInt32 alpha = (sum + samples * samples / 2) / (samples * samples);
      *pixel++ = (alpha << 24) | ((GetRValue(ink) * alpha / 255) << 16)
          | ((GetGValue(ink) * alpha / 255) << 8) | (GetBValue(ink) * alpha / 255);
    }
  return output;
}

HBITMAP CreateMask(int width, int height, const UInt32 *pixels)
{
  // The monochrome fallback mask is packed most-significant bit first, in WORD-aligned rows.
  const unsigned stride = ((unsigned)width + 15) / 16 * 2;
  const size_t size = (size_t)stride * height;
  CByteBuffer data(size);
  Byte *bits = data;
  memset(bits, 0, size);
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x)
      if ((*pixels++ >> 24) == 0)
        bits[(size_t)y * stride + (unsigned)x / 8] |= (Byte)(0x80 >> (x % 8));
  return ::CreateBitmap(width, height, 1, 1, bits);
}

HICON CreateKubaiIcon(EPawzipToolbarGlyph glyph, int width, int height, int size, COLORREF color, unsigned frame = 0)
{
  if ((unsigned)glyph >= kGlyphCount || width <= 0 || height <= 0 || size <= 0)
    return NULL;
  UInt32 *pixels = NULL;
  HBITMAP bitmap = CreateGlyph(glyph, width, height, size, color, frame, pixels);
  if (!bitmap)
    return NULL;
  HBITMAP mask = CreateMask(width, height, pixels);
  HICON icon = NULL;
  if (mask)
  {
    ICONINFO info = {};
    info.fIcon = TRUE;
    info.hbmColor = bitmap;
    info.hbmMask = mask;
    icon = ::CreateIconIndirect(&info);
    ::DeleteObject(mask);
  }
  ::DeleteObject(bitmap);
  return icon;
}

class CKubaiIconCache
{
  std::map<std::tuple<EPawzipToolbarGlyph, int, COLORREF, unsigned>, HICON> _icons;

  void Clear()
  {
    for (const auto &entry : _icons)
      ::DestroyIcon(entry.second);
    _icons.clear();
  }

public:
  ~CKubaiIconCache() { Clear(); }

  HICON Get(EPawzipToolbarGlyph glyph, int size, COLORREF color, unsigned frame)
  {
    const auto key = std::make_tuple(glyph, size, color, frame);
    const auto found = _icons.find(key);
    if (found != _icons.end())
      return found->second;
    if (_icons.size() >= 128)
      Clear();
    const HICON icon = CreateKubaiIcon(glyph, size, size, size, color, frame);
    if (icon)
      _icons.emplace(key, icon);
    return icon;
  }
};

struct CKubaiButtonMotion
{
  EPawzipToolbarGlyph Glyph;
  DWORD Started;
  bool Playing;
  bool Hovered;
};

const UINT_PTR kKubaiSubclass = 87;
const UINT_PTR kKubaiTimer = 87;

LRESULT CALLBACK KubaiButtonProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
    UINT_PTR id, DWORD_PTR data)
{
  CKubaiButtonMotion &motion = *(CKubaiButtonMotion *)data;
  bool start = false;
  switch (message)
  {
    case WM_MOUSEMOVE:
      if (!motion.Hovered)
      {
        TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, window, 0};
        motion.Hovered = ::TrackMouseEvent(&track) != FALSE;
        start = motion.Hovered;
        ::InvalidateRect(window, NULL, FALSE);
      }
      break;
    case WM_MOUSELEAVE:
      motion.Hovered = false;
      ::InvalidateRect(window, NULL, FALSE);
      break;
    case WM_SETFOCUS:
      start = (::SendMessage(window, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS) == 0;
      break;
    case WM_TIMER:
      if (wParam == kKubaiTimer)
      {
        if (::GetTickCount() - motion.Started >= kKubaiGlyphs[motion.Glyph].Duration
            || !::IsWindowVisible(window) || !::IsWindowEnabled(window))
        {
          motion.Playing = false;
          ::KillTimer(window, kKubaiTimer);
        }
        ::InvalidateRect(window, NULL, FALSE);
        return 0;
      }
      break;
    case WM_NCDESTROY:
      ::KillTimer(window, kKubaiTimer);
      ::RemoveWindowSubclass(window, KubaiButtonProcedure, id);
      delete &motion;
      return ::DefSubclassProc(window, message, wParam, lParam);
  }
  if (start && ::IsWindowEnabled(window) && NPawzipStyle::CaptionAnimationsEnabled())
  {
    motion.Started = ::GetTickCount();
    motion.Playing = ::SetTimer(window, kKubaiTimer, 16, NULL) != 0;
    ::InvalidateRect(window, NULL, FALSE);
  }
  return ::DefSubclassProc(window, message, wParam, lParam);
}

void DrawKubaiGlyph(HDC dc, EPawzipToolbarGlyph glyph, int x, int y, int size, COLORREF color, unsigned frame)
{
  static CKubaiIconCache cache;
  const HICON icon = cache.Get(glyph, size, color, frame);
  if (icon)
    ::DrawIconEx(dc, x, y, icon, size, size, 0, NULL, DI_NORMAL);
}

} // namespace

void DrawPawzipToolbarGlyph(HDC dc, EPawzipToolbarGlyph glyph, int x, int y, int size, COLORREF color)
{
  DrawKubaiGlyph(dc, glyph, x, y, size, color, 0);
}

void DrawKubaiButtonGlyph(HWND button, HDC dc, EPawzipToolbarGlyph glyph, int x, int y, int size, COLORREF color)
{
  unsigned frame = 0;
  DWORD_PTR data = 0;
  if ((unsigned)glyph < kGlyphCount && ::GetWindowSubclass(button, KubaiButtonProcedure, kKubaiSubclass, &data))
  {
    const CKubaiButtonMotion &motion = *(const CKubaiButtonMotion *)data;
    const DWORD elapsed = ::GetTickCount() - motion.Started;
    const unsigned duration = kKubaiGlyphs[glyph].Duration;
    if (motion.Playing && elapsed < duration)
      frame = elapsed * kKubaiFrameCount / duration;
  }
  DrawKubaiGlyph(dc, glyph, x, y, size, color, frame);
}

void InstallKubaiButtonMotion(HWND button, EPawzipToolbarGlyph glyph)
{
  if (!button || (unsigned)glyph >= kGlyphCount || kKubaiGlyphs[glyph].Duration == 0)
    return;
  CKubaiButtonMotion *motion = new CKubaiButtonMotion {glyph, 0, false, false};
  if (!::SetWindowSubclass(button, KubaiButtonProcedure, kKubaiSubclass, (DWORD_PTR)motion))
    delete motion;
}

int AddPawzipToolbarGlyph(HIMAGELIST images, EPawzipToolbarGlyph glyph, int glyphSize)
{
  int width = 0, height = 0;
  if (!ImageList_GetIconSize(images, &width, &height))
    return -1;
  using namespace NPawzipStyle;
  const COLORREF ink = IsHighContrast() ? ::GetSysColor(COLOR_BTNTEXT)
      : glyph == kGlyphAdd ? OnAccent() : Ink();
  const HICON icon = CreateKubaiIcon(glyph, width, height, glyphSize, ink);
  if (!icon)
    return -1;
  const int index = ImageList_AddIcon(images, icon);
  ::DestroyIcon(icon);
  return index;
}

#endif
