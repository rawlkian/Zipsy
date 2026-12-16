// PawzipScrollbars.cpp

#include "StdAfx.h"
#include "PawzipScrollbars.h"

#ifndef UNDER_CE
#include "../../Common/Defs.h"
#include "PawzipStyle.h"
#include <commctrl.h>
#include <oleacc.h>
#include <richedit.h>
#include <windowsx.h>

#ifndef WM_MOUSEHWHEEL
#define WM_MOUSEHWHEEL 0x020E
#endif

namespace NPawzipStyle {
namespace {

const wchar_t kScrollbarClass[] = L"Pawzip::Scrollbar";
const UINT_PTR kScrollRepeat = 1;

struct CScrollbars;

struct CScrollbar
{
  CScrollbars *Owner = NULL;
  HWND Window = NULL;
  RECT Bounds = {};
  SCROLLBARINFO Visual = {};
  bool Vertical = false;
  bool Hover = false;
  int Action = -1;
  int Grab = 0;
  int LastPointer = 0;
  bool Repeating = false;
};

struct CScrollbars
{
  HWND Target;
  EScrollView View;
  EScrollSurface Surface;
  CScrollbar Bars[2];
  SIZE Frame = {};
  COLORREF Background = CLR_INVALID;
  bool InSync = false;
  bool Clipped = false;

  CScrollbars(HWND window, EScrollView view, EScrollSurface surface):
      Target(window), View(view), Surface(surface)
  {
    Bars[0].Owner = Bars[1].Owner = this;
    Bars[1].Vertical = true;
  }
};

bool ReadScrollbar(const CScrollbar &bar, SCROLLBARINFO &info)
{
  info.cbSize = sizeof(info);
  return ::GetScrollBarInfo(bar.Owner->Target, bar.Vertical ? OBJID_VSCROLL : OBJID_HSCROLL, &info)
      && !(info.rgstate[0] & (STATE_SYSTEM_OFFSCREEN | STATE_SYSTEM_INVISIBLE))
      && !::IsRectEmpty(&info.rcScrollBar);
}

// Draw a capsule using pixel-aligned straight sides and antialiased end caps.
void PaintCapsule(HDC dc, const RECT &bounds, bool vertical, COLORREF base, COLORREF ink)
{
  const int length = vertical ? bounds.bottom - bounds.top : bounds.right - bounds.left;
  const int width = vertical ? bounds.right - bounds.left : bounds.bottom - bounds.top;
  if (length <= 0 || width <= 0)
    return;
  const int cap = MyMin(length, width);
  const int radius = cap * 4;
  RECT straight = bounds;
  if (vertical)
  {
    straight.top += (cap + 1) / 2;
    straight.bottom -= (cap + 1) / 2;
  }
  else
  {
    straight.left += (cap + 1) / 2;
    straight.right -= (cap + 1) / 2;
  }
  if (!::IsRectEmpty(&straight))
    Fill(dc, straight, ink);
  for (int along = 0; along < (cap + 1) / 2; ++along)
    for (int across = 0; across < width; ++across)
    {
      int covered = 0;
      for (int sy = 1; sy < 8; sy += 2)
        for (int sx = 1; sx < 8; sx += 2)
        {
          const int x = across * 8 + sx;
          const int y = along * 8 + sy;
          const int dx = MyMax(radius - x, MyMax(0, x - (width * 8 - radius)));
          const int dy = MyMax(0, radius - y);
          if (dx * dx + dy * dy <= radius * radius)
            ++covered;
        }
      if (!covered)
        continue;
      const COLORREF color = Blend(base, ink, covered * 100 / 16);
      const int x = bounds.left + (vertical ? across : along);
      const int y = bounds.top + (vertical ? along : across);
      const int oppositeX = vertical ? x : bounds.right - 1 - along;
      const int oppositeY = vertical ? bounds.bottom - 1 - along : y;
      const RECT first = {x, y, x + 1, y + 1};
      const RECT last = {oppositeX, oppositeY, oppositeX + 1, oppositeY + 1};
      Fill(dc, first, color);
      if (x != oppositeX || y != oppositeY)
        Fill(dc, last, color);
    }
}

COLORREF ScrollBackground(EScrollSurface surface)
{
  return surface == kScrollSidebar ? Sidebar() : surface == kScrollRaised ? Raised() : Workspace();
}

RECT ScrollShape(bool vertical, int start, int finish, int middle, int width)
{
  const int side = middle - width / 2;
  return vertical ? RECT{side, start, side + width, finish} : RECT{start, side, finish, side + width};
}

void PaintScrollbar(const CScrollbar &bar, HDC dc)
{
  RECT client = {};
  ::GetClientRect(bar.Window, &client);
  const COLORREF base = ScrollBackground(bar.Owner->Surface);
  Fill(dc, client, base);
  SCROLLBARINFO info = {};
  if (!ReadScrollbar(bar, info))
    return;
  const int length = bar.Vertical ? info.rcScrollBar.bottom - info.rcScrollBar.top
      : info.rcScrollBar.right - info.rcScrollBar.left;
  const int width = bar.Vertical ? client.right : client.bottom;
  const int inset = MyMax(0, MyMin(info.dxyLineButton, length / 2));
  const int center = width / 2;
  const int trackWidth = MyMin(width, MyMax(1, Scale(6)));
  const int thumbWidth = MyMin(width, MyMax(1, Scale(10)));
  const int start = MyMax(inset, info.xyThumbTop);
  const int end = MyMin(length - inset, info.xyThumbBottom);
  const COLORREF lane = Blend(base, Ink(), 10);
  PaintCapsule(dc, ScrollShape(bar.Vertical, inset, length - inset, center, trackWidth),
      bar.Vertical, base, lane);
  if (end > start && !(info.rgstate[3] & (STATE_SYSTEM_UNAVAILABLE | STATE_SYSTEM_INVISIBLE)))
  {
    const COLORREF thumb = bar.Action == SB_THUMBTRACK ? AccentInk()
        : Blend(base, Ink(), bar.Hover ? 58 : 43);
    PaintCapsule(dc, ScrollShape(bar.Vertical, start, end, center, thumbWidth),
        bar.Vertical, base, thumb);
  }
  if (inset > Scale(5))
  {
    const int size = MyMax(1, Scale(3));
    const int points[] = {inset / 2, length - inset / 2};
    for (unsigned i = 0; i < ARRAYSIZE(points); ++i)
    {
      const int anchor = points[i];
      const COLORREF ink = Blend(base, Ink(), (bar.Action == (i ? SB_LINEDOWN : SB_LINEUP)) ? 72 : 31);
      PaintCapsule(dc, ScrollShape(bar.Vertical, anchor - size / 2, anchor - size / 2 + size,
          center, size), bar.Vertical, base, ink);
    }
  }
}

int PointerOnAxis(const CScrollbar &bar, LPARAM point)
{
  return bar.Vertical ? GET_Y_LPARAM(point) : GET_X_LPARAM(point);
}

int ActionAt(const CScrollbar &bar, int point)
{
  SCROLLBARINFO info = {};
  if (!ReadScrollbar(bar, info))
    return -1;
  const int length = bar.Vertical ? info.rcScrollBar.bottom - info.rcScrollBar.top
      : info.rcScrollBar.right - info.rcScrollBar.left;
  if (point < 0 || point >= length)
    return -1;
  if (point < info.dxyLineButton)
    return SB_LINEUP;
  if (point >= length - info.dxyLineButton)
    return SB_LINEDOWN;
  if (point < info.xyThumbTop)
    return SB_PAGEUP;
  return point >= info.xyThumbBottom ? SB_PAGEDOWN : SB_THUMBTRACK;
}

void ScrollToPosition(CScrollbar &bar, int position, int previous)
{
  if (position == previous)
    return;
  const HWND target = bar.Owner->Target;
  const int delta = position - previous;
  switch (bar.Owner->View)
  {
    case kScrollList:
    {
      const int view = (int)::SendMessage(target, LVM_GETVIEW, 0, 0);
      int step = 1;
      if ((bar.Vertical && view == LV_VIEW_DETAILS) || (!bar.Vertical && view == LV_VIEW_LIST))
      {
        RECT item = {};
        if (ListView_GetItemRect(target, 0, &item, LVIR_BOUNDS))
          step = bar.Vertical ? item.bottom - item.top : item.right - item.left;
      }
      const int pixels = MulDiv(delta, MyMax(1, step), 1);
      ListView_Scroll(target, bar.Vertical ? 0 : pixels, bar.Vertical ? pixels : 0);
      break;
    }
    case kScrollEdit:
      ::SendMessage(target, EM_LINESCROLL, bar.Vertical ? 0 : delta, bar.Vertical ? delta : 0);
      break;
    case kScrollRichEdit:
    {
      POINT point = {};
      ::SendMessage(target, EM_GETSCROLLPOS, 0, (LPARAM)&point);
      // Rich Edit uses pixel offsets in SCROLLINFO, unlike the plain EDIT control.
      (bar.Vertical ? point.y : point.x) = position;
      ::SendMessage(target, EM_SETSCROLLPOS, 0, (LPARAM)&point);
      break;
    }
    case kScrollListBox:
      ::SendMessage(target, LB_SETTOPINDEX, position, 0);
      break;
    case kScrollTree:
    {
      HTREEITEM item = TreeView_GetFirstVisible(target);
      const int relationship = delta > 0 ? TVGN_NEXTVISIBLE : TVGN_PREVIOUSVISIBLE;
      for (int remaining = delta > 0 ? delta : -delta; item && remaining > 0; --remaining)
      {
        const HTREEITEM next = TreeView_GetNextItem(target, item, relationship);
        if (!next)
          break;
        item = next;
      }
      if (item)
        TreeView_Select(target, item, TVGN_FIRSTVISIBLE);
      break;
    }
  }
}

void TrackThumb(CScrollbar &bar, int point)
{
  if (point == bar.LastPointer)
    return;
  bar.LastPointer = point;
  SCROLLBARINFO visual = {};
  SCROLLINFO info = {};
  info.cbSize = sizeof(info);
  info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
  if (!ReadScrollbar(bar, visual) ||
      !::GetScrollInfo(bar.Owner->Target, bar.Vertical ? SB_VERT : SB_HORZ, &info))
    return;
  const int length = bar.Vertical ? visual.rcScrollBar.bottom - visual.rcScrollBar.top
      : visual.rcScrollBar.right - visual.rcScrollBar.left;
  const int track = length - 2 * visual.dxyLineButton - (visual.xyThumbBottom - visual.xyThumbTop);
  if (track <= 0)
    return;
  const int span = MyMax(0, info.nMax - info.nMin - (info.nPage ? (int)info.nPage - 1 : 0));
  const int offset = MyMax(0, MyMin(track, point - bar.Grab - visual.dxyLineButton));
  ScrollToPosition(bar, info.nMin + MulDiv(offset, span, track), info.nPos);
}

void ScrollStep(const CScrollbar &bar)
{
  ::SendMessage(bar.Owner->Target, bar.Vertical ? WM_VSCROLL : WM_HSCROLL, bar.Action, 0);
}

LRESULT CALLBACK ScrollbarProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
  if (message == WM_NCCREATE)
  {
    CScrollbar *bar = (CScrollbar *)((const CREATESTRUCTW *)lParam)->lpCreateParams;
    bar->Window = window;
    ::SetWindowLongPtr(window, GWLP_USERDATA, (LONG_PTR)bar);
  }
  CScrollbar *bar = (CScrollbar *)::GetWindowLongPtr(window, GWLP_USERDATA);
  if (!bar)
    return ::DefWindowProcW(window, message, wParam, lParam);
  switch (message)
  {
    case WM_ERASEBKGND: return 1;
    case WM_PRINT:
      if (!(lParam & PRF_CLIENT))
        return 0;
      // fall through
    case WM_PRINTCLIENT:
      if (wParam)
        PaintScrollbar(*bar, (HDC)wParam);
      return 0;
    case WM_PAINT:
    {
      PAINTSTRUCT paint;
      const HDC dc = ::BeginPaint(window, &paint);
      if (dc)
      {
        RECT area;
        ::GetClientRect(window, &area);
        const HDC buffer = ::CreateCompatibleDC(dc);
        const HBITMAP bitmap = buffer ? ::CreateCompatibleBitmap(dc, area.right, area.bottom) : NULL;
        if (bitmap)
        {
          const HGDIOBJ previous = ::SelectObject(buffer, bitmap);
          PaintScrollbar(*bar, buffer);
          ::BitBlt(dc, 0, 0, area.right, area.bottom, buffer, 0, 0, SRCCOPY);
          ::SelectObject(buffer, previous);
          ::DeleteObject(bitmap);
        }
        else
          PaintScrollbar(*bar, dc);
        if (buffer)
          ::DeleteDC(buffer);
      }
      ::EndPaint(window, &paint);
      return 0;
    }
    case WM_MOUSEMOVE:
      if (!bar->Hover)
      {
        bar->Hover = true;
        TRACKMOUSEEVENT tracking = {sizeof(tracking), TME_LEAVE, window, 0};
        ::TrackMouseEvent(&tracking);
        ::InvalidateRect(window, NULL, FALSE);
      }
      if (bar->Action == SB_THUMBTRACK && ::GetCapture() == window)
        TrackThumb(*bar, PointerOnAxis(*bar, lParam));
      return 0;
    case WM_MOUSELEAVE:
      bar->Hover = false;
      ::InvalidateRect(window, NULL, FALSE);
      return 0;
    case WM_LBUTTONDOWN:
    {
      const int point = PointerOnAxis(*bar, lParam);
      bar->Action = ActionAt(*bar, point);
      if (bar->Action < 0)
        return 0;
      ::SetCapture(window);
      if (bar->Action == SB_THUMBTRACK)
      {
        SCROLLBARINFO info = {};
        if (ReadScrollbar(*bar, info))
          bar->Grab = point - info.xyThumbTop;
        bar->LastPointer = point;
      }
      else
      {
        ScrollStep(*bar);
        ::SetTimer(window, kScrollRepeat, 330, NULL);
      }
      ::InvalidateRect(window, NULL, FALSE);
      return 0;
    }
    case WM_TIMER:
      if (wParam == kScrollRepeat && bar->Action >= 0 && bar->Action != SB_THUMBTRACK)
      {
        if (!bar->Repeating)
        {
          bar->Repeating = true;
          ::SetTimer(window, kScrollRepeat, 60, NULL);
        }
        POINT pointer;
        if (::GetCursorPos(&pointer))
        {
          ::ScreenToClient(window, &pointer);
          if (ActionAt(*bar, bar->Vertical ? pointer.y : pointer.x) == bar->Action)
            ScrollStep(*bar);
        }
      }
      return 0;
    case WM_LBUTTONUP:
      if (::GetCapture() == window)
      {
        if (bar->Action == SB_THUMBTRACK)
          TrackThumb(*bar, PointerOnAxis(*bar, lParam));
        ::ReleaseCapture();
      }
      return 0;
    case WM_CANCELMODE:
      if (::GetCapture() == window)
        ::ReleaseCapture();
      return 0;
    case WM_CAPTURECHANGED:
      bar->Action = -1;
      bar->Repeating = false;
      ::KillTimer(window, kScrollRepeat);
      ::InvalidateRect(window, NULL, FALSE);
      return 0;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
      return ::SendMessage(bar->Owner->Target, message, wParam, lParam);
    case WM_GETOBJECT:
      if ((LONG)lParam == OBJID_CLIENT)
        return ::SendMessage(bar->Owner->Target, WM_GETOBJECT, wParam,
            bar->Vertical ? OBJID_VSCROLL : OBJID_HSCROLL);
      break;
    case WM_NCDESTROY:
      bar->Window = NULL;
      ::SetWindowLongPtr(window, GWLP_USERDATA, 0);
      break;
  }
  return ::DefWindowProcW(window, message, wParam, lParam);
}

bool RegisterScrollbarClass()
{
  WNDCLASSW type = {};
  type.lpfnWndProc = ScrollbarProcedure;
  type.hInstance = ::GetModuleHandleW(NULL);
  type.hCursor = ::LoadCursor(NULL, IDC_ARROW);
  type.lpszClassName = kScrollbarClass;
  return ::RegisterClassW(&type) != 0 || ::GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

void SyncScrollbars(CScrollbars &state)
{
  if (state.InSync)
    return;
  state.InSync = true;
  const HWND target = state.Target;
  const HWND parent = ::GetParent(target);
  RECT outer = {};
  ::GetWindowRect(target, &outer);
  const SIZE frame = {outer.right - outer.left, outer.bottom - outer.top};
  const bool allow = (::GetWindowLongPtr(target, GWL_STYLE) & WS_VISIBLE) && !IsHighContrast();
  RECT holes[2] = {};
  RECT bounds[2] = {};
  SCROLLBARINFO visuals[2] = {};
  bool geometryChanged = state.Frame.cx != frame.cx || state.Frame.cy != frame.cy;
  unsigned count = 0;
  for (unsigned i = 0; i < 2; ++i)
  {
    CScrollbar &bar = state.Bars[i];
    SCROLLBARINFO &info = visuals[i];
    if (allow && ReadScrollbar(bar, info))
    {
      if (!bar.Window)
        ::CreateWindowExW(WS_EX_NOPARENTNOTIFY, kScrollbarClass, NULL,
            WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 0, 0, parent, NULL, ::GetModuleHandleW(NULL), &bar);
      if (bar.Window)
      {
        ++count;
        holes[i] = info.rcScrollBar;
        ::OffsetRect(&holes[i], -outer.left, -outer.top);
        bounds[i] = info.rcScrollBar;
        ::MapWindowPoints(NULL, parent, (POINT *)&bounds[i], 2);
      }
    }
  }
  geometryChanged = geometryChanged || !::EqualRect(&holes[0], &state.Bars[0].Bounds);
  if (!::IsRectEmpty(&holes[0]) && !::IsRectEmpty(&holes[1]))
  {
    const int bottom = MyMax(holes[0].bottom, holes[1].bottom);
    bounds[1].bottom += bottom - holes[1].bottom;
    holes[1].bottom = bottom;
  }
  geometryChanged = geometryChanged || !::EqualRect(&holes[1], &state.Bars[1].Bounds);
  if (count && (!state.Clipped || geometryChanged))
  {
    const HRGN body = ::CreateRectRgn(0, 0, frame.cx, frame.cy);
    const HRGN cut = ::CreateRectRgn(0, 0, 0, 0);
    bool clipped = false;
    if (body && cut)
    {
      for (const RECT &hole : holes)
        if (!::IsRectEmpty(&hole))
        {
          ::SetRectRgn(cut, hole.left, hole.top, hole.right, hole.bottom);
          ::CombineRgn(body, body, cut, RGN_DIFF);
        }
      clipped = ::SetWindowRgn(target, body, FALSE) != 0;
    }
    if (cut)
      ::DeleteObject(cut);
    if (body && !clipped)
      ::DeleteObject(body);
    if (clipped)
      state.Clipped = true;
    else
      count = 0;
  }
  if (count == 0 && state.Clipped)
  {
    ::SetWindowRgn(target, NULL, TRUE);
    state.Clipped = false;
  }
  state.Frame = frame;
  const COLORREF background = ScrollBackground(state.Surface);
  const bool colorsChanged = state.Background != background;
  state.Background = background;
  for (unsigned i = 0; i < 2; ++i)
  {
    CScrollbar &bar = state.Bars[i];
    bar.Bounds = count ? holes[i] : RECT{};
    if (!bar.Window)
      continue;
    const bool visible = (::GetWindowLongPtr(bar.Window, GWL_STYLE) & WS_VISIBLE) != 0;
    if (count && !::IsRectEmpty(&bounds[i]))
    {
      const RECT &b = bounds[i];
      const SCROLLBARINFO &visual = visuals[i];
      RECT previous;
      ::GetWindowRect(bar.Window, &previous);
      ::MapWindowPoints(NULL, parent, (POINT *)&previous, 2);
      const bool moved = !::EqualRect(&b, &previous) || !visible;
      const bool thumbChanged = visual.xyThumbTop != bar.Visual.xyThumbTop
          || visual.xyThumbBottom != bar.Visual.xyThumbBottom
          || visual.dxyLineButton != bar.Visual.dxyLineButton
          || ((visual.rgstate[3] ^ bar.Visual.rgstate[3]) & (STATE_SYSTEM_UNAVAILABLE | STATE_SYSTEM_INVISIBLE)) != 0;
      bar.Visual = visual;
      if (moved)
        ::SetWindowPos(bar.Window, HWND_TOP, b.left, b.top, b.right - b.left, b.bottom - b.top,
            SWP_NOACTIVATE | SWP_SHOWWINDOW);
      if (moved || thumbChanged || colorsChanged)
        ::InvalidateRect(bar.Window, NULL, FALSE);
    }
    else if (visible)
      ::ShowWindow(bar.Window, SW_HIDE);
  }
  state.InSync = false;
}

LRESULT CALLBACK ScrollViewProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
    UINT_PTR id, DWORD_PTR data)
{
  CScrollbars &state = *(CScrollbars *)data;
  if (message == WM_NCDESTROY)
  {
    ::RemoveWindowSubclass(window, ScrollViewProcedure, id);
    for (CScrollbar &bar : state.Bars)
      if (bar.Window)
        ::DestroyWindow(bar.Window);
    delete &state;
    return ::DefSubclassProc(window, message, wParam, lParam);
  }
  const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
  switch (message)
  {
    case WM_WINDOWPOSCHANGED:
    case WM_SIZE:
    case WM_SHOWWINDOW:
    case WM_STYLECHANGED:
    case WM_THEMECHANGED:
    case WM_SETTINGCHANGE:
    case WM_NCPAINT:
    case WM_PAINT:
    case WM_HSCROLL:
    case WM_VSCROLL:
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
    case EM_LINESCROLL:
    case EM_SETSCROLLPOS:
    case EM_SETZOOM:
    case LVM_SCROLL:
    {
      DWORD_PTR current;
      if (::GetWindowSubclass(window, ScrollViewProcedure, id, &current) && current == data)
        SyncScrollbars(state);
      break;
    }
  }
  return result;
}

} // namespace

void InstallScrollbars(HWND window, EScrollView view, EScrollSurface surface)
{
  DWORD_PTR previous;
  if (!window || ::GetWindowSubclass(window, ScrollViewProcedure, 1, &previous))
    return;
  static const bool registered = RegisterScrollbarClass();
  if (!registered)
    return;
  CScrollbars *state = new CScrollbars(window, view, surface);
  if (::SetWindowSubclass(window, ScrollViewProcedure, 1, (DWORD_PTR)state))
    SyncScrollbars(*state);
  else
    delete state;
}

}
#endif
