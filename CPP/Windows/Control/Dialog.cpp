// Windows/Control/Dialog.cpp

#include "StdAfx.h"

// #include "../../Windows/DLL.h"

#ifndef _UNICODE
#include "../../Common/StringConvert.h"
#endif

#include "Dialog.h"

#if defined(PAWZIP_GUI) && !defined(UNDER_CE)
#include "../../Common/Defs.h"
#include "PawzipCaption.h"
#include "PawzipScrollbars.h"
#include <windowsx.h>
#include <commctrl.h>
#endif

extern HINSTANCE g_hInstance;
#ifndef _UNICODE
extern bool g_IsNT;
#endif

#if defined(PAWZIP_GUI) && !defined(UNDER_CE)
namespace NPawzipStyle {
namespace {

const UINT_PTR kDialogCaptionTimer = 0x4A32;
const ETrafficButton kButtons[] = {kTrafficClose, kTrafficMinimize, kTrafficMaximize};

struct CDialogCaption
{
  RECT Inset;
  LONG_PTR OriginalStyle;
  int Hover;
  int Pressed;
  int Pending;
  bool CloseEnabled;
  CCaptionMotion Motion[3];

  CDialogCaption() : OriginalStyle(0), Hover(-1), Pressed(-1), Pending(-1), CloseEnabled(true) {}

  bool Enabled(int button) const
  {
    if (button == kTrafficClose)
      return CloseEnabled;
    return (OriginalStyle & (button == kTrafficMinimize ? WS_MINIMIZEBOX : WS_MAXIMIZEBOX)) != 0;
  }

  RECT ButtonRect(int width, int index) const
  {
    const int cell = MyMin(CaptionButtonWidth(), MyMax(Scale(20), width / 8));
    int fromRight = 1;
    for (int other = index + 1; other < 3; ++other)
      if (Enabled(kButtons[other]))
        ++fromRight;
    const int x = width - Inset.right - Scale(7) - fromRight * cell;
    const RECT rect = {x, 0, x + cell, Inset.top};
    return rect;
  }

  int Hit(HWND window, POINT screen) const
  {
    RECT outer;
    ::GetWindowRect(window, &outer);
    screen.x -= outer.left;
    screen.y -= outer.top;
    for (int index = 0; index < 3; ++index)
    {
      if (!Enabled(kButtons[index]))
        continue;
      const RECT body = ButtonRect(outer.right - outer.left, index);
      if (::PtInRect(&body, screen))
        return kButtons[index];
    }
    return -1;
  }
};

void DrawDialogCaption(HWND window, HDC dc, const CDialogCaption &caption)
{
  RECT outer;
  ::GetWindowRect(window, &outer);
  const int width = outer.right - outer.left;
  const int height = outer.bottom - outer.top;
  const bool contrast = IsHighContrast();
  const COLORREF background = contrast ? ::GetSysColor(COLOR_BTNFACE) : Header();
  const COLORREF ink = contrast ? ::GetSysColor(COLOR_BTNTEXT) : Ink();
  const RECT top = {0, 0, width, caption.Inset.top};
  const RECT left = {0, caption.Inset.top, caption.Inset.left, height};
  const RECT right = {width - caption.Inset.right, caption.Inset.top, width, height};
  const RECT bottom = {0, height - caption.Inset.bottom, width, height};
  Fill(dc, top, background);
  Fill(dc, left, background);
  Fill(dc, right, background);
  Fill(dc, bottom, background);
  const RECT separator = {0, caption.Inset.top - 1, width, caption.Inset.top};
  Fill(dc, separator, contrast ? ink : Line());

  const DWORD now = ::GetTickCount();
  int titleRight = width - caption.Inset.right - Scale(12);
  for (int index = 0; index < 3; ++index)
  {
    const ETrafficButton button = kButtons[index];
    if (!caption.Enabled(button))
      continue;
    const RECT bounds = caption.ButtonRect(width, index);
    titleRight = MyMin(titleRight, (int)bounds.left - Scale(8));
    const int pressure = caption.Motion[button].Amount(now);
    DrawTrafficButton(dc, bounds, button, background, pressure, true, ::IsZoomed(window) != FALSE, true);
  }

  wchar_t text[768];
  ::GetWindowTextW(window, text, ARRAYSIZE(text));
  const int saved = ::SaveDC(dc);
  if (saved)
  {
    const HFONT font = StyleFonts().Body;
    if (font)
      ::SelectObject(dc, font);
    ::SetBkMode(dc, TRANSPARENT);
    ::SetTextColor(dc, ink);
    RECT title = {caption.Inset.left + Scale(14), 0, titleRight, top.bottom};
    ::DrawTextW(dc, text, -1, &title, DT_NOPREFIX | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    ::RestoreDC(dc, saved);
  }
}

void DrawDialogCaption(HWND window, const CDialogCaption &caption)
{
  HDC dc = ::GetWindowDC(window);
  if (dc)
  {
    DrawDialogCaption(window, dc, caption);
    ::ReleaseDC(window, dc);
  }
}

void InvokeTraffic(HWND window, int button)
{
  if (button == kTrafficClose)
    ::PostMessage(window, WM_CLOSE, 0, 0);
  else if (button == kTrafficMinimize)
    ::ShowWindow(window, SW_MINIMIZE);
  else if (button == kTrafficMaximize)
    ::ShowWindow(window, ::IsZoomed(window) ? SW_RESTORE : SW_MAXIMIZE);
}

void SetCaptionMotion(HWND window, CDialogCaption &caption, int button, bool down)
{
  CCaptionMotion &motion = caption.Motion[button];
  const int target = down ? 100 : 0;
  if (motion.To == target)
    return;
  const DWORD now = ::GetTickCount();
  motion.From = motion.Amount(now);
  motion.To = target;
  motion.Started = now;
  if (!CaptionAnimationsEnabled() || !::SetTimer(window, kDialogCaptionTimer, 15, NULL))
    motion.From = target;
  DrawDialogCaption(window, caption);
}

LRESULT CALLBACK DialogCaptionProcedure(HWND window, UINT message, WPARAM wParam,
    LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
  CDialogCaption &caption = *(CDialogCaption *)data;
  switch (message)
  {
    case WM_NCDESTROY:
      ::KillTimer(window, kDialogCaptionTimer);
      ::RemoveWindowSubclass(window, DialogCaptionProcedure, id);
      delete &caption;
      return ::DefSubclassProc(window, message, wParam, lParam);
    case WM_NCCALCSIZE:
    {
      RECT &rect = wParam ? ((NCCALCSIZE_PARAMS *)lParam)->rgrc[0] : *(RECT *)lParam;
      rect.left += caption.Inset.left;
      rect.top += caption.Inset.top;
      rect.right -= caption.Inset.right;
      rect.bottom -= caption.Inset.bottom;
      return 0;
    }
    case WM_NCPAINT:
      DrawDialogCaption(window, caption);
      return 0;
    case WM_NCACTIVATE:
      DrawDialogCaption(window, caption);
      return TRUE;
    case WM_PRINT:
    case WM_SETTEXT:
    {
      const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
      if (message == WM_SETTEXT)
        DrawDialogCaption(window, caption);
      else if (lParam & PRF_NONCLIENT)
        DrawDialogCaption(window, (HDC)wParam, caption);
      return result;
    }
    case WM_NCHITTEST:
    {
      RECT outer;
      ::GetWindowRect(window, &outer);
      const int x = GET_X_LPARAM(lParam) - outer.left;
      const int y = GET_Y_LPARAM(lParam) - outer.top;
      const int width = outer.right - outer.left;
      const int height = outer.bottom - outer.top;
      if ((caption.OriginalStyle & WS_THICKFRAME) && !::IsZoomed(window))
      {
        const int grip = Scale(5);
        const bool left = x < grip;
        const bool right = x >= width - grip;
        if (y < grip)
          return left ? HTTOPLEFT : (right ? HTTOPRIGHT : HTTOP);
        if (y >= height - grip)
          return left ? HTBOTTOMLEFT : (right ? HTBOTTOMRIGHT : HTBOTTOM);
        if (left || right)
          return left ? HTLEFT : HTRIGHT;
      }
      if (y < caption.Inset.top)
        return HTCAPTION;
      return ::DefSubclassProc(window, message, wParam, lParam);
    }
    case WM_NCMOUSEMOVE:
    {
      const POINT pos = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      const int next = caption.Hit(window, pos);
      if (caption.Hover != next)
      {
        caption.Hover = next;
        DrawDialogCaption(window, caption);
      }
      TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE | TME_NONCLIENT, window, 0};
      ::TrackMouseEvent(&track);
      break;
    }
    case WM_NCMOUSELEAVE:
      caption.Hover = -1;
      DrawDialogCaption(window, caption);
      break;
    case WM_NCLBUTTONDBLCLK:
    case WM_NCLBUTTONDOWN:
    {
      const POINT pos = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      const int hit = caption.Hit(window, pos);
      if (hit >= 0)
      {
        if (message == WM_NCLBUTTONDOWN && caption.Enabled(hit) && caption.Pending < 0)
        {
          caption.Pressed = hit;
          caption.Hover = hit;
          ::SetCapture(window);
          SetCaptionMotion(window, caption, hit, true);
        }
        return 0;
      }
      if (message == WM_NCLBUTTONDBLCLK && wParam == HTCAPTION && caption.Enabled(kTrafficMaximize))
      {
        InvokeTraffic(window, kTrafficMaximize);
        return 0;
      }
      break;
    }
    case WM_LBUTTONUP:
      if (caption.Pressed >= 0)
      {
        const int pressed = caption.Pressed;
        caption.Pressed = -1;
        POINT pos = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ::ClientToScreen(window, &pos);
        caption.Hover = caption.Hit(window, pos);
        ::ReleaseCapture();
        SetCaptionMotion(window, caption, pressed, false);
        if (caption.Hover == pressed)
        {
          if (caption.Motion[pressed].Amount(::GetTickCount()) > 0)
            caption.Pending = pressed;
          else
            InvokeTraffic(window, pressed);
        }
        return 0;
      }
      break;
    case WM_CAPTURECHANGED:
      if (caption.Pressed >= 0)
      {
        const int pressed = caption.Pressed;
        caption.Pressed = -1;
        SetCaptionMotion(window, caption, pressed, false);
      }
      break;
    case WM_TIMER:
      if (wParam == kDialogCaptionTimer)
      {
        DrawDialogCaption(window, caption);
        const DWORD now = ::GetTickCount();
        for (unsigned i = 0; i < ARRAYSIZE(caption.Motion); ++i)
          if (caption.Motion[i].From != caption.Motion[i].To &&
              now - caption.Motion[i].Started < caption.Motion[i].Duration())
            return 0;
        ::KillTimer(window, kDialogCaptionTimer);
        const int pending = caption.Pending;
        caption.Pending = -1;
        if (pending >= 0)
          InvokeTraffic(window, pending);
        return 0;
      }
      break;
  }
  return ::DefSubclassProc(window, message, wParam, lParam);
}

}

void InstallDialogCaption(HWND window)
{
  const LONG_PTR style = ::GetWindowLongPtr(window, GWL_STYLE);
  if ((style & (WS_CHILD | WS_CAPTION)) != WS_CAPTION || IsHighContrast())
    return;
  RECT outer, inner;
  if (!::GetWindowRect(window, &outer) || !::GetClientRect(window, &inner))
    return;
  ::MapWindowPoints(window, NULL, (POINT *)&inner, 2);
  CDialogCaption *caption = new CDialogCaption;
  caption->OriginalStyle = style;
  const HMENU menu = ::GetSystemMenu(window, FALSE);
  const UINT closeState = menu ? ::GetMenuState(menu, SC_CLOSE, MF_BYCOMMAND) : (UINT)-1;
  caption->CloseEnabled = closeState == (UINT)-1 || !(closeState & (MF_DISABLED | MF_GRAYED));
  caption->Inset.left = inner.left - outer.left;
  caption->Inset.top = inner.top - outer.top;
  caption->Inset.right = outer.right - inner.right;
  caption->Inset.bottom = outer.bottom - inner.bottom;
  if (!::SetWindowSubclass(window, DialogCaptionProcedure, 1, (DWORD_PTR)caption))
  {
    delete caption;
    return;
  }
  ::SetWindowLongPtr(window, GWL_STYLE, style & ~(WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX));
  ::SetWindowLongPtr(window, GWL_EXSTYLE, ::GetWindowLongPtr(window, GWL_EXSTYLE) & ~WS_EX_CONTEXTHELP);
  ::SetWindowPos(window, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  ApplyFrame(window);
}

static void RecalculateEditFrame(HWND edit)
{
  ::SetWindowPos(edit, NULL, 0, 0, 0, 0,
      SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

static bool GetEditClientOnScreen(HWND edit, RECT &client)
{
  if (!::GetClientRect(edit, &client))
    return false;
  ::MapWindowPoints(edit, NULL, (POINT *)&client, 2);
  return true;
}

static void PaintEditPadding(HWND edit, HDC dc, DWORD_PTR padding)
{
  if (!dc || padding == 0)
    return;
  RECT outer, client;
  if (!::GetWindowRect(edit, &outer) || !GetEditClientOnScreen(edit, client))
    return;
  ::OffsetRect(&client, -outer.left, -outer.top);
  const bool useStaticBrush = !::IsWindowEnabled(edit) || (::GetWindowLong(edit, GWL_STYLE) & ES_READONLY) != 0;
  HBRUSH brush = (HBRUSH)::SendMessage(::GetParent(edit),
      useStaticBrush ? WM_CTLCOLORSTATIC : WM_CTLCOLOREDIT, (WPARAM)dc, (LPARAM)edit);
  if (!brush)
    brush = ::GetSysColorBrush(useStaticBrush ? COLOR_BTNFACE : COLOR_WINDOW);
  const RECT top = {client.left, client.top - LOWORD(padding), client.right, client.top};
  const RECT bottom = {client.left, client.bottom, client.right, client.bottom + HIWORD(padding)};
  ::FillRect(dc, &top, brush);
  ::FillRect(dc, &bottom, brush);
}

static void PaintEditOutline(HWND edit, HDC dc, DWORD_PTR padding)
{
  using namespace NPawzipStyle;
  if (!dc || IsHighContrast())
    return;
  RECT area, client;
  if (!::GetWindowRect(edit, &area) || !GetEditClientOnScreen(edit, client))
    return;
  ::OffsetRect(&client, -area.left, -area.top);
  ::OffsetRect(&area, -area.left, -area.top);
  if (::EqualRect(&client, &area))
    return;
  const int saved = ::SaveDC(dc);
  if (!saved)
    return;
  // The native client remains responsible for text, selection, caret and IME.
  ::ExcludeClipRect(dc, client.left, client.top, client.right, client.bottom);
  if (padding)
    Fill(dc, area, Input());
  RoundedMaterial(dc, area, Scale(10), Input(), Input(), ::GetFocus() == edit ? AccentInk() : Line());
  ::RestoreDC(dc, saved);
}

static LRESULT CALLBACK CenteredEditProcedure(HWND edit, UINT message, WPARAM wParam,
    LPARAM lParam, UINT_PTR id, DWORD_PTR padding)
{
  if (message == WM_NCDESTROY)
    ::RemoveWindowSubclass(edit, CenteredEditProcedure, id);

  const LRESULT result = ::DefSubclassProc(edit, message, wParam, lParam);
  switch (message)
  {
    case WM_NCCALCSIZE:
    {
      // Single-line edits ignore EM_SETRECT. Center their native client area instead.
      RECT &client = wParam ? ((NCCALCSIZE_PARAMS *)lParam)->rgrc[0] : *(RECT *)lParam;
      const HDC dc = ::GetDC(edit);
      if (dc)
      {
        const HFONT font = (HFONT)::SendMessage(edit, WM_GETFONT, 0, 0);
        const HGDIOBJ oldFont = font ? ::SelectObject(dc, font) : NULL;
        TEXTMETRICW metrics;
        if (::GetTextMetricsW(dc, &metrics))
        {
          const LONG spare = MyMax(0L, client.bottom - client.top - metrics.tmHeight - 2);
          const LONG top = spare / 2;
          const LONG bottom = spare - top;
          client.top += top;
          client.bottom -= bottom;
          ::SetWindowSubclass(edit, CenteredEditProcedure, id, MAKELONG(top, bottom));
        }
        if (oldFont)
          ::SelectObject(dc, oldFont);
        ::ReleaseDC(edit, dc);
      }
      return 0;
    }
    case WM_NCPAINT:
      if (const HDC dc = ::GetWindowDC(edit))
      {
        PaintEditPadding(edit, dc, padding);
        PaintEditOutline(edit, dc, padding);
        ::ReleaseDC(edit, dc);
      }
      break;
    case WM_PRINT:
      if (lParam & PRF_NONCLIENT)
      {
        PaintEditPadding(edit, (HDC)wParam, padding);
        PaintEditOutline(edit, (HDC)wParam, padding);
      }
      break;
    case WM_NCHITTEST:
      if (result != HTCLIENT && padding)
      {
        RECT client;
        if (GetEditClientOnScreen(edit, client))
        {
          client.top -= LOWORD(padding);
          client.bottom += HIWORD(padding);
          const POINT p = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
          if (::PtInRect(&client, p))
            return HTCLIENT;
        }
      }
      break;
    case WM_SETFONT:
      RecalculateEditFrame(edit);
      break;
    case WM_ENABLE:
    case EM_SETREADONLY:
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
      ::RedrawWindow(edit, NULL, NULL, RDW_INVALIDATE | RDW_FRAME);
      break;
  }
  return result;
}

static BOOL CALLBACK CenterDialogEdit(HWND control, LPARAM parent)
{
  wchar_t className[16];
  if (::GetParent(control) == (HWND)parent
      && ::GetClassNameW(control, className, ARRAYSIZE(className))
      && ::lstrcmpiW(className, L"Edit") == 0
      && !(::GetWindowLong(control, GWL_STYLE) & ES_MULTILINE))
  {
    const UINT_PTR id = 1;
    DWORD_PTR padding;
    if (!::GetWindowSubclass(control, CenteredEditProcedure, id, &padding)
        && ::SetWindowSubclass(control, CenteredEditProcedure, id, 0))
      RecalculateEditFrame(control);
  }
  return TRUE;
}

void CenterDialogEdits(HWND dialog)
{
  ::EnumChildWindows(dialog, CenterDialogEdit, (LPARAM)dialog);
}

static LRESULT CALLBACK StyleNativeDialog(int code, WPARAM wParam, LPARAM lParam)
{
  if (code == HCBT_ACTIVATE)
  {
    const HWND window = (HWND)wParam;
    wchar_t className[16];
    if (::GetWindowThreadProcessId(window, NULL) == ::GetCurrentThreadId() &&
        ::GetClassNameW(window, className, ARRAYSIZE(className)) &&
        ::lstrcmpW(className, L"#32770") == 0)
      InstallDialogCaption(window);
  }
  return ::CallNextHookEx(NULL, code, wParam, lParam);
}

CDialogCaptionScope::CDialogCaptionScope():
    _hook(::SetWindowsHookExW(WH_CBT, StyleNativeDialog, NULL, ::GetCurrentThreadId())) {}

CDialogCaptionScope::~CDialogCaptionScope()
{
  if (_hook)
    ::UnhookWindowsHookEx(_hook);
}

}
#endif

namespace NWindows {
namespace NControl {

#if defined(PAWZIP_GUI) && !defined(UNDER_CE)
static void DrawPawzipCheck(HDC dc, const RECT &box, bool radio, LRESULT check, bool enabled)
{
  using namespace NPawzipStyle;
  const bool marked = check != BST_UNCHECKED;
  const bool inherited = check == BST_INDETERMINATE;
  const bool filled = enabled && marked && !inherited;
  const COLORREF border = filled ? AccentInk() : Line();
  const int size = (int)(box.right - box.left);
  RoundedMaterial(dc, box, radio ? size : Scale(5),
      filled ? Accent() : Input(), filled ? Accent() : Input(), border);
  if (!marked)
    return;

  const COLORREF ink = filled ? OnAccent() : MutedInk();
  if (radio)
  {
    const COLORREF old = ::SetDCBrushColor(dc, ink);
    const HGDIOBJ brush = ::SelectObject(dc, ::GetStockObject(DC_BRUSH));
    const HGDIOBJ pen = ::SelectObject(dc, ::GetStockObject(NULL_PEN));
    const int inset = size / 4;
    ::Ellipse(dc, box.left + inset, box.top + inset, box.right - inset, box.bottom - inset);
    ::SelectObject(dc, pen);
    ::SelectObject(dc, brush);
    ::SetDCBrushColor(dc, old);
    return;
  }

  HPEN pen = ::CreatePen(PS_SOLID, Scale(2), ink);
  if (!pen)
    return;
  const HGDIOBJ old = ::SelectObject(dc, pen);
  const LONG middle = (box.top + box.bottom) / 2;
  const POINT dash[] = { {box.left + size / 4, middle}, {box.right - size / 4, middle} };
  const POINT tick[] = { {box.left + size / 4, middle}, {box.left + size * 7 / 16, middle + size / 6},
      {box.right - size / 5, middle - size / 5} };
  if (check == BST_INDETERMINATE)
    ::Polyline(dc, dash, Z7_ARRAY_SIZE(dash));
  else
    ::Polyline(dc, tick, Z7_ARRAY_SIZE(tick));
  ::SelectObject(dc, old);
  ::DeleteObject(pen);
}

static int DialogFooterTop(HWND dialog, int clientBottom)
{
  if ((::GetWindowLong(dialog, GWL_STYLE) & WS_CHILD) != 0)
    return clientBottom;

  RECT margin = {0, 0, 0, 12};
  ::MapDialogRect(dialog, &margin);
  const int actionIds[] = { IDOK, IDCANCEL, IDCLOSE, IDCONTINUE, IDYES, IDNO };
  int rowBottom = 0;
  int rowTop = clientBottom;
  for (unsigned i = 0; i < ARRAYSIZE(actionIds); ++i)
  {
    const HWND button = ::GetDlgItem(dialog, actionIds[i]);
    RECT bounds;
    if (!button || !(::GetWindowLong(button, GWL_STYLE) & WS_VISIBLE)
        || !::GetWindowRect(button, &bounds))
      continue;
    ::MapWindowPoints(NULL, dialog, (POINT *)&bounds, 2);
    const int gap = clientBottom - bounds.bottom;
    if (gap < 0 || gap > margin.bottom || bounds.top < 0)
      continue;
    if (bounds.bottom > rowBottom)
    {
      rowBottom = bounds.bottom;
      rowTop = bounds.top;
    }
  }
  if (rowBottom == 0)
    return clientBottom;

  return MyMax(0, rowTop - (clientBottom - rowBottom) - 1);
}

static bool DrawPawzipDialogButton(const NMCUSTOMDRAW &draw)
{
  using namespace NPawzipStyle;
  const HWND button = draw.hdr.hwndFrom;
  wchar_t windowClass[16];
  if (draw.dwDrawStage != CDDS_PREPAINT
      || !::GetClassNameW(button, windowClass, Z7_ARRAY_SIZE(windowClass))
      || ::lstrcmpiW(windowClass, L"Button") != 0)
    return false;

  const LONG style = ::GetWindowLong(button, GWL_STYLE);
  const LONG type = style & 0xf;
  const bool push = type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON;
  const bool radio = type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON;
  const bool check = type == BS_CHECKBOX || type == BS_AUTOCHECKBOX || type == BS_3STATE || type == BS_AUTO3STATE;
  if ((!push && !radio && !check) || (style & (BS_ICON | BS_BITMAP)) != 0)
    return false;
  const int saved = ::SaveDC(draw.hdc);
  if (!saved)
    return false;

  const HWND parent = ::GetParent(button);
  const bool primary = ::GetDlgCtrlID(button) == IDOK || ::GetPropW(button, L"PawzipPrimaryAction") != NULL;
  const bool enabled = ::IsWindowEnabled(button) != FALSE;
  const bool pressed = (draw.uItemState & CDIS_SELECTED) != 0
      || (::SendMessage(button, BM_GETSTATE, 0, 0) & BST_PUSHED) != 0;
  const bool hot = (draw.uItemState & CDIS_HOT) != 0;
  RECT rect = draw.rc;
  RECT focusBounds = rect;
  RECT parentRect;
  ::GetClientRect(parent, &parentRect);
  POINT buttonOrigin = {0, 0};
  ::MapWindowPoints(button, parent, &buttonOrigin, 1);
  const int footerTop = DialogFooterTop(parent, parentRect.bottom) - buttonOrigin.y;
  Fill(draw.hdc, rect, Raised());
  if (footerTop < rect.bottom)
  {
    RECT footer = rect;
    footer.top = MyMax(rect.top, (LONG)footerTop);
    Fill(draw.hdc, footer, Status());
  }
  if (push)
  {
    ::InflateRect(&rect, -1, -Scale(2));
    RECT face = rect;
    // The rounded region excludes its trailing row and column.
    ++face.right;
    ++face.bottom;
    Button(draw.hdc, face, primary, pressed, hot, enabled);
    focusBounds = face;
    ::InflateRect(&rect, -Scale(4), 0);
  }
  else
  {
    const int side = Scale(14);
    const int y = (rect.top + rect.bottom - side) / 2;
    const bool right = (style & BS_LEFTTEXT) != 0;
    const int x = right ? rect.right - side - 1 : rect.left + 1;
    const RECT box = {x, y, x + side, y + side};
    DrawPawzipCheck(draw.hdc, box, radio, ::SendMessage(button, BM_GETCHECK, 0, 0), enabled);
    if (right)
      rect.right = box.left - Scale(5);
    else
      rect.left = box.right + Scale(5);
  }

  wchar_t text[256];
  ::GetWindowTextW(button, text, Z7_ARRAY_SIZE(text));
  const HFONT font = (HFONT)::SendMessage(button, WM_GETFONT, 0, 0);
  if (font)
    ::SelectObject(draw.hdc, font);
  ::SetBkMode(draw.hdc, TRANSPARENT);
  const COLORREF color = ::GetPropW(button, L"PawzipDangerText") ? Danger() : Ink();
  ::SetTextColor(draw.hdc, enabled ? (push && primary ? OnAccent() : color) : MutedInk());
  const LRESULT uiState = ::SendMessage(button, WM_QUERYUISTATE, 0, 0);
  const UINT alignment = push ? DT_CENTER : DT_LEFT;
  const UINT layout = (style & BS_MULTILINE) ? DT_WORDBREAK
      : (DT_VCENTER | DT_SINGLELINE | (push ? DT_END_ELLIPSIS : 0));
  const UINT textFormat = alignment | layout | ((uiState & UISF_HIDEACCEL) ? DT_HIDEPREFIX : 0);
  if (style & BS_MULTILINE)
  {
    RECT textBounds = rect;
    const int textHeight = ::DrawTextW(draw.hdc, text, -1, &textBounds, textFormat | DT_CALCRECT);
    rect.top += MyMax(0L, (rect.bottom - rect.top - textHeight) / 2);
  }
  ::DrawTextW(draw.hdc, text, -1, &rect, textFormat);
  if (::GetFocus() == button && !(uiState & UISF_HIDEFOCUS))
  {
    FocusRing(draw.hdc, focusBounds, push ? Scale(20) : Scale(6));
  }
  ::RestoreDC(draw.hdc, saved);
  return true;
}

static void PaintPawzipDialog(HWND dialog, HDC dc)
{
  using namespace NPawzipStyle;
  RECT rect;
  ::GetClientRect(dialog, &rect);
  Fill(dc, rect, Raised());

  const int footerTop = DialogFooterTop(dialog, rect.bottom);
  if (footerTop < rect.bottom)
  {
    RECT footer = rect;
    footer.top = footerTop;
    Fill(dc, footer, Status());
    footer.bottom = footer.top + 1;
    Fill(dc, footer, Line());
  }
}

static void PaintGroupFrame(HWND control, HDC dc)
{
  using namespace NPawzipStyle;
  RECT area;
  ::GetClientRect(control, &area);
  const int saved = ::SaveDC(dc);
  if (!saved)
    return;
  const HFONT font = (HFONT)::SendMessage(control, WM_GETFONT, 0, 0);
  if (font)
    ::SelectObject(dc, font);
  wchar_t label[192] = {};
  const int length = ::GetWindowTextW(control, label, Z7_ARRAY_SIZE(label));
  RECT text = {Scale(9), 0, area.right - Scale(9), area.bottom};
  ::DrawTextW(dc, label, length, &text, DT_SINGLELINE | DT_CALCRECT);
  text.right = MyMin(text.right, area.right - Scale(8));
  ::SelectObject(dc, ::GetStockObject(NULL_BRUSH));
  ::SelectObject(dc, ::GetStockObject(DC_PEN));
  ::SetDCPenColor(dc, Line());
  const int top = text.bottom / 2;
  ::RoundRect(dc, area.left, top, area.right, area.bottom, Scale(8), Scale(8));
  if (length && text.right > text.left)
  {
    RECT notch = text;
    ::InflateRect(&notch, Scale(3), 0);
    Fill(dc, notch, Raised());
    ::SetBkMode(dc, TRANSPARENT);
    ::SetTextColor(dc, ::IsWindowEnabled(control) ? Ink() : MutedInk());
    ::DrawTextW(dc, label, length, &text, DT_SINGLELINE | DT_END_ELLIPSIS |
        ((::SendMessage(control, WM_QUERYUISTATE, 0, 0) & UISF_HIDEACCEL) ? DT_HIDEPREFIX : 0));
  }
  ::RestoreDC(dc, saved);
}

static LRESULT CALLBACK GroupFrameProcedure(HWND window, UINT message, WPARAM wParam,
    LPARAM lParam, UINT_PTR id, DWORD_PTR)
{
  if (message == WM_NCDESTROY)
    ::RemoveWindowSubclass(window, GroupFrameProcedure, id);
  if (!NPawzipStyle::IsHighContrast())
  {
    if (message == WM_ERASEBKGND)
      return 1;
    if (message == WM_PAINT || message == WM_PRINTCLIENT)
    {
      PAINTSTRUCT paint;
      const HDC dc = message == WM_PAINT ? ::BeginPaint(window, &paint) : (HDC)wParam;
      if (dc)
        PaintGroupFrame(window, dc);
      if (message == WM_PAINT)
        ::EndPaint(window, &paint);
      return 0;
    }
  }
  return ::DefSubclassProc(window, message, wParam, lParam);
}

static LRESULT DrawDialogListHeader(NMCUSTOMDRAW &draw)
{
  using namespace NPawzipStyle;
  if (draw.dwDrawStage == CDDS_PREPAINT)
    return CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT;
  if (draw.dwDrawStage == CDDS_POSTPAINT)
  {
    const HWND header = draw.hdr.hwndFrom;
    RECT remaining;
    ::GetClientRect(header, &remaining);
    const int count = Header_GetItemCount(header);
    for (int index = 0; index < count; ++index)
    {
      RECT cell;
      if (Header_GetItemRect(header, index, &cell))
        remaining.left = MyMax(remaining.left, cell.right);
    }
    if (remaining.left < remaining.right)
      Fill(draw.hdc, remaining, Header());
    return CDRF_DODEFAULT;
  }
  if (draw.dwDrawStage != CDDS_ITEMPREPAINT)
    return CDRF_DODEFAULT;

  wchar_t label[192] = {};
  HDITEMW column = {};
  column.mask = HDI_TEXT | HDI_FORMAT;
  column.pszText = label;
  column.cchTextMax = Z7_ARRAY_SIZE(label);
  ::SendMessageW(draw.hdr.hwndFrom, HDM_GETITEMW, draw.dwItemSpec, (LPARAM)&column);
  const int saved = ::SaveDC(draw.hdc);
  if (!saved)
    return CDRF_DODEFAULT;
  const bool hot = (draw.uItemState & CDIS_HOT) != 0;
  Fill(draw.hdc, draw.rc, hot ? Blend(Header(), Ink(), 8) : Header());
  RECT line = {draw.rc.right - 1, draw.rc.top + Scale(4), draw.rc.right, draw.rc.bottom - Scale(4)};
  Fill(draw.hdc, line, Line());
  RECT text = draw.rc;
  ::InflateRect(&text, -Scale(6), 0);
  const HFONT font = (HFONT)::SendMessage(draw.hdr.hwndFrom, WM_GETFONT, 0, 0);
  if (font)
    ::SelectObject(draw.hdc, font);
  ::SetBkMode(draw.hdc, TRANSPARENT);
  ::SetTextColor(draw.hdc, Ink());
  const UINT align = (column.fmt & HDF_RIGHT) ? DT_RIGHT : (column.fmt & HDF_CENTER) ? DT_CENTER : DT_LEFT;
  ::DrawTextW(draw.hdc, label, -1, &text, align | DT_NOPREFIX | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
  ::RestoreDC(draw.hdc, saved);
  return CDRF_SKIPDEFAULT;
}

static LRESULT CALLBACK DialogListViewProcedure(HWND window, UINT message, WPARAM wParam,
    LPARAM lParam, UINT_PTR id, DWORD_PTR)
{
  if (message == WM_NCDESTROY)
    ::RemoveWindowSubclass(window, DialogListViewProcedure, id);
  if (message == WM_NOTIFY && lParam && !NPawzipStyle::IsHighContrast())
  {
    NMHDR &notify = *(NMHDR *)lParam;
    if (notify.hwndFrom == ListView_GetHeader(window) && notify.code == (UINT)NM_CUSTOMDRAW)
      return DrawDialogListHeader(*(NMCUSTOMDRAW *)lParam);
  }
  return ::DefSubclassProc(window, message, wParam, lParam);
}

static void PaintDialogCombo(HWND window, HDC dc)
{
  using namespace NPawzipStyle;
  RECT area;
  ::GetClientRect(window, &area);
  COMBOBOXINFO info = {};
  info.cbSize = sizeof(info);
  if (!::GetComboBoxInfo(window, &info))
    return;
  const HWND focused = ::GetFocus();
  const bool active = focused == window || (focused && ::IsChild(window, focused));
  const bool editable = (::GetWindowLong(window, GWL_STYLE) & 3) != CBS_DROPDOWNLIST;
  const int saved = ::SaveDC(dc);
  if (!saved)
    return;
  if (editable && info.hwndItem && info.hwndItem != window)
  {
    RECT edit;
    ::GetWindowRect(info.hwndItem, &edit);
    ::MapWindowPoints(NULL, window, (POINT *)&edit, 2);
    ::ExcludeClipRect(dc, edit.left, edit.top, edit.right, edit.bottom);
  }
  Fill(dc, area, Raised());
  RoundedMaterial(dc, area, Scale(12), Input(), Input(), active ? AccentInk() : Line());
  const int x = info.rcButton.left + RECT_SIZE_X(info.rcButton) / 2;
  const int y = (area.top + area.bottom) / 2;
  const int size = Scale(3);
  const int direction = ::SendMessage(window, CB_GETDROPPEDSTATE, 0, 0) ? -1 : 1;
  const COLORREF ink = ::IsWindowEnabled(window) ? Ink() : MutedInk();
  ::SelectObject(dc, ::GetStockObject(DC_PEN));
  ::SetDCPenColor(dc, ink);
  ::MoveToEx(dc, x - size, y - direction * size / 2, NULL);
  ::LineTo(dc, x, y + direction * size / 2);
  ::LineTo(dc, x + size + 1, y - direction * (size / 2 + 1));

  if (!editable)
  {
    UString title;
    NWindows::CWindow(window).GetText(title);
    const HFONT font = (HFONT)::SendMessage(window, WM_GETFONT, 0, 0);
    if (font)
      ::SelectObject(dc, font);
    ::SetBkMode(dc, TRANSPARENT);
    ::SetTextColor(dc, ink);
    RECT label = {area.left + Scale(7), area.top, info.rcButton.left - Scale(4), area.bottom};
    ::DrawTextW(dc, title, -1, &label, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
  }
  ::RestoreDC(dc, saved);
}

static LRESULT CALLBACK DialogComboProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
    UINT_PTR id, DWORD_PTR)
{
  if (message == WM_NCDESTROY)
    ::RemoveWindowSubclass(window, DialogComboProcedure, id);
  if ((message == WM_PAINT || message == WM_PRINTCLIENT) && !NPawzipStyle::IsHighContrast())
  {
    PAINTSTRUCT paint;
    const HDC dc = message == WM_PAINT ? ::BeginPaint(window, &paint) : (HDC)wParam;
    if (dc)
      PaintDialogCombo(window, dc);
    if (message == WM_PAINT)
      ::EndPaint(window, &paint);
    return 0;
  }
  const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
  if (message == CB_SETCURSEL || message == CB_SHOWDROPDOWN || message == WM_SETFOCUS
      || message == WM_KILLFOCUS || message == WM_ENABLE || message == WM_COMMAND
      || message == WM_KEYDOWN || message == WM_LBUTTONUP)
    ::InvalidateRect(window, NULL, FALSE);
  return result;
}

static BOOL CALLBACK ApplyCrateDialogInputTheme(HWND control, LPARAM)
{
  using namespace NPawzipStyle;
  wchar_t className[24];
  if (!::GetClassNameW(control, className, ARRAYSIZE(className)))
    return TRUE;
  if (::lstrcmpiW(className, L"ComboBox") == 0 || ::lstrcmpiW(className, L"Edit") == 0
      || ::lstrcmpiW(className, L"ListBox") == 0)
  {
    ApplyInputTheme(control);
    if (::lstrcmpiW(className, L"ComboBox") == 0)
    {
      const LONG style = ::GetWindowLong(control, GWL_STYLE);
      if ((style & 3) != CBS_SIMPLE && !(style & (CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE)))
        ::SetWindowSubclass(control, DialogComboProcedure, 1, 0);
    }
    if (::lstrcmpiW(className, L"ListBox") == 0)
      InstallScrollbars(control, kScrollListBox, kScrollRaised);
  }
  else if (::lstrcmpiW(className, L"Button") == 0
      && (::GetWindowLong(control, GWL_STYLE) & BS_TYPEMASK) == BS_GROUPBOX)
    ::SetWindowSubclass(control, GroupFrameProcedure, 1, 0);
  else if (::lstrcmpiW(className, WC_LISTVIEWW) == 0)
  {
    const bool contrast = IsHighContrast();
    const COLORREF surface = contrast ? ::GetSysColor(COLOR_WINDOW) : Workspace();
    ApplyInputTheme(control);
    ListView_SetBkColor(control, surface);
    ListView_SetTextBkColor(control, surface);
    ListView_SetTextColor(control, contrast ? ::GetSysColor(COLOR_WINDOWTEXT) : Ink());
    ::SetWindowSubclass(control, DialogListViewProcedure, 1, 0);
    InstallScrollbars(control, kScrollList, kScrollWorkspace);
  }
  return TRUE;
}

static INT_PTR ProcessPawzipMaterial(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
{
  if (message != WM_ERASEBKGND && message != WM_CTLCOLORSTATIC && message != WM_NOTIFY
      && message != WM_INITDIALOG && message != WM_SETTINGCHANGE
      && message != WM_CTLCOLOREDIT && message != WM_CTLCOLORLISTBOX && message != WM_CTLCOLORDLG)
    return 0;
  if (message == WM_INITDIALOG || message == WM_SETTINGCHANGE)
  {
    if ((::GetWindowLong(dialog, GWL_STYLE) & WS_CHILD) == 0)
      NPawzipStyle::ApplyFrame(dialog);
    ::EnumChildWindows(dialog, ApplyCrateDialogInputTheme, 0);
    return 0;
  }
  if (NPawzipStyle::IsHighContrast())
    return 0;
  if (message == WM_ERASEBKGND)
  {
    PaintPawzipDialog(dialog, (HDC)wParam);
    return TRUE;
  }
  if (message == WM_CTLCOLOREDIT || message == WM_CTLCOLORLISTBOX)
  {
    ::SetTextColor((HDC)wParam, NPawzipStyle::Ink());
    ::SetBkColor((HDC)wParam, NPawzipStyle::Input());
    return (INT_PTR)NPawzipStyle::InputBrush();
  }
  if (message == WM_CTLCOLORDLG)
  {
    ::SetDCBrushColor((HDC)wParam, NPawzipStyle::Raised());
    return (INT_PTR)::GetStockObject(DC_BRUSH);
  }
  if (message == WM_CTLCOLORSTATIC)
  {
    wchar_t windowClass[16];
    if (!::GetClassNameW((HWND)lParam, windowClass, Z7_ARRAY_SIZE(windowClass)))
      return 0;
    if (::lstrcmpiW(windowClass, L"Edit") == 0)
    {
      ::SetTextColor((HDC)wParam, ::IsWindowEnabled((HWND)lParam) ? NPawzipStyle::Ink() : NPawzipStyle::MutedInk());
      ::SetBkColor((HDC)wParam, NPawzipStyle::Input());
      return (INT_PTR)NPawzipStyle::InputBrush();
    }
    if (::lstrcmpiW(windowClass, L"Static") == 0)
    {
      ::SetBkMode((HDC)wParam, TRANSPARENT);
      ::SetTextColor((HDC)wParam, ::IsWindowEnabled((HWND)lParam)
          ? (::GetPropW((HWND)lParam, L"PawzipAccentText") ? NPawzipStyle::AccentInk() : NPawzipStyle::Ink())
          : NPawzipStyle::MutedInk());
      const HWND label = (HWND)lParam;
      const LONG type = ::GetWindowLong(label, GWL_STYLE) & SS_TYPEMASK;
      if (type == SS_LEFT || type == SS_CENTER || type == SS_RIGHT || type == SS_LEFTNOWORDWRAP)
      {
        RECT client, bounds;
        if (::GetClientRect(dialog, &client) && ::GetWindowRect(label, &bounds))
        {
          ::MapWindowPoints(NULL, dialog, (POINT *)&bounds, 2);
          const int footer = DialogFooterTop(dialog, client.bottom);
          if (bounds.bottom <= footer || (bounds.top > footer && bounds.bottom <= client.bottom))
          {
            const COLORREF background = bounds.bottom <= footer ? NPawzipStyle::Raised() : NPawzipStyle::Status();
            ::SetBkColor((HDC)wParam, background);
            ::SetDCBrushColor((HDC)wParam, background);
            return (INT_PTR)::GetStockObject(DC_BRUSH);
          }
        }
      }
      return (INT_PTR)::GetStockObject(NULL_BRUSH);
    }
  }
  if (message == WM_NOTIFY && lParam != 0)
  {
    const NMCUSTOMDRAW &draw = *(const NMCUSTOMDRAW *)lParam;
    if (draw.hdr.code == (UINT)NM_CUSTOMDRAW && DrawPawzipDialogButton(draw))
    {
      ::SetWindowLongPtr(dialog, DWLP_MSGRESULT, CDRF_SKIPDEFAULT);
      return TRUE;
    }
  }
  return 0;
}
static bool DrawPropertyTab(const DRAWITEMSTRUCT &draw, HWND tabs)
{
  if (draw.hwndItem != tabs || draw.CtlType != ODT_TAB || draw.itemID == (UINT)-1
      || NPawzipStyle::IsHighContrast())
    return false;
  using namespace NPawzipStyle;
  const int saved = ::SaveDC(draw.hDC);
  if (!saved)
    return false;
  const bool selected = (int)draw.itemID == TabCtrl_GetCurSel(tabs);
  const RECT area = draw.rcItem;
  Fill(draw.hDC, area, Raised());
  RECT body = area;
  ::InflateRect(&body, -Scale(2), -Scale(2));
  if (selected)
    RoundedMaterial(draw.hDC, body, Scale(7), Selection(), Selection(), Line());
  if (::GetFocus() == tabs && (draw.itemState & ODS_FOCUS)
      && !(::SendMessage(tabs, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS))
    FocusRing(draw.hDC, body);

  wchar_t title[160] = {};
  TCITEMW item = {};
  item.mask = TCIF_TEXT;
  item.pszText = title;
  item.cchTextMax = Z7_ARRAY_SIZE(title);
  ::SendMessageW(tabs, TCM_GETITEMW, draw.itemID, (LPARAM)&item);
  const HFONT font = (HFONT)::SendMessage(tabs, WM_GETFONT, 0, 0);
  if (font)
    ::SelectObject(draw.hDC, font);
  ::SetBkMode(draw.hDC, TRANSPARENT);
  ::SetTextColor(draw.hDC, selected ? AccentInk() : Ink());
  ::InflateRect(&body, -Scale(5), 0);
  ::DrawTextW(draw.hDC, title, -1, &body,
      DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
  ::RestoreDC(draw.hDC, saved);
  return true;
}

static void PaintPropertyTabs(HWND tabs, HDC dc)
{
  using namespace NPawzipStyle;
  RECT area, last;
  ::GetClientRect(tabs, &area);
  const int count = TabCtrl_GetItemCount(tabs);
  if (count <= 0 || !TabCtrl_GetItemRect(tabs, count - 1, &last))
    return;
  RECT strip = area;
  strip.bottom = last.bottom + 2;
  Fill(dc, strip, Raised());
  const RECT bottom = {area.left, area.bottom - 1, area.right, area.bottom};
  const RECT left = {area.left, strip.bottom, area.left + 1, area.bottom};
  const RECT right = {area.right - 1, strip.bottom, area.right, area.bottom};
  Fill(dc, bottom, Line());
  Fill(dc, left, Line());
  Fill(dc, right, Line());
  for (int index = 0; index < count; ++index)
  {
    DRAWITEMSTRUCT draw = {};
    draw.CtlType = ODT_TAB;
    draw.itemID = index;
    draw.hwndItem = tabs;
    draw.hDC = dc;
    draw.itemState = TabCtrl_GetCurFocus(tabs) == index ? ODS_FOCUS : 0;
    if (TabCtrl_GetItemRect(tabs, index, &draw.rcItem))
      DrawPropertyTab(draw, tabs);
  }
}

static LRESULT CALLBACK PropertyTabsProcedure(HWND window, UINT message, WPARAM wParam,
    LPARAM lParam, UINT_PTR id, DWORD_PTR)
{
  if (message == WM_NCDESTROY)
    ::RemoveWindowSubclass(window, PropertyTabsProcedure, id);
  if (!NPawzipStyle::IsHighContrast())
  {
    if (message == WM_ERASEBKGND)
      return 1;
    if (message == WM_PAINT || message == WM_PRINTCLIENT)
    {
      PAINTSTRUCT paint;
      const HDC dc = message == WM_PAINT ? ::BeginPaint(window, &paint) : (HDC)wParam;
      if (dc)
        PaintPropertyTabs(window, dc);
      if (message == WM_PAINT)
        ::EndPaint(window, &paint);
      return 0;
    }
  }
  return ::DefSubclassProc(window, message, wParam, lParam);
}

static void StylePropertyTabs(HWND tabs)
{
  using namespace NPawzipStyle;
  const LONG_PTR style = ::GetWindowLongPtr(tabs, GWL_STYLE);
  const LONG_PTR visual = TCS_OWNERDRAWFIXED;
  const LONG_PTR desired = IsHighContrast() ? style & ~visual : style | visual;
  if (style != desired)
    ::SetWindowLongPtr(tabs, GWL_STYLE, desired);
  int minimum = -1;
  if (!IsHighContrast())
  {
    RECT area;
    const int count = TabCtrl_GetItemCount(tabs);
    if (count > 0 && ::GetClientRect(tabs, &area))
      minimum = MyMin(Scale(75), ((int)(area.right - area.left) - Scale(16)) / count);
  }
  ::SendMessage(tabs, TCM_SETMINTABWIDTH, 0, minimum);
  ::RedrawWindow(tabs, NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME);
}

static LRESULT CALLBACK PropertyMaterialProcedure(HWND window, UINT message, WPARAM wParam,
    LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
  if (message == WM_NCDESTROY)
    ::RemoveWindowSubclass(window, PropertyMaterialProcedure, id);
  const HWND tabs = (HWND)data;
  if (tabs && (message == WM_SETTINGCHANGE || message == WM_THEMECHANGED))
    StylePropertyTabs(tabs);
  if (message == WM_DRAWITEM && lParam && DrawPropertyTab(*(const DRAWITEMSTRUCT *)lParam, tabs))
    return TRUE;
  const INT_PTR material = ProcessPawzipMaterial(window, message, wParam, lParam);
  if (material)
    return message == WM_NOTIFY ? ::GetWindowLongPtr(window, DWLP_MSGRESULT) : material;
  return ::DefSubclassProc(window, message, wParam, lParam);
}

static void InstallPropertyMaterial(HWND window, HWND tabs)
{
  if (::SetWindowSubclass(window, PropertyMaterialProcedure, 1, (DWORD_PTR)tabs))
  {
    if (tabs)
    {
      ::SetWindowSubclass(tabs, PropertyTabsProcedure, 1, 0);
      StylePropertyTabs(tabs);
    }
    ProcessPawzipMaterial(window, WM_INITDIALOG, 0, 0);
  }
}
#endif

static
#ifdef Z7_OLD_WIN_SDK
  BOOL
#else
  INT_PTR
#endif
APIENTRY
DialogProcedure(HWND dialogHWND, UINT message, WPARAM wParam, LPARAM lParam)
{
  CWindow tempDialog(dialogHWND);
  if (message == WM_INITDIALOG)
    tempDialog.SetUserDataLongPtr(lParam);
  CDialog *dialog = (CDialog *)(tempDialog.GetUserDataLongPtr());
  if (dialog == NULL)
    return FALSE;
  if (message == WM_INITDIALOG)
    dialog->Attach(dialogHWND);

  #if defined(PAWZIP_GUI) && !defined(UNDER_CE)
  const INT_PTR materialResult = ProcessPawzipMaterial(dialogHWND, message, wParam, lParam);
  if (materialResult)
    return materialResult;
  #endif
  /* MSDN: The dialog box procedure should return
       TRUE  - if it processed the message
       FALSE - if it did not process the message
     If the dialog box procedure returns FALSE,
     the dialog manager performs the default dialog operation in response to the message.
  */

  try
  {
    const BOOL handled = BoolToBOOL(dialog->OnMessage(message, wParam, lParam));
    #if defined(PAWZIP_GUI) && !defined(UNDER_CE)
    if (message == WM_INITDIALOG && ::IsWindow(dialogHWND))
    {
      NPawzipStyle::CenterDialogEdits(dialogHWND);
      NPawzipStyle::InstallDialogCaption(dialogHWND);
    }
    #endif
    return handled;
  }
  catch(...) { return TRUE; }
}

bool CDialog::OnMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
  switch (message)
  {
    case WM_INITDIALOG: return OnInit();
    case WM_COMMAND: return OnCommand(HIWORD(wParam), LOWORD(wParam), lParam);
    case WM_NOTIFY: return OnNotify((UINT)wParam, (LPNMHDR) lParam);
    case WM_TIMER: return OnTimer(wParam, lParam);
    case WM_SIZE: return OnSize(wParam, LOWORD(lParam), HIWORD(lParam));
    case WM_DESTROY: return OnDestroy();
    case WM_HELP: OnHelp(); return true;
    /*
        OnHelp(
          #ifdef UNDER_CE
          (void *)
          #else
          (LPHELPINFO)
          #endif
          lParam);
        return true;
    */
    default: return false;
  }
}

/*
bool CDialog::OnCommand2(WPARAM wParam, LPARAM lParam)
{
  return OnCommand(HIWORD(wParam), LOWORD(wParam), lParam);
}
*/

bool CDialog::OnCommand(unsigned code, unsigned itemID, LPARAM lParam)
{
  if (code == BN_CLICKED)
    return OnButtonClicked(itemID, (HWND)lParam);
  return false;
}

bool CDialog::OnButtonClicked(unsigned buttonID, HWND /* buttonHWND */)
{
  switch (buttonID)
  {
    case IDOK: OnOK(); break;
    case IDCANCEL: OnCancel(); break;
    case IDCLOSE: OnClose(); break;
    case IDCONTINUE: OnContinue(); break;
    case IDHELP: OnHelp(); break;
    default: return false;
  }
  return true;
}

#ifndef UNDER_CE
/* in win2000/win98 : monitor functions are supported.
   We need dynamic linking, if we want nt4/win95 support in program.
   Even if we compile the code with low (WINVER) value, we still
   want to use monitor functions. So we declare missing functions here */
// #if (WINVER < 0x0500)
#ifndef MONITOR_DEFAULTTOPRIMARY
extern "C" {
DECLARE_HANDLE(HMONITOR);
#define MONITOR_DEFAULTTOPRIMARY    0x00000001
typedef struct tagMONITORINFO
{
    DWORD   cbSize;
    RECT    rcMonitor;
    RECT    rcWork;
    DWORD   dwFlags;
} MONITORINFO, *LPMONITORINFO;
WINUSERAPI HMONITOR WINAPI MonitorFromWindow(HWND hwnd, DWORD dwFlags);
WINUSERAPI BOOL WINAPI GetMonitorInfoA(HMONITOR hMonitor, LPMONITORINFO lpmi);
}
#endif
#endif

static bool GetWorkAreaRect(RECT *rect, HWND hwnd)
{
  if (hwnd)
  {
    #ifndef UNDER_CE
    /* MonitorFromWindow() is supported in Win2000+
       MonitorFromWindow() : retrieves a handle to the display monitor that has the
         largest area of intersection with the bounding rectangle of a specified window.
       dwFlags: Determines the function's return value if the window does not intersect any display monitor.
         MONITOR_DEFAULTTONEAREST : Returns display that is nearest to the window.
         MONITOR_DEFAULTTONULL    : Returns NULL.
         MONITOR_DEFAULTTOPRIMARY : Returns the primary display monitor.
    */
    const HMONITOR hmon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY);
    if (hmon)
    {
      MONITORINFO mi;
      memset(&mi, 0, sizeof(mi));
      mi.cbSize = sizeof(mi);
      if (GetMonitorInfoA(hmon, &mi))
      {
        *rect = mi.rcWork;
        return true;
      }
    }
    #endif
  }

  /* Retrieves the size of the work area on the primary display monitor.
     The work area is the portion of the screen not obscured
     by the system taskbar or by application desktop toolbars.
     Any DPI virtualization mode of the caller has no effect on this output. */

  return BOOLToBool(::SystemParametersInfo(SPI_GETWORKAREA, 0, rect, 0));
}


bool IsDialogSizeOK(int xSize, int ySize, HWND hwnd)
{
  // it returns for system font. Real font uses another values
  const LONG v = GetDialogBaseUnits();
  const int x = LOWORD(v);
  const int y = HIWORD(v);

  RECT rect;
  GetWorkAreaRect(&rect, hwnd);
  const int wx = RECT_SIZE_X(rect);
  const int wy = RECT_SIZE_Y(rect);
  return
    xSize / 4 * x <= wx &&
    ySize / 8 * y <= wy;
}

bool CDialog::GetMargins(int margin, int &x, int &y)
{
  x = margin;
  y = margin;
  RECT rect;
  rect.left = 0;
  rect.top = 0;
  rect.right = margin;
  rect.bottom = margin;
  if (!MapRect(&rect))
    return false;
  x = rect.right - rect.left;
  y = rect.bottom - rect.top;
  return true;
}

int CDialog::Units_To_Pixels_X(int units)
{
  RECT rect;
  rect.left = 0;
  rect.top = 0;
  rect.right = units;
  rect.bottom = units;
  if (!MapRect(&rect))
    return units * 3 / 2;
  return rect.right - rect.left;
}

bool CDialog::GetItemSizes(unsigned id, int &x, int &y)
{
  RECT rect;
  if (!::GetWindowRect(GetItem(id), &rect))
    return false;
  x = RECT_SIZE_X(rect);
  y = RECT_SIZE_Y(rect);
  return true;
}

void CDialog::GetClientRectOfItem(unsigned id, RECT &rect)
{
  ::GetWindowRect(GetItem(id), &rect);
  ScreenToClient(&rect);
}

bool CDialog::MoveItem(unsigned id, int x, int y, int width, int height, bool repaint)
{
  return BOOLToBool(::MoveWindow(GetItem(id), x, y, width, height, BoolToBOOL(repaint)));
}


/*
typedef BOOL (WINAPI * Func_DwmGetWindowAttribute)(
    HWND hwnd, DWORD dwAttribute, PVOID pvAttribute, DWORD cbAttribute);

static bool GetWindowsRect_DWM(HWND hwnd, RECT *rect)
{
  // dll load and free is too slow : 300 calls in second.
  NDLL::CLibrary dll;
  if (!dll.Load(FTEXT("dwmapi.dll")))
    return false;
  Func_DwmGetWindowAttribute f = (Func_DwmGetWindowAttribute)dll.GetProc("DwmGetWindowAttribute" );
  if (f)
  {
    #define MY__DWMWA_EXTENDED_FRAME_BOUNDS 9
    // 30000 per second
    RECT r;
    if (f(hwnd, MY__DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(RECT)) == S_OK)
    {
      *rect = r;
      return true;
    }
  }
  return false;
}
*/


static bool IsRect_Small_Inside_Big(const RECT &sm, const RECT &big)
{
  return sm.left   >= big.left
      && sm.right  <= big.right
      && sm.top    >= big.top
      && sm.bottom <= big.bottom;
}


static bool AreRectsOverlapped(const RECT &r1, const RECT &r2)
{
  return r1.left   < r2.right
      && r1.right  > r2.left
      && r1.top    < r2.bottom
      && r1.bottom > r2.top;
}


static bool AreRectsEqual(const RECT &r1, const RECT &r2)
{
  return r1.left   == r2.left
      && r1.right  == r2.right
      && r1.top    == r2.top
      && r1.bottom == r2.bottom;
}


void CDialog::NormalizeSize(bool fullNormalize)
{
  RECT workRect;
  if (!GetWorkAreaRect(&workRect, *this))
    return;
  RECT rect;
  if (!GetWindowRect(&rect))
    return;
  int xs = RECT_SIZE_X(rect);
  int ys = RECT_SIZE_Y(rect);

  // we don't want to change size using workRect, if window is outside of WorkArea
  if (!AreRectsOverlapped(rect, workRect))
    return;

  /* here rect and workRect are overlapped, but it can be false
     overlapping of small shadow when window in another display. */

  const int xsW = RECT_SIZE_X(workRect);
  const int ysW = RECT_SIZE_Y(workRect);
  if (xs <= xsW && ys <= ysW)
    return; // size of window is OK
  if (fullNormalize)
  {
    Show(SW_SHOWMAXIMIZED);
    return;
  }
  int x = workRect.left;
  int y = workRect.top;
  if (xs < xsW)  x += (xsW - xs) / 2;  else xs = xsW;
  if (ys < ysW)  y += (ysW - ys) / 2;  else ys = ysW;
  Move(x, y, xs, ys, true);
}


void CDialog::NormalizePosition()
{
  RECT workRect;
  if (!GetWorkAreaRect(&workRect, *this))
    return;

  RECT rect2 = workRect;
  bool useWorkArea = true;
  const HWND parentHWND = GetParent();

  if (parentHWND)
  {
    RECT workRectParent;
    if (!GetWorkAreaRect(&workRectParent, parentHWND))
      return;

    // if windows are in different monitors, we use only workArea of current window

    if (AreRectsEqual(workRectParent, workRect))
    {
      // RECT rect3; if (GetWindowsRect_DWM(parentHWND, &rect3)) {}
      CWindow wnd(parentHWND);
      if (wnd.GetWindowRect(&rect2))
      {
        // it's same monitor. So we try to use parentHWND rect.
        /* we don't want to change position, if parent window is not inside work area.
           In Win10 : parent window rect is 8 pixels larger for each corner than window size for shadow.
           In maximize mode : window is outside of workRect.
           if parent window is inside workRect, we will use parent window instead of workRect */
        if (IsRect_Small_Inside_Big(rect2, workRect))
          useWorkArea = false;
      }
    }
  }

  RECT rect;
  if (!GetWindowRect(&rect))
    return;

  if (useWorkArea)
  {
    // we don't want to move window, if it's already inside.
    if (IsRect_Small_Inside_Big(rect, workRect))
      return;
    // we don't want to move window, if it's outside of workArea
    if (!AreRectsOverlapped(rect, workRect))
      return;
    rect2 = workRect;
  }

  {
    const int xs = RECT_SIZE_X(rect);
    const int ys = RECT_SIZE_Y(rect);
    const int xs2 = RECT_SIZE_X(rect2);
    const int ys2 = RECT_SIZE_Y(rect2);
    // we don't want to change position if parent is smaller.
    if (xs <= xs2 && ys <= ys2)
    {
      const int x = rect2.left + (xs2 - xs) / 2;
      const int y = rect2.top  + (ys2 - ys) / 2;

      if (x != rect.left || y != rect.top)
        Move(x, y, xs, ys, true);
      // SetWindowPos(*this, HWND_TOP, x, y, 0, 0, SWP_NOSIZE);
      return;
    }
  }
}



bool CModelessDialog::Create(LPCTSTR templateName, HWND parentWindow)
{
  const HWND aHWND = CreateDialogParam(g_hInstance, templateName, parentWindow, DialogProcedure, (LPARAM)this);
  if (!aHWND)
    return false;
  Attach(aHWND);
  return true;
}

INT_PTR CModalDialog::Create(LPCTSTR templateName, HWND parentWindow)
{
  return DialogBoxParam(g_hInstance, templateName, parentWindow, DialogProcedure, (LPARAM)this);
}

#ifndef _UNICODE

bool CModelessDialog::Create(LPCWSTR templateName, HWND parentWindow)
{
  HWND aHWND;
  if (g_IsNT)
    aHWND = CreateDialogParamW(g_hInstance, templateName, parentWindow, DialogProcedure, (LPARAM)this);
  else
  {
    AString name;
    LPCSTR templateNameA;
    if (IS_INTRESOURCE(templateName))
      templateNameA = (LPCSTR)templateName;
    else
    {
      name = GetSystemString(templateName);
      templateNameA = name;
    }
    aHWND = CreateDialogParamA(g_hInstance, templateNameA, parentWindow, DialogProcedure, (LPARAM)this);
  }
  if (aHWND == 0)
    return false;
  Attach(aHWND);
  return true;
}

INT_PTR CModalDialog::Create(LPCWSTR templateName, HWND parentWindow)
{
  if (g_IsNT)
    return DialogBoxParamW(g_hInstance, templateName, parentWindow, DialogProcedure, (LPARAM)this);
  AString name;
  LPCSTR templateNameA;
  if (IS_INTRESOURCE(templateName))
    templateNameA = (LPCSTR)templateName;
  else
  {
    name = GetSystemString(templateName);
    templateNameA = name;
  }
  return DialogBoxParamA(g_hInstance, templateNameA, parentWindow, DialogProcedure, (LPARAM)this);
}
#endif

}}

#if defined(PAWZIP_GUI) && !defined(UNDER_CE)
void NPawzipStyle::InstallPropertySheetMaterial(HWND window)
{
  const HWND tabs = (HWND)::SendMessage(window, PSM_GETTABCONTROL, 0, 0);
  NWindows::NControl::InstallPropertyMaterial(window, tabs);
}

void NPawzipStyle::InstallPropertyPageMaterial(HWND window)
{
  NWindows::NControl::InstallPropertyMaterial(window, NULL);
}
#endif
