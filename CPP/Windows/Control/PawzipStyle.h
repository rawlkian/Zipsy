// PawzipStyle.h

#ifndef PAWZIP_STYLE_H
#define PAWZIP_STYLE_H

#include "../../Common/MyWindows.h"

#ifndef UNDER_CE
namespace NPawzipStyle {

inline bool IsHighContrast()
{
  HIGHCONTRASTW contrast = {};
  contrast.cbSize = sizeof(contrast);
  return ::SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0)
      && (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

inline int Scale(int pixels)
{
  HDC dc = ::GetDC(NULL);
  if (!dc)
    return pixels;
  const int dpi = ::GetDeviceCaps(dc, LOGPIXELSX);
  ::ReleaseDC(NULL, dc);
  return ::MulDiv(pixels, dpi, 96);
}

inline int TitleBarLogoWidth() { return Scale(148); }
inline int MenuHeight() { return Scale(42); }
inline int CommandHeight() { return Scale(50); }
inline int ActionHeight() { return Scale(34); }
inline int CaptionButtonWidth() { return Scale(24); }
inline int CaptionRightInset() { return Scale(12); }
inline COLORREF CaptionClose() { return RGB(241, 171, 192); }
inline COLORREF CaptionMinimize() { return RGB(202, 209, 232); }
inline COLORREF CaptionMaximize() { return RGB(175, 193, 238); }

inline bool LoadInter()
{
  const HMODULE module = ::GetModuleHandleW(NULL);
  const HRSRC resource = ::FindResourceW(module, L"PAWZIP_INTER", MAKEINTRESOURCEW(10));
  if (!resource)
    return false;
  const HGLOBAL data = ::LoadResource(module, resource);
  DWORD count = 0;
  // Private memory fonts are released when the process exits.
  return data && ::AddFontMemResourceEx(::LockResource(data), ::SizeofResource(module, resource), NULL, &count);
}

inline const wchar_t *UiFontFamily()
{
  switch (PRIMARYLANGID(::GetUserDefaultUILanguage()))
  {
    case LANG_CHINESE: return L"Microsoft YaHei UI";
    case LANG_JAPANESE: return L"Meiryo UI";
    case LANG_KOREAN: return L"Malgun Gothic";
  }
  static const bool inter = LoadInter();
  return inter ? L"Inter" : L"Segoe UI";
}

inline HFONT CreateUiFont(int pixels, LONG weight = FW_NORMAL)
{
  return ::CreateFontW(-Scale(pixels), 0, 0, 0, weight, FALSE, FALSE, FALSE,
      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
      DEFAULT_PITCH | FF_DONTCARE, UiFontFamily());
}

class CStyleFonts
{
public:
  HFONT Heading;
  HFONT Percent;
  HFONT Body;

  CStyleFonts() : Heading(CreateUiFont(18, FW_SEMIBOLD)),
      Percent(CreateUiFont(28, FW_SEMIBOLD)), Body(CreateUiFont(13)) {}

  ~CStyleFonts()
  {
    if (Heading)
      ::DeleteObject(Heading);
    if (Percent)
      ::DeleteObject(Percent);
    if (Body)
      ::DeleteObject(Body);
  }
};

inline const CStyleFonts &StyleFonts()
{
  static const CStyleFonts fonts;
  return fonts;
}

inline HFONT HeadingFont() { return StyleFonts().Heading; }

inline void PositionChild(HWND window, int x, int y, int width, int height, UINT flags = 0)
{
  if (!window)
    return;
  RECT bounds;
  if (flags == 0 && ::GetWindowRect(window, &bounds))
  {
    ::MapWindowPoints(NULL, ::GetParent(window), (POINT *)&bounds, 2);
    if (bounds.left == x && bounds.top == y
        && bounds.right - bounds.left == width && bounds.bottom - bounds.top == height)
      return;
  }
  ::SetWindowPos(window, NULL, x, y, width, height,
      SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW | flags);
}

inline void PlacePane(HWND window, int x, int y, int width, int height, bool visible)
{
  const bool wasVisible = (::GetWindowLongPtr(window, GWL_STYLE) & WS_VISIBLE) != 0;
  if (visible)
    PositionChild(window, x, y, width, height, wasVisible ? 0 : SWP_SHOWWINDOW);
  else if (wasVisible)
    PositionChild(window, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE);
}

inline void Fill(HDC dc, const RECT &rect, COLORREF color)
{
  const COLORREF oldColor = ::SetDCBrushColor(dc, color);
  ::FillRect(dc, &rect, (HBRUSH)::GetStockObject(DC_BRUSH));
  ::SetDCBrushColor(dc, oldColor);
}

inline LPCWSTR ThemeKey() { return L"Software\\Pawzip"; }

inline bool ReadLightTheme()
{
  DWORD value = 0, size = sizeof(value);
  LONG result = ::RegGetValueW(HKEY_CURRENT_USER, ThemeKey(), L"LightTheme", RRF_RT_REG_DWORD, NULL, &value, &size);
  if (result == ERROR_FILE_NOT_FOUND)
  {
    size = sizeof(value);
    result = ::RegGetValueW(HKEY_CURRENT_USER, L"Software\\FurZip", L"LightTheme", RRF_RT_REG_DWORD, NULL, &value, &size);
  }
  return result == ERROR_SUCCESS && value == 1;
}

inline bool &LightTheme()
{
  static bool light = ReadLightTheme();
  return light;
}

inline bool &GlacierTheme()
{
  static bool glacier = []() {
    DWORD value = 0, size = sizeof(value);
    return ::RegGetValueW(HKEY_CURRENT_USER, ThemeKey(), L"GlacierTheme", RRF_RT_REG_DWORD,
        NULL, &value, &size) == ERROR_SUCCESS && value == 1;
  }();
  return glacier;
}

enum EGlassTheme { kThemeAurora, kThemeGlacier, kThemeFrost, kThemeEndfield, kThemeEndfieldLight, kGlassThemeCount };

inline bool &EndfieldTheme()
{
  static bool endfield = []() {
    DWORD value = 0, size = sizeof(value);
    return ::RegGetValueW(HKEY_CURRENT_USER, ThemeKey(), L"EndfieldTheme", RRF_RT_REG_DWORD,
        NULL, &value, &size) == ERROR_SUCCESS && value == 1;
  }();
  return endfield;
}

inline bool &EndfieldLightTheme()
{
  static bool light = []() {
    DWORD value = 0, size = sizeof(value);
    return ::RegGetValueW(HKEY_CURRENT_USER, ThemeKey(), L"EndfieldLightTheme", RRF_RT_REG_DWORD,
        NULL, &value, &size) == ERROR_SUCCESS && value == 1;
  }();
  return light;
}

inline EGlassTheme CurrentGlassTheme()
{
  return LightTheme() ? kThemeFrost : GlacierTheme() ? kThemeGlacier :
      EndfieldTheme() ? kThemeEndfield : EndfieldLightTheme() ? kThemeEndfieldLight : kThemeAurora;
}

inline void SetGlassTheme(unsigned theme)
{
  LightTheme() = theme == kThemeFrost;
  GlacierTheme() = theme == kThemeGlacier;
  EndfieldTheme() = theme == kThemeEndfield;
  EndfieldLightTheme() = theme == kThemeEndfieldLight;
  HKEY key;
  if (::RegCreateKeyExW(HKEY_CURRENT_USER, ThemeKey(), 0, NULL, 0, KEY_SET_VALUE,
      NULL, &key, NULL) == ERROR_SUCCESS)
  {
    const DWORD value = LightTheme() ? 1 : 0;
    ::RegSetValueExW(key, L"LightTheme", 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
    const DWORD glacier = GlacierTheme() ? 1 : 0;
    ::RegSetValueExW(key, L"GlacierTheme", 0, REG_DWORD, (const BYTE *)&glacier, sizeof(glacier));
    const DWORD endfield = EndfieldTheme() ? 1 : 0;
    ::RegSetValueExW(key, L"EndfieldTheme", 0, REG_DWORD, (const BYTE *)&endfield, sizeof(endfield));
    const DWORD endfieldLight = EndfieldLightTheme() ? 1 : 0;
    ::RegSetValueExW(key, L"EndfieldLightTheme", 0, REG_DWORD, (const BYTE *)&endfieldLight, sizeof(endfieldLight));
    ::RegCloseKey(key);
  }
}

inline bool IsLightTheme()
{
  return LightTheme() || EndfieldLightTheme();
}

inline bool IsEndfieldTheme()
{
  return EndfieldTheme() || EndfieldLightTheme();
}

inline void ToggleLightTheme()
{
  if (IsEndfieldTheme())
    SetGlassTheme(EndfieldLightTheme() ? kThemeEndfield : kThemeEndfieldLight);
  else
    SetGlassTheme(LightTheme() ? kThemeAurora : kThemeFrost);
}

inline COLORREF Color(COLORREF dark, COLORREF light) { return IsLightTheme() ? light : dark; }
inline COLORREF ThemeColor(COLORREF dark, COLORREF light, COLORREF endfieldDark, COLORREF endfieldLight)
{
  const EGlassTheme theme = CurrentGlassTheme();
  if (theme == kThemeEndfield)
    return endfieldDark;
  if (theme == kThemeEndfieldLight)
    return endfieldLight;
  return Color(dark, light);
}
inline COLORREF Workspace() { return ThemeColor(GlacierTheme() ? RGB(7, 21, 36) : RGB(11, 19, 38), RGB(220, 232, 248), RGB(22, 24, 24), RGB(238, 237, 230)); }
inline COLORREF Sidebar() { return ThemeColor(RGB(25, 39, 67), RGB(230, 242, 253), RGB(36, 39, 40), RGB(244, 243, 235)); }
inline COLORREF Header() { return ThemeColor(RGB(30, 43, 67), RGB(239, 246, 254), RGB(43, 46, 47), RGB(245, 244, 238)); }
inline COLORREF Raised() { return ThemeColor(RGB(24, 35, 57), RGB(246, 250, 255), RGB(37, 40, 41), RGB(251, 250, 245)); }
inline COLORREF Status() { return ThemeColor(RGB(14, 26, 52), RGB(231, 240, 253), RGB(25, 27, 28), RGB(237, 236, 230)); }
inline COLORREF Input() { return ThemeColor(RGB(18, 30, 53), RGB(246, 250, 253), RGB(19, 21, 22), RGB(253, 252, 246)); }
inline COLORREF Line() { return ThemeColor(RGB(43, 58, 84), RGB(209, 222, 239), RGB(67, 71, 70), RGB(210, 209, 199)); }
inline COLORREF Ink() { return ThemeColor(RGB(255, 255, 255), RGB(15, 23, 42), RGB(244, 245, 239), RGB(29, 32, 31)); }
inline COLORREF MutedInk() { return ThemeColor(RGB(173, 201, 235), RGB(71, 85, 105), RGB(177, 183, 181), RGB(79, 82, 78)); }
inline COLORREF Accent() { return ThemeColor(RGB(96, 205, 255), RGB(0, 103, 192), RGB(247, 214, 44), RGB(153, 117, 0)); }
inline COLORREF AccentInk() { return ThemeColor(RGB(125, 211, 252), RGB(0, 103, 192), RGB(255, 224, 77), RGB(115, 85, 0)); }
inline COLORREF OnAccent() { return ThemeColor(RGB(47, 49, 49), RGB(255, 255, 255), RGB(27, 24, 12), RGB(27, 24, 12)); }
inline COLORREF PrimaryAction() { return ThemeColor(RGB(255, 255, 255), RGB(0, 103, 192), RGB(247, 214, 44), RGB(247, 214, 44)); }
inline COLORREF Selection() { return ThemeColor(RGB(40, 72, 112), RGB(214, 232, 249), RGB(77, 68, 33), RGB(248, 233, 155)); }
inline COLORREF AlternateRow() { return ThemeColor(RGB(15, 24, 44), RGB(238, 241, 252), RGB(28, 30, 31), RGB(243, 242, 234)); }
inline COLORREF Shadow() { return ThemeColor(RGB(6, 14, 32), RGB(208, 216, 242), RGB(12, 13, 14), RGB(100, 92, 61)); }
inline COLORREF AccentHover() { return ThemeColor(RGB(226, 235, 255), RGB(189, 205, 248), RGB(255, 229, 100), RGB(255, 225, 74)); }
inline COLORREF Danger() { return ThemeColor(RGB(255, 180, 171), RGB(158, 48, 80), RGB(255, 167, 146), RGB(153, 49, 41)); }

inline HBRUSH InputBrush()
{
  static const HBRUSH dark = ::CreateSolidBrush(RGB(18, 30, 53));
  static const HBRUSH light = ::CreateSolidBrush(RGB(246, 250, 253));
  static const HBRUSH endfield = ::CreateSolidBrush(RGB(19, 21, 22));
  static const HBRUSH endfieldLight = ::CreateSolidBrush(RGB(253, 252, 246));
  const EGlassTheme theme = CurrentGlassTheme();
  if (theme == kThemeEndfield)
    return endfield;
  if (theme == kThemeEndfieldLight)
    return endfieldLight;
  return LightTheme() ? light : dark;
}

inline COLORREF Blend(COLORREF first, COLORREF second, int percent)
{
  const int firstWeight = 100 - percent;
  return RGB((GetRValue(first) * firstWeight + GetRValue(second) * percent) / 100,
      (GetGValue(first) * firstWeight + GetGValue(second) * percent) / 100,
      (GetBValue(first) * firstWeight + GetBValue(second) * percent) / 100);
}

inline void Gradient(HDC dc, const RECT &rect, COLORREF start, COLORREF finish, bool vertical = true)
{
  const LONG length = vertical ? rect.bottom - rect.top : rect.right - rect.left;
  const int bands = (int)(length < 40 ? length : 40);
  for (int i = 0; i < bands; ++i)
  {
    RECT band = rect;
    LONG &first = vertical ? band.top : band.left;
    LONG &last = vertical ? band.bottom : band.right;
    const LONG origin = first;
    first = origin + length * i / bands;
    last = origin + length * (i + 1) / bands;
    Fill(dc, band, Blend(start, finish, bands > 1 ? 100 * i / (bands - 1) : 0));
  }
}

inline void RoundedMaterial(HDC dc, const RECT &rect, int corner,
    COLORREF top, COLORREF bottom, COLORREF edge)
{
  if (rect.right <= rect.left || rect.bottom <= rect.top)
    return;
  const HRGN shape = ::CreateRoundRectRgn(rect.left, rect.top, rect.right, rect.bottom, corner, corner);
  const int saved = ::SaveDC(dc);
  if (shape && saved)
  {
    ::ExtSelectClipRgn(dc, shape, RGN_AND);
    if (top == bottom)
      Fill(dc, rect, top);
    else
      Gradient(dc, rect, top, bottom);
    ::RestoreDC(dc, saved);
    if (edge != CLR_INVALID)
    {
      const COLORREF oldColor = ::SetDCBrushColor(dc, edge);
      ::FrameRgn(dc, shape, (HBRUSH)::GetStockObject(DC_BRUSH), 1, 1);
      ::SetDCBrushColor(dc, oldColor);
    }
  }
  else
  {
    Gradient(dc, rect, top, bottom);
    if (saved)
      ::RestoreDC(dc, saved);
  }
  if (shape)
    ::DeleteObject(shape);
}

inline void Surface(HDC dc, const RECT &rect)
{
  Fill(dc, rect, Header());
}

inline void CutCorner(HDC dc, const RECT &rect, COLORREF color, int cut)
{
  if (rect.right - rect.left <= cut || rect.bottom - rect.top <= cut)
    return;
  const POINT points[] = {{rect.left, rect.top}, {rect.right - cut, rect.top},
      {rect.right, rect.top + cut}, {rect.right, rect.bottom}, {rect.left, rect.bottom}};
  const int saved = ::SaveDC(dc);
  if (saved)
  {
    ::SelectObject(dc, ::GetStockObject(DC_BRUSH));
    ::SelectObject(dc, ::GetStockObject(NULL_PEN));
    ::SetDCBrushColor(dc, color);
    ::Polygon(dc, points, ARRAYSIZE(points));
    ::RestoreDC(dc, saved);
  }
}

inline void Button(HDC dc, const RECT &rect, bool primary, bool pressed, bool hot, bool enabled)
{
  COLORREF fill = primary ? PrimaryAction() : Header();
  if (!enabled)
    fill = Blend(fill, Raised(), 65);
  else if (pressed)
    fill = Blend(fill, OnAccent(), 16);
  else if (hot)
    fill = primary ? AccentHover() : Blend(fill, Ink(), 8);

  const COLORREF sheen = primary ? fill : Blend(fill, RGB(255, 255, 255), 9);
  RoundedMaterial(dc, rect, Scale(22), sheen, fill, primary && enabled ? CLR_INVALID : Line());
}

inline void FocusRing(HDC dc, RECT rect, int corner = 0)
{
  ::InflateRect(&rect, -1, -1);
  const HBRUSH brush = (HBRUSH)::GetStockObject(DC_BRUSH);
  const COLORREF old = ::SetDCBrushColor(dc, OnAccent());
  const HRGN outer = corner ? ::CreateRoundRectRgn(rect.left, rect.top, rect.right, rect.bottom, corner, corner) : NULL;
  if (outer)
  {
    ::FrameRgn(dc, outer, brush, 1, 1);
    ::DeleteObject(outer);
  }
  else
    ::FrameRect(dc, &rect, brush);
  ::InflateRect(&rect, -1, -1);
  ::SetDCBrushColor(dc, AccentInk());
  const HRGN inner = corner > 2 ? ::CreateRoundRectRgn(rect.left, rect.top, rect.right, rect.bottom, corner - 2, corner - 2) : NULL;
  if (inner)
  {
    ::FrameRgn(dc, inner, brush, 1, 1);
    ::DeleteObject(inner);
  }
  else
    ::FrameRect(dc, &rect, brush);
  ::SetDCBrushColor(dc, old);
}

inline void ApplyInputTheme(HWND window)
{
  if (!window)
    return;
  const HMODULE module = ::LoadLibraryExW(L"uxtheme.dll", NULL, 0x800 /* LOAD_LIBRARY_SEARCH_SYSTEM32 */);
  if (!module)
    return;
  typedef HRESULT (WINAPI *CSetTheme)(HWND, LPCWSTR, LPCWSTR);
  const CSetTheme setTheme = Z7_GET_PROC_ADDRESS(CSetTheme, module, "SetWindowTheme");
  if (setTheme)
    setTheme(window, !IsLightTheme() && !IsHighContrast() ? L"DarkMode_CFD" : NULL, NULL);
  ::FreeLibrary(module);
}

inline void ApplyFrame(HWND window)
{
  const HMODULE dwm = ::LoadLibraryExW(L"dwmapi.dll", NULL, 0x800 /* LOAD_LIBRARY_SEARCH_SYSTEM32 */);
  if (!dwm)
    return;
  typedef HRESULT (WINAPI *CSetAttribute)(HWND, DWORD, LPCVOID, DWORD);
  const CSetAttribute set = Z7_GET_PROC_ADDRESS(CSetAttribute, dwm, "DwmSetWindowAttribute");
  if (set)
  {
    const bool highContrast = IsHighContrast();
    const DWORD roundCorners = highContrast ? 0 : 2;
    const COLORREF defaultColor = (COLORREF)-1;
    const COLORREF caption = highContrast ? defaultColor : Header();
    const COLORREF text = highContrast ? defaultColor : Ink();
    const DWORD dark = !highContrast && !IsLightTheme();
    if (FAILED(set(window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark))))
      set(window, 19, &dark, sizeof(dark));
    set(window, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &roundCorners, sizeof(roundCorners));
    set(window, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof(caption));
    set(window, 36 /* DWMWA_TEXT_COLOR */, &text, sizeof(text));
  }
  ::FreeLibrary(dwm);
}
}
#endif

#endif
