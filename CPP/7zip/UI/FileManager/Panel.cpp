// Panel.cpp

#include "StdAfx.h"
#include "AtmosphericGlass.h"
#include "../Common/ExtractingFilePath.h"
#include "../Common/ProductName.h"

#include <windowsx.h>

#include "../../../Common/IntToString.h"
#include "../../../Common/StringConvert.h"

#include "../../../Windows/ErrorMsg.h"
#include "../../../Windows/FileName.h"
#include "../../../Windows/PropVariant.h"
#include "../../../Windows/Thread.h"

#include "../../PropID.h"

#include "resource.h"
#include "../GUI/ExtractRes.h"

#include "../Common/ArchiveName.h"
#include "../Common/CompressCall.h"
#include "../Common/ZipRegistry.h"

#include "../Agent/IFolderArchive.h"

#include "App.h"
#include "../../../Windows/Control/PawzipScrollbars.h"
#include "../../../Windows/Control/PawzipStyle.h"
#include "ExtractCallback.h"
#include "FSFolder.h"
#include "FormatUtils.h"
#include "LangUtils.h"
#include "Panel.h"
#include "RootFolder.h"
#include "ToolbarGlyphs.h"

#include "PropertyNameRes.h"

using namespace NWindows;
using namespace NControl;

#ifndef _UNICODE
extern bool g_IsNT;
#endif

static const UINT_PTR kTimerID = 1;
static const UINT kTimerElapse = 1000;

static DWORD kStyles[4] = { LVS_ICON, LVS_SMALLICON, LVS_LIST, LVS_REPORT };

// static const int kCreateFolderID = 101;

extern HINSTANCE g_hInstance;

void CPanel::ReleasePanel()
{
  Disable_Processing_Timer_Notify_StatusBar();
  // It's for unloading COM dll's: don't change it.
  CloseOpenFolders();
  _sevenZipContextMenu.Release();
  _systemContextMenu.Release();
}

CPanel::~CPanel()
{
  CloseOpenFolders();
  #ifndef UNDER_CE
  if (_workspaceFont)
    ::DeleteObject(_workspaceFont);
  if (_columnFont)
    ::DeleteObject(_columnFont);
  if (_compactZoomFont)
    ::DeleteObject(_compactZoomFont);
  if (_compactThumbnailSlots)
    ::ImageList_Destroy(_compactThumbnailSlots);
  if (_workspaceRowSpacing)
    ::ImageList_Destroy(_workspaceRowSpacing);
  #endif
}

HWND CPanel::GetParent() const
{
  const HWND h = CWindow2::GetParent();
  return h ? h : _mainWindow;
}

#define kClassName Z7_UI_PRODUCT_NAME_W L"::Panel"


HRESULT CPanel::Create(HWND mainWindow, HWND parentWindow, UINT id,
    const UString &currentFolderPrefix,
    const UString &arcFormat,
    CPanelCallback *panelCallback, CAppState *appState,
    bool needOpenArc,
    COpenResult &openRes)
{
  _mainWindow = mainWindow;
  _processTimer = true;
  _processNotify = true;
  _processStatusBar = true;

  _panelCallback = panelCallback;
  _appState = appState;
  // _index = index;
  _baseID = id;
  _comboBoxID = _baseID + 3;
  _statusBarID = _comboBoxID + 1;

  UString cfp = currentFolderPrefix;

  if (!currentFolderPrefix.IsEmpty())
    if (currentFolderPrefix[0] == L'.')
    {
      FString cfpF;
      if (NFile::NDir::MyGetFullPathName(us2fs(currentFolderPrefix), cfpF))
        cfp = fs2us(cfpF);
    }

  RINOK(BindToPath(cfp, arcFormat, openRes))

  if (needOpenArc && !openRes.ArchiveIsOpened)
    return S_OK;

  if (!CreateEx(0, kClassName, NULL, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
      0, 0, _xSize, 260,
      parentWindow, (HMENU)(UINT_PTR)id, g_hInstance))
    return E_FAIL;
  PanelCreated = true;

  return S_OK;
}

// extern UInt32 g_NumMessages;

LRESULT CPanel::OnMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
  // g_NumMessages++;
  switch (message)
  {
    #ifndef UNDER_CE
    case WM_ERASEBKGND:
    {
      RECT rect;
      GetClientRect(&rect);
      if (_workspaceHighContrast)
        NPawzipStyle::Fill((HDC)wParam, rect, ::GetSysColor(COLOR_WINDOW));
      else
        NPawzipStyle::DrawAtmosphere(*this, (HDC)wParam, rect, NPawzipStyle::kAtmosphereContent);
      return 1;
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
      if (!_workspaceHighContrast)
      {
        ::SetTextColor((HDC)wParam, NPawzipStyle::Ink());
        ::SetBkColor((HDC)wParam, NPawzipStyle::Input());
        return (LRESULT)NPawzipStyle::InputBrush();
      }
      break;
    case WM_SETTINGCHANGE:
    case WM_SYSCOLORCHANGE:
      _workspaceHighContrast = NPawzipStyle::IsHighContrast();
      if (_listView)
      {
        const COLORREF background = _workspaceHighContrast ? ::GetSysColor(COLOR_WINDOW) : CLR_NONE;
        ListView_SetBkColor((HWND)_listView, background);
        ListView_SetTextBkColor((HWND)_listView, background);
        ListView_SetTextColor((HWND)_listView, _workspaceHighContrast
            ? ::GetSysColor(COLOR_WINDOWTEXT) : NPawzipStyle::Ink());
      }
      if (_headerComboBox)
      {
        const DWORD hideEditImage = CBES_EX_NOEDITIMAGE | CBES_EX_NOEDITIMAGEINDENT;
        _headerComboBox.SetExtendedStyle(hideEditImage, _workspaceHighContrast ? 0 : hideEditImage);
        NPawzipStyle::ApplyInputTheme(_headerComboBox);
        NPawzipStyle::ApplyInputTheme((HWND)::SendMessage(_headerComboBox, CBEM_GETCOMBOCONTROL, 0, 0));
        NPawzipStyle::ApplyInputTheme(_comboBoxEdit);
      }
      if (_headerReBar)
        ::SendMessage(_headerReBar, RB_SETBKCOLOR, 0,
            _workspaceHighContrast ? CLR_DEFAULT : NPawzipStyle::Workspace());
      if (_statusBar)
        ::SendMessage(_statusBar, SB_SETBKCOLOR, 0,
            _workspaceHighContrast ? CLR_DEFAULT : NPawzipStyle::Status());
      ::RedrawWindow(*this, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
      break;
    #endif
    case kShiftSelectMessage:
      OnShiftSelectMessage();
      return 0;
    case kReLoadMessage:
      RefreshListCtrl(_selectedState);
      return 0;
    case kSetFocusToListView:
      _listView.SetFocus();
      return 0;
    case kOpenItemChanged:
      return OnOpenItemChanged(lParam);
    case kRefresh_StatusBar:
      if (_processStatusBar)
        Refresh_StatusBar();
      return 0;
    #ifdef UNDER_CE
    case kRefresh_HeaderComboBox:
      LoadFullPathAndShow();
      return 0;
    #endif
    case WM_TIMER:
      OnTimer();
      return 0;
    case WM_CONTEXTMENU:
      if (OnContextMenu(HANDLE(wParam), GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)))
        return 0;
      break;
    /*
    case WM_DROPFILES:
      CompressDropFiles(HDROP(wParam));
      return 0;
    */
  }
  return CWindow2::OnMessage(message, wParam, lParam);
}

#ifndef UNDER_CE
static void DrawAddressField(HWND window, HDC dc)
{
  using namespace NPawzipStyle;
  COMBOBOXINFO combo = {};
  combo.cbSize = sizeof(combo);
  if (!::GetComboBoxInfo(window, &combo))
    return;

  RECT area;
  ::GetClientRect(window, &area);
  const bool focused = ::GetFocus() == combo.hwndItem || ::GetFocus() == window;
  Fill(dc, area, Workspace());
  RoundedMaterial(dc, area, Scale(16), Input(), Input(), focused ? AccentInk() : Line());

  const RECT button = combo.rcButton;
  if (button.right <= button.left)
    return;
  const RECT divider = {button.left, area.top + Scale(4), button.left + 1, area.bottom - Scale(4)};
  Fill(dc, divider, Line());
  const int x = (button.left + button.right) / 2;
  const int y = (button.top + button.bottom) / 2;
  const int radius = Scale(3);
  const POINT chevron[] = {{x - radius, y - 1}, {x, y + radius - 1}, {x + radius, y - 1}};
  const HGDIOBJ oldPen = ::SelectObject(dc, ::GetStockObject(DC_PEN));
  const COLORREF oldColor = ::SetDCPenColor(dc, MutedInk());
  ::Polyline(dc, chevron, ARRAYSIZE(chevron));
  ::SetDCPenColor(dc, oldColor);
  ::SelectObject(dc, oldPen);
}

static LRESULT DrawParentButton(const NMTBCUSTOMDRAW &draw)
{
  using namespace NPawzipStyle;
  const HWND toolbar = draw.nmcd.hdr.hwndFrom;
  HDC dc = draw.nmcd.hdc;
  if (draw.nmcd.dwDrawStage != CDDS_PREPAINT)
    return CDRF_DODEFAULT;

  RECT area;
  ::GetClientRect(toolbar, &area);
  Fill(dc, area, Workspace());
  RECT button;
  if (!::SendMessage(toolbar, TB_GETRECT, kParentFolderID, (LPARAM)&button))
    return CDRF_SKIPDEFAULT;
  ::InflateRect(&button, -1, -1);
  const LRESULT state = ::SendMessage(toolbar, TB_GETSTATE, kParentFolderID, 0);
  const bool enabled = (state & TBSTATE_ENABLED) != 0;
  const bool hot = ::SendMessage(toolbar, TB_GETHOTITEM, 0, 0) == 0;
  const COLORREF face = enabled && (hot || (state & TBSTATE_PRESSED)) ? Selection() : Input();
  RoundedMaterial(dc, button, Scale(16), face, face, Line());

  const int x = (button.left + button.right) / 2;
  const int y = (button.top + button.bottom) / 2;
  const int radius = Scale(4);
  const POINT head[] = {{x - radius, y}, {x, y - radius}, {x + radius, y}};
  const POINT stem[] = {{x, y - radius}, {x, y + radius}};
  const LOGBRUSH brush = {BS_SOLID, enabled ? Ink() : Blend(MutedInk(), face, 55), 0};
  const HPEN arrowPen = ::ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND,
      Scale(2), &brush, 0, NULL);
  if (arrowPen)
  {
    const HGDIOBJ old = ::SelectObject(dc, arrowPen);
    ::Polyline(dc, head, ARRAYSIZE(head));
    ::Polyline(dc, stem, ARRAYSIZE(stem));
    ::SelectObject(dc, old);
    ::DeleteObject(arrowPen);
  }
  if (::GetFocus() == toolbar)
    FocusRing(dc, button);
  return CDRF_SKIPDEFAULT;
}

static LRESULT CALLBACK CrateAddressColors(HWND window, UINT message, WPARAM wParam,
    LPARAM lParam, UINT_PTR id, DWORD_PTR nativeCombo)
{
  using namespace NPawzipStyle;
  if (message == WM_NCDESTROY)
    ::RemoveWindowSubclass(window, CrateAddressColors, id);
  if (nativeCombo && !IsHighContrast())
  {
    if (message == WM_PAINT)
    {
      PAINTSTRUCT paint;
      HDC dc = ::BeginPaint(window, &paint);
      DrawAddressField(window, dc);
      ::EndPaint(window, &paint);
      return 0;
    }
    if (message == WM_PRINTCLIENT)
    {
      DrawAddressField(window, (HDC)wParam);
      return 0;
    }
    if (message == WM_ERASEBKGND)
      return 1;
    if (message == WM_COMMAND && (HIWORD(wParam) == EN_SETFOCUS || HIWORD(wParam) == EN_KILLFOCUS))
      ::InvalidateRect(window, NULL, FALSE);
  }
  if ((message == WM_CTLCOLOREDIT || message == WM_CTLCOLORLISTBOX || message == WM_CTLCOLORSTATIC)
      && !IsHighContrast())
  {
    ::SetTextColor((HDC)wParam, Ink());
    ::SetBkColor((HDC)wParam, Input());
    return (LRESULT)InputBrush();
  }
  return ::DefSubclassProc(window, message, wParam, lParam);
}

static LRESULT CALLBACK DrawAddressRebar(HWND window, UINT message, WPARAM wParam,
    LPARAM lParam, UINT_PTR id, DWORD_PTR)
{
  using namespace NPawzipStyle;
  if (message == WM_NCDESTROY)
    ::RemoveWindowSubclass(window, DrawAddressRebar, id);
  if (!IsHighContrast())
  {
    RECT area;
    ::GetClientRect(window, &area);
    if (message == WM_PAINT)
    {
      PAINTSTRUCT paint;
      HDC dc = ::BeginPaint(window, &paint);
      Fill(dc, area, Workspace());
      ::EndPaint(window, &paint);
      return 0;
    }
    if (message == WM_PRINTCLIENT || message == WM_ERASEBKGND)
    {
      Fill((HDC)wParam, area, Workspace());
      return 1;
    }
  }
  return ::DefSubclassProc(window, message, wParam, lParam);
}

static LRESULT CALLBACK DrawCrateStatus(HWND bar, UINT message, WPARAM wParam,
    LPARAM lParam, UINT_PTR id, DWORD_PTR)
{
  using namespace NPawzipStyle;
  if (message == WM_NCDESTROY)
    ::RemoveWindowSubclass(bar, DrawCrateStatus, id);
  if (message != WM_PAINT || IsHighContrast())
    return ::DefSubclassProc(bar, message, wParam, lParam);

  PAINTSTRUCT paint;
  HDC dc = ::BeginPaint(bar, &paint);
  RECT area;
  ::GetClientRect(bar, &area);
  Fill(dc, area, Status());
  RECT border = area;
  border.bottom = border.top + 1;
  Fill(dc, border, Line());
  const HFONT font = (HFONT)::SendMessage(bar, WM_GETFONT, 0, 0);
  const HGDIOBJ oldFont = font ? ::SelectObject(dc, font) : NULL;
  ::SetBkMode(dc, TRANSPARENT);
  ::SetTextColor(dc, MutedInk());
  const unsigned count = (unsigned)::SendMessage(bar, SB_GETPARTS, 0, 0);
  for (unsigned i = 0; i < count; ++i)
  {
    RECT cell;
    if (!::SendMessage(bar, SB_GETRECT, i, (LPARAM)&cell))
      continue;
    const unsigned length = LOWORD(::SendMessageW(bar, SB_GETTEXTLENGTHW, i, 0));
    if (length >= 256)
      continue;
    wchar_t text[256] = {};
    ::SendMessageW(bar, SB_GETTEXTW, i, (LPARAM)text);
    if (i == 0)
    {
      const int y = (cell.top + cell.bottom - Scale(4)) / 2;
      const RECT dot = {cell.left + Scale(5), y, cell.left + Scale(9), y + Scale(4)};
      Fill(dc, dot, Accent());
      cell.left += Scale(14);
    }
    else
      cell.left += Scale(6);
    ::DrawTextW(dc, text, -1, &cell, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
  }
  if (oldFont)
    ::SelectObject(dc, oldFont);
  ::EndPaint(bar, &paint);
  return 0;
}

static LRESULT DrawWorkspaceColumnHeader(HWND header, NMCUSTOMDRAW &draw,
    HFONT font, bool sorted, bool ascending, int leadingIndent, const wchar_t *shortLabel,
    bool archive, bool allSelected)
{
  using namespace NPawzipStyle;
  const EAtmosphericLayer layer = archive ? kAtmosphereMenu : kAtmosphereContent;
  if (draw.dwDrawStage == CDDS_PREPAINT)
  {
    DrawAtmosphere(header, draw.hdc, draw.rc, layer);
    return CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT;
  }
  if (draw.dwDrawStage == CDDS_POSTPAINT)
  {
    RECT free;
    ::GetClientRect(header, &free);
    const int count = Header_GetItemCount(header);
    for (int i = 0; i < count; ++i)
    {
      RECT column;
      if (Header_GetItemRect(header, i, &column) && column.right > free.left)
        free.left = column.right;
    }
    if (free.left < free.right)
    {
      DrawAtmosphere(header, draw.hdc, free, layer);
      const RECT rule = {free.left, free.bottom - 1, free.right, free.bottom};
      Fill(draw.hdc, rule, Line());
    }
    return CDRF_DODEFAULT;
  }
  if (draw.dwDrawStage != CDDS_ITEMPREPAINT)
    return CDRF_DODEFAULT;

  wchar_t text[256];
  HDITEMW item = {};
  item.mask = HDI_TEXT | HDI_FORMAT;
  item.pszText = text;
  item.cchTextMax = Z7_ARRAY_SIZE(text);
  if (!::SendMessageW(header, HDM_GETITEMW, draw.dwItemSpec, (LPARAM)&item))
    return CDRF_DODEFAULT;

  RECT cell = draw.rc;
  if (draw.uItemState & CDIS_SELECTED)
    DrawAtmosphere(header, draw.hdc, cell, kAtmosphereFileSelected);
  else
    DrawAtmosphere(header, draw.hdc, cell, layer);
  const RECT line = { cell.right - 1, cell.top + 4, cell.right, cell.bottom - 4 };
  if (!archive)
    Fill(draw.hdc, line, Line());
  const RECT bottom = { cell.left, cell.bottom - 1, cell.right, cell.bottom };
  Fill(draw.hdc, bottom, Line());

  const int inset = Scale(9);
  RECT title = cell;
  title.left += inset + leadingIndent;
  title.right -= inset;
  if (archive && draw.dwItemSpec == 0)
  {
    RECT box = {cell.left + Scale(13), (cell.top + cell.bottom - Scale(12)) / 2,
        cell.left + Scale(25), (cell.top + cell.bottom + Scale(12)) / 2};
    DrawWorkspaceCheckbox(draw.hdc, box, allSelected);
    title.left = box.right + Scale(8);
  }
  const UINT align = (item.fmt & HDF_RIGHT) ? DT_RIGHT : ((item.fmt & HDF_CENTER) ? DT_CENTER : DT_LEFT);
  const int saved = ::SaveDC(draw.hdc);
  if (saved == 0)
    return CDRF_DODEFAULT;
  ::IntersectClipRect(draw.hdc, cell.left, cell.top, cell.right, cell.bottom);
  ::SetBkMode(draw.hdc, TRANSPARENT);
  ::SetTextColor(draw.hdc, MutedInk());
  if (font)
    ::SelectObject(draw.hdc, font);
  if (sorted && title.right - title.left > 16)
  {
    const LONG x = title.right - 4;
    const LONG y = (cell.top + cell.bottom) / 2;
    const LONG dy = ascending ? 3 : -3;
    const POINT arrow[] = { {x - 4, y + dy}, {x, y - dy}, {x + 4, y + dy} };
    ::SelectObject(draw.hdc, ::GetStockObject(DC_BRUSH));
    ::SelectObject(draw.hdc, ::GetStockObject(NULL_PEN));
    ::SetDCBrushColor(draw.hdc, MutedInk());
    ::Polygon(draw.hdc, arrow, Z7_ARRAY_SIZE(arrow));
    title.right -= 14;
  }
  ::DrawTextW(draw.hdc, shortLabel ? shortLabel : text, -1, &title,
      align | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
  ::RestoreDC(draw.hdc, saved);
  return CDRF_SKIPDEFAULT;
}
#endif

#ifndef UNDER_CE
bool CMyListView::GetReportTrailingArea(RECT &area) const
{
  const HWND list = *this;
  const HWND header = ListView_GetHeader(list);
  if (!header || !::GetClientRect(list, &area))
    return false;

  RECT headerArea;
  if (!::GetClientRect(header, &headerArea))
    return false;
  ::MapWindowPoints(header, list, (POINT *)&headerArea, 2);
  area.top = MyMax(area.top, headerArea.bottom);

  const int count = Header_GetItemCount(header);
  for (int i = 0; i < count; ++i)
  {
    RECT column;
    if (Header_GetItemRect(header, i, &column))
      area.left = MyMax(area.left, headerArea.left + column.right);
  }
  return area.left < area.right && area.top < area.bottom;
}
#endif

LRESULT CMyListView::OnMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
  #ifndef UNDER_CE
  if (message == WM_PAINT && !_panel->_workspaceHighContrast &&
      _panel->_listViewMode == kListMode_Report && ::GetUpdateRect(*this, NULL, FALSE))
  {
    RECT trailing;
    // Common controls invalidate the columns but can omit this area on selection changes and scrolling.
    if (GetReportTrailingArea(trailing))
      ::InvalidateRect(*this, &trailing, FALSE);
  }
  if (message == WM_NOTIFY && !_panel->_workspaceHighContrast)
  {
    NMCUSTOMDRAW *draw = (NMCUSTOMDRAW *)lParam;
    if (draw && draw->hdr.code == (UINT)NM_CUSTOMDRAW
        && draw->hdr.hwndFrom == ListView_GetHeader((HWND)*this))
    {
      const bool sorted = draw->dwDrawStage == CDDS_ITEMPREPAINT
          && draw->dwItemSpec < _panel->_visibleColumns.Size()
          && _panel->_visibleColumns[(unsigned)draw->dwItemSpec].ID == _panel->_sortID;
      int indent = 0;
      int iconHeight = 0;
      if (draw->dwDrawStage == CDDS_ITEMPREPAINT && draw->dwItemSpec == 0)
      {
        const HIMAGELIST images = ListView_GetImageList((HWND)*this, LVSIL_SMALL);
        if (images)
          ImageList_GetIconSize(images, &indent, &iconHeight);
      }
      const HFONT font = _panel->_compactLayout && _panel->_compactZoomFont
          ? _panel->_compactZoomFont : _panel->_columnFont;
      const wchar_t *shortLabel = NULL;
      if (_panel->_compactColumnsFit && draw->dwDrawStage == CDDS_ITEMPREPAINT
          && draw->dwItemSpec < _panel->_visibleColumns.Size()
          && _panel->_visibleColumns[(unsigned)draw->dwItemSpec].ID == kpidPackSize)
      {
        if (g_LangID.IsPrefixedBy(L"zh-"))
          shortLabel = L"压缩后";
        else if (g_LangID.IsEmpty() || g_LangID.IsPrefixedBy(L"en"))
          shortLabel = L"Packed";
      }
      const bool archive = _panel->UsesWorkspaceArchiveRows();
      const int count = archive ? _panel->_listView.GetItemCount() : 0;
      return DrawWorkspaceColumnHeader(draw->hdr.hwndFrom, *draw, font, sorted, _panel->_ascending,
          indent, shortLabel, archive, count > 0 && ListView_GetSelectedCount((HWND)*this) == count);
    }
  }
  #endif
  if (message == WM_CHAR)
  {
    UINT scanCode = (UINT)((lParam >> 16) & 0xFF);
    bool extended = ((lParam & 0x1000000) != 0);
    UINT virtualKey = MapVirtualKey(scanCode, 1);
    if (virtualKey == VK_MULTIPLY || virtualKey == VK_ADD ||
        virtualKey == VK_SUBTRACT)
      return 0;
    if ((wParam == '/' && extended)
        || wParam == '\\' || wParam == '/')
    {
      _panel->OpenDrivesFolder();
      return 0;
    }
  }
  else if (message == WM_SYSCHAR)
  {
    // For Alt+Enter Beep disabling
    UINT scanCode = (UINT)(lParam >> 16) & 0xFF;
    UINT virtualKey = MapVirtualKey(scanCode, 1);
    if (virtualKey == VK_RETURN || virtualKey == VK_MULTIPLY ||
        virtualKey == VK_ADD || virtualKey == VK_SUBTRACT)
      return 0;
  }
  /*
  else if (message == WM_SYSKEYDOWN)
  {
    // return 0;
  }
  */
  else if (message == WM_KEYDOWN)
  {
    bool alt = IsKeyDown(VK_MENU);
    bool ctrl = IsKeyDown(VK_CONTROL);
    bool shift = IsKeyDown(VK_SHIFT);
    switch (wParam)
    {
      /*
      case VK_RETURN:
      {
        if (shift && !alt && !ctrl)
        {
          _panel->OpenSelectedItems(false);
          return 0;
        }
        break;
      }
      */
      case VK_NEXT:
      {
        if (ctrl && !alt && !shift)
        {
          _panel->OpenFocusedItemAsInternal();
          return 0;
        }
        break;
      }
      case VK_PRIOR:
      if (ctrl && !alt && !shift)
      {
        _panel->OpenParentFolder();
        return 0;
      }
    }
  }
  #ifdef UNDER_CE
  else if (message == WM_KEYUP)
  {
    if (wParam == VK_F2) // it's VK_TSOFT2
    {
      // Activate Menu
      ::PostMessage(g_HWND, WM_SYSCOMMAND, SC_KEYMENU, 0);
      return 0;
    }
  }
  #endif
  else if (message == WM_SETFOCUS)
  {
    _panel->_lastFocusedIsList = true;
    _panel->_panelCallback->PanelWasFocused();
  }
  #ifndef UNDER_CE
  if ((message == WM_SETFOCUS || message == WM_KILLFOCUS)
      && !_panel->_workspaceHighContrast && _panel->_listViewMode == kListMode_Report)
    ::InvalidateRect(*this, NULL, FALSE);
  #endif
  return CListView2::OnMessage(message, wParam, lParam);
}

/*
static LRESULT APIENTRY ComboBoxSubclassProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
  CWindow tempDialog(hwnd);
  CMyComboBox *w = (CMyComboBox *)(tempDialog.GetUserDataLongPtr());
  if (w == NULL)
    return 0;
  return w->OnMessage(message, wParam, lParam);
}

LRESULT CMyComboBox::OnMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
  return CallWindowProc(_origWindowProc, *this, message, wParam, lParam);
}
*/

#ifndef UNDER_CE

static LRESULT APIENTRY ComboBoxEditSubclassProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
  CWindow tempDialog(hwnd);
  CMyComboBoxEdit *w = (CMyComboBoxEdit *)(tempDialog.GetUserDataLongPtr());
  if (w == NULL)
    return 0;
  return w->OnMessage(message, wParam, lParam);
}

#endif

LRESULT CMyComboBoxEdit::OnMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
  // See MSDN / Subclassing a Combo Box / Creating a Combo-box Toolbar
  switch (message)
  {
    case WM_SYSKEYDOWN:
      switch (wParam)
      {
        case VK_F1:
        case VK_F2:
        {
          // check ALT
          if ((lParam & (1<<29)) == 0)
            break;
          bool alt = IsKeyDown(VK_MENU);
          bool ctrl = IsKeyDown(VK_CONTROL);
          bool shift = IsKeyDown(VK_SHIFT);
          if (alt && !ctrl && !shift)
          {
            _panel->_panelCallback->SetFocusToPath(wParam == VK_F1 ? 0 : 1);
            return 0;
          }
          break;
        }
      }
      break;
    case WM_KEYDOWN:
      switch (wParam)
      {
        case VK_TAB:
          // SendMessage(hwndMain, WM_ENTER, 0, 0);
          _panel->SetFocusToList();
          return 0;
        case VK_F9:
        {
          bool alt = IsKeyDown(VK_MENU);
          bool ctrl = IsKeyDown(VK_CONTROL);
          bool shift = IsKeyDown(VK_SHIFT);
          if (!alt && !ctrl && !shift)
          {
            g_App.SwitchOnOffOnePanel();
            return 0;
          }
          break;
        }
        case 'W':
        {
          bool ctrl = IsKeyDown(VK_CONTROL);
          if (ctrl)
          {
            PostMessage(g_HWND, WM_COMMAND, IDCLOSE, 0);
            return 0;
          }
          break;
        }
      }
      break;
    case WM_CHAR:
      switch (wParam)
      {
        case VK_TAB:
        case VK_ESCAPE:
          return 0;
      }
  }
  #ifndef _UNICODE
  if (g_IsNT)
    return CallWindowProcW(_origWindowProc, *this, message, wParam, lParam);
  else
  #endif
    return CallWindowProc(_origWindowProc, *this, message, wParam, lParam);
}


/*
  REBARBANDINFO in vista (_WIN32_WINNT >= 0x0600) has additional fields
  we want 2000/xp compatibility.
  so we must use reduced structure, if we compile with (_WIN32_WINNT >= 0x0600)
  Also there are additional fields, if (_WIN32_IE >= 0x0400).
    but (_WIN32_IE >= 0x0400) is expected.
  note:
  in x64 (64-bit):
  {
    (108 == REBARBANDINFO_V6_SIZE)
    (112 == sizeof(REBARBANDINFO) // for (_WIN32_WINNT <  0x0600)
    (128 == sizeof(REBARBANDINFO) // for (_WIN32_WINNT >= 0x0600)
    there is difference in sizes, because REBARBANDINFO size was
    not aligned for 8-bytes in (_WIN32_WINNT < 0x0600).
    We hope that WinVista+ support support both (108 and 112) sizes.
    But does WinXP-x64 support (108 == REBARBANDINFO_V6_SIZE)?
    {
         96   LPARAM  lParam;
        104   UINT    cxHeader;
      #if (_WIN32_WINNT >= 0x0600)
        108   RECT    rcChevronLocation;
        124   UINT    uChevronState;
      #endif
    }
*/

#if defined(_WIN32_WINNT) && (_WIN32_WINNT >= 0x0600) && defined(REBARBANDINFOA_V6_SIZE)
  #define my_compatib_REBARBANDINFO_size  REBARBANDINFO_V6_SIZE
#else
  #define my_compatib_REBARBANDINFO_size  sizeof(REBARBANDINFO)
#endif


bool CPanel::OnCreate(CREATESTRUCT * /* createStruct */)
{
  // _virtualMode = false;
  // _sortIndex = 0;
  _sortID = kpidName;
  _ascending = true;
  _lastFocusedIsList = true;

  DWORD style = WS_CHILD | WS_VISIBLE; //  | WS_BORDER ; // | LVS_SHAREIMAGELISTS; //  | LVS_SHOWSELALWAYS;

  style |= LVS_SHAREIMAGELISTS;
  // style  |= LVS_AUTOARRANGE;
  style |= WS_CLIPCHILDREN;
  style |= WS_CLIPSIBLINGS;

  const UInt32 kNumListModes = Z7_ARRAY_SIZE(kStyles);
  if (_listViewMode >= kNumListModes)
    _listViewMode = kNumListModes - 1;

  style |= kStyles[_listViewMode]
    | WS_TABSTOP
    | LVS_EDITLABELS;
  if (_mySelectMode)
    style |= LVS_SINGLESEL;

  /*
  if (_virtualMode)
    style |= LVS_OWNERDATA;
  */

  DWORD exStyle;
  #ifdef UNDER_CE
  exStyle = WS_EX_CLIENTEDGE;
  #else
  exStyle = 0;
  _workspaceHighContrast = NPawzipStyle::IsHighContrast();
  #endif

  if (!_listView.CreateEx(exStyle, style, 0, 0, 116, 260,
      *this, (HMENU)(UINT_PTR)(_baseID + 1), g_hInstance, NULL))
    return false;

  _listView.SetUnicodeFormat();
  _listView._panel = this;
  _listView.SetWindowProc();

  _listView.SetImageList(Shell_Get_SysImageList_smallIcons(true), LVSIL_SMALL);
  _listView.SetImageList(Shell_Get_SysImageList_smallIcons(false), LVSIL_NORMAL);
  #ifndef UNDER_CE
  NPawzipStyle::InstallScrollbars(_listView, NPawzipStyle::kScrollList, NPawzipStyle::kScrollWorkspace);
  _workspaceFont = NPawzipStyle::CreateUiFont(13);
  _columnFont = NPawzipStyle::CreateUiFont(12, FW_SEMIBOLD);
  if (!_workspaceHighContrast)
  {
    ListView_SetBkColor((HWND)_listView, CLR_NONE);
    ListView_SetTextBkColor((HWND)_listView, CLR_NONE);
    ListView_SetTextColor((HWND)_listView, NPawzipStyle::Ink());
  }
  if (_workspaceFont)
    ::SendMessage(_listView, WM_SETFONT, (WPARAM)_workspaceFont, FALSE);
  const HWND columns = ListView_GetHeader((HWND)_listView);
  if (columns && _columnFont)
    ::SendMessage(columns, WM_SETFONT, (WPARAM)_columnFont, FALSE);
  #endif

  // _exStyle |= LVS_EX_HEADERDRAGDROP;
  // DWORD extendedStyle = _listView.GetExtendedListViewStyle();
  // extendedStyle |= _exStyle;
  //  _listView.SetExtendedListViewStyle(extendedStyle);
  SetExtendedStyle();

  _listView.Show(SW_SHOW);
  _listView.InvalidateRect(NULL, true);
  _listView.Update();
  
  // Ensure that the common control DLL is loaded.
  INITCOMMONCONTROLSEX icex;

  icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
  icex.dwICC  = ICC_BAR_CLASSES;
  InitCommonControlsEx(&icex);

  #ifdef UNDER_CE
  const TBBUTTON tbb[] =
  {
    // {0, 0, TBSTATE_ENABLED, BTNS_SEP, 0L, 0},
    {VIEW_PARENTFOLDER, kParentFolderID, TBSTATE_ENABLED, BTNS_BUTTON, { 0, 0 }, 0, 0 },
    // {0, 0, TBSTATE_ENABLED, BTNS_SEP, 0L, 0},
    // {VIEW_NEWFOLDER, kCreateFolderID, TBSTATE_ENABLED, BTNS_BUTTON, 0L, 0},
  };

  #endif

#ifdef Z7_USE_DYN_ComCtl32Version
  if (g_ComCtl32Version >= MAKELONG(71, 4))
#endif
  {
    icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
    icex.dwICC  = ICC_COOL_CLASSES | ICC_BAR_CLASSES;
    InitCommonControlsEx(&icex);
    
    // if there is no CCS_NOPARENTALIGN, there is space of some pixels after rebar (Incorrect GetWindowRect ?)

    _headerReBar.Attach(::CreateWindowEx(WS_EX_TOOLWINDOW,
      REBARCLASSNAME,
      NULL, WS_VISIBLE | WS_CHILD |
      #ifdef UNDER_CE
      WS_BORDER | RBS_BANDBORDERS |
      #endif
      WS_CLIPCHILDREN | WS_CLIPSIBLINGS
      | CCS_NODIVIDER
      | CCS_NOPARENTALIGN
      | CCS_TOP
      | RBS_VARHEIGHT
      ,0,0,0,0, *this, NULL, g_hInstance, NULL));
  }

  DWORD toolbarStyle =  WS_CHILD | WS_VISIBLE ;
  if (_headerReBar)
  {
    toolbarStyle |= 0
      // | WS_CLIPCHILDREN
      // | WS_CLIPSIBLINGS

      | TBSTYLE_TOOLTIPS
      | CCS_NODIVIDER
      | CCS_NORESIZE
      | TBSTYLE_FLAT
      ;
  }

  #ifndef UNDER_CE
  _headerToolBar.Attach(::CreateWindowEx(0, TOOLBARCLASSNAME, NULL, toolbarStyle,
      0, 0, 0, 0, *this, (HMENU)(UINT_PTR)(_baseID + 2), g_hInstance, NULL));
  if (!_headerToolBar)
    return false;

  _headerToolBar.ButtonStructSize();
  TBBUTTON parent = {};
  parent.idCommand = kParentFolderID;
  parent.fsState = TBSTATE_ENABLED;
  parent.fsStyle = BTNS_BUTTON;
  const int parentIconSize = NPawzipStyle::Scale(17);
  const int parentButtonSize = NPawzipStyle::Scale(26);
  ::SendMessage(_headerToolBar, TB_SETBUTTONSIZE, 0, MAKELPARAM(parentButtonSize, parentButtonSize));
  if (_headerToolbarImages.Create(parentIconSize, parentIconSize, ILC_COLOR32 | ILC_MASK, 1, 1)
      && AddPawzipToolbarGlyph(_headerToolbarImages, kGlyphParent, parentIconSize) >= 0)
  {
    ::SendMessage(_headerToolBar, TB_SETBITMAPSIZE, 0, MAKELPARAM(parentIconSize, parentIconSize));
    _headerToolBar.SetImageList(0, _headerToolbarImages);
  }
  else
  {
    _headerToolbarImages.Destroy();
    parent.iBitmap = I_IMAGENONE;
    parent.fsStyle |= BTNS_SHOWTEXT;
    parent.iString = (INT_PTR)L"\x2191";
  }
  if (!::SendMessageW(_headerToolBar, TB_ADDBUTTONSW, 1, (LPARAM)&parent))
    return false;
  #else
    _headerToolBar.Attach(::CreateToolbarEx ((*this), toolbarStyle,
        _baseID + 2, 11,
        (HINSTANCE)HINST_COMMCTRL,
        IDB_VIEW_SMALL_COLOR,
        (LPCTBBUTTON)&tbb, Z7_ARRAY_SIZE(tbb),
        0, 0, 0, 0, sizeof (TBBUTTON)));
  #endif

  #ifndef UNDER_CE
  // Load ComboBoxEx class
  icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
  icex.dwICC = ICC_USEREX_CLASSES;
  InitCommonControlsEx(&icex);
  #endif
  
  _headerComboBox.CreateEx(0,
      #ifdef UNDER_CE
      WC_COMBOBOXW
      #else
      WC_COMBOBOXEXW
      #endif
      , NULL,
    #ifdef UNDER_CE
    WS_BORDER |
    #else
    WS_CLIPCHILDREN |
    #endif
    WS_VISIBLE | WS_CHILD | CBS_DROPDOWN | CBS_AUTOHSCROLL,
      0, 0, 100, 620,
      (_headerReBar ? _headerToolBar : (HWND)*this),
      (HMENU)(UINT_PTR)(_comboBoxID),
      g_hInstance, NULL);

#ifndef UNDER_CE
  _headerComboBox.SetUnicodeFormat(true);
  _headerComboBox.SetImageList(Shell_Get_SysImageList_smallIcons(true));
  const DWORD hideEditImage = CBES_EX_NOEDITIMAGE | CBES_EX_NOEDITIMAGEINDENT;
  _headerComboBox.SetExtendedStyle(hideEditImage | CBES_EX_PATHWORDBREAKPROC,
      CBES_EX_PATHWORDBREAKPROC | (_workspaceHighContrast ? 0 : hideEditImage));
  /*
  _headerComboBox.SetUserDataLongPtr(LONG_PTR(&_headerComboBox));
  _headerComboBox._panel = this;
  _headerComboBox._origWindowProc =
      (WNDPROC)_headerComboBox.SetLongPtr(GWLP_WNDPROC,
      LONG_PTR(ComboBoxSubclassProc));
  */
  _comboBoxEdit.Attach(_headerComboBox.GetEditControl());
  ::SetWindowSubclass(_headerComboBox, CrateAddressColors, 1, 0);
  const HWND nativeCombo = (HWND)::SendMessage(_headerComboBox, CBEM_GETCOMBOCONTROL, 0, 0);
  if (nativeCombo)
  {
    ::SetWindowLongPtr(nativeCombo, GWL_STYLE, ::GetWindowLongPtr(nativeCombo, GWL_STYLE) | WS_CLIPCHILDREN);
    ::SetWindowSubclass(nativeCombo, CrateAddressColors, 1, 1);
  }
  NPawzipStyle::ApplyInputTheme(_headerComboBox);
  NPawzipStyle::ApplyInputTheme(nativeCombo);
  NPawzipStyle::ApplyInputTheme(_comboBoxEdit);
  ::SendMessage(_comboBoxEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
      MAKELPARAM(NPawzipStyle::Scale(6), NPawzipStyle::Scale(6)));
  // _comboBoxEdit.SendMessage(CCM_SETUNICODEFORMAT, (WPARAM)(BOOL)TRUE, 0);
  _comboBoxEdit.SetUserDataLongPtr(LONG_PTR(&_comboBoxEdit));
  _comboBoxEdit._panel = this;
   #ifndef _UNICODE
   if (g_IsNT)
     _comboBoxEdit._origWindowProc =
      (WNDPROC)_comboBoxEdit.SetLongPtrW(GWLP_WNDPROC, LONG_PTR(ComboBoxEditSubclassProc));
   else
   #endif
     _comboBoxEdit._origWindowProc =
      (WNDPROC)_comboBoxEdit.SetLongPtr(GWLP_WNDPROC, LONG_PTR(ComboBoxEditSubclassProc));
#endif

  #ifndef UNDER_CE
  if (_workspaceFont)
    ::SendMessage(_headerComboBox, WM_SETFONT, (WPARAM)_workspaceFont, FALSE);
  #endif
  if (_headerReBar)
  {
    #ifndef UNDER_CE
    ::SetWindowSubclass(_headerReBar, DrawAddressRebar, 1, 0);
    #endif
    REBARINFO     rbi;
    rbi.cbSize = sizeof(REBARINFO);  // Required when using this struct.
    rbi.fMask  = 0;
    rbi.himl   = (HIMAGELIST)NULL;
    _headerReBar.SetBarInfo(&rbi);
    
    // Send the TB_BUTTONSTRUCTSIZE message, which is required for
    // backward compatibility.
    // _headerToolBar.SendMessage(TB_BUTTONSTRUCTSIZE, (WPARAM)sizeof(TBBUTTON), 0);
    SIZE size;
    _headerToolBar.GetMaxSize(&size);
    
    REBARBANDINFO rbBand;
    memset(&rbBand, 0, sizeof(rbBand));
    // rbBand.cbSize = sizeof(rbBand);  // for debug
    // rbBand.cbSize = REBARBANDINFO_V3_SIZE; // for debug
    rbBand.cbSize = my_compatib_REBARBANDINFO_size;
    rbBand.fMask = RBBIM_STYLE | RBBIM_CHILD | RBBIM_CHILDSIZE | RBBIM_SIZE;
    rbBand.fStyle = RBBS_NOGRIPPER;
    rbBand.cxMinChild = (UINT)size.cx;
    rbBand.cyMinChild = (UINT)size.cy;
    rbBand.cyChild = (UINT)size.cy;
    rbBand.cx = (UINT)size.cx;
    rbBand.hwndChild  = _headerToolBar;
    _headerReBar.InsertBand(-1, &rbBand);

    RECT rc;
    ::GetWindowRect(_headerComboBox, &rc);
    rbBand.cxMinChild = 30;
    rbBand.cyMinChild = (UINT)(rc.bottom - rc.top);
    rbBand.cyChild = rbBand.cyMinChild;
    rbBand.cx = 1000;
    rbBand.hwndChild  = _headerComboBox;
    _headerReBar.InsertBand(-1, &rbBand);
    // _headerReBar.MaximizeBand(1, false);
  }

  _statusBar.Create(WS_CHILD | WS_VISIBLE, L"Status", (*this), _statusBarID);
  #ifndef UNDER_CE
  ::SetWindowSubclass(_statusBar, DrawCrateStatus, 1, 0);
  if (_columnFont)
    ::SendMessage(_statusBar, WM_SETFONT, (WPARAM)_columnFont, FALSE);
  if (_headerReBar && !_workspaceHighContrast)
    ::SendMessage(_headerReBar, RB_SETBKCOLOR, 0, NPawzipStyle::Workspace());
  #endif
  // _statusBar2.Create(WS_CHILD | WS_VISIBLE, L"Status", (*this), _statusBarID + 1);

  const int sizes[] = {220, 320, 420, -1};
  _statusBar.SetParts(4, sizes);
  // _statusBar2.SetParts(5, sizes);

  /*
  RECT rect;
  GetClientRect(&rect);
  OnSize(0, RECT_SIZE_X(rect), RECT_SIZE_Y(rect));
  */

  SetTimer(kTimerID, kTimerElapse);

  // InitListCtrl();
  RefreshListCtrl();
  
  return true;
}

void CPanel::OnDestroy()
{
  SaveListViewInfo();
  #ifndef UNDER_CE
  if (_headerToolbarImages)
  {
    _headerToolBar.SetImageList(0, NULL);
    _headerToolbarImages.Destroy();
  }
  #endif
  CWindow2::OnDestroy();
}

void CPanel::ChangeWindowSize(int xSize, int ySize)
{
  if (!(HWND)*this)
    return;
  int kHeaderSize;
  int kStatusBarSize;
  // int kStatusBar2Size;
  RECT rect;
  if (_headerReBar)
    _headerReBar.GetWindowRect(&rect);
  else
    _headerToolBar.GetWindowRect(&rect);

  kHeaderSize = RECT_SIZE_Y(rect);

  _statusBar.GetWindowRect(&rect);
  kStatusBarSize = RECT_SIZE_Y(rect);
  
  // _statusBar2.GetWindowRect(&rect);
  // kStatusBar2Size = RECT_SIZE_Y(rect);
 
  int yListViewSize = MyMax(ySize - kHeaderSize - kStatusBarSize, 0);
  const int kStartXPos = 32;
  if (_headerReBar)
  {
  }
  else
  {
    _headerToolBar.Move(0, 0, xSize, 0);
    _headerComboBox.Move(kStartXPos, 2,
        MyMax(xSize - kStartXPos - 10, kStartXPos), 0);
  }
  #ifndef UNDER_CE
  const int pad = _workspaceAddressInFrame ? 0 : MyMin(NPawzipStyle::Scale(12), xSize / 8);
  const int top = _compactLayout ? NPawzipStyle::Scale(8)
      : _workspaceAddressInFrame ? 0 : MyMax(kHeaderSize + NPawzipStyle::Scale(6), NPawzipStyle::Scale(40));
  kStatusBarSize = _workspaceAddressInFrame ? 0 : NPawzipStyle::Scale(30);
  yListViewSize = MyMax(ySize - top - kStatusBarSize, 0);
  const int width = MyMax(xSize - 2 * pad, 0);
  RECT previous;
  ::GetClientRect(_listView, &previous);
  NPawzipStyle::PositionChild(_listView, pad, top, width, yListViewSize);
  LayoutWorkspaceArchiveRows();
  FitQuickViewColumns();
  if (IsCompactThumbnailView() && previous.right != width)
    ::SendMessage(_listView, LVM_ARRANGE, LVA_DEFAULT, 0);
  NPawzipStyle::PositionChild(_statusBar, pad, top + yListViewSize, width, kStatusBarSize);
  const int statusParts[] = {
    MyMin(width * 45 / 100, NPawzipStyle::Scale(260)),
    MyMin(width * 61 / 100, NPawzipStyle::Scale(380)),
    MyMin(width * 77 / 100, NPawzipStyle::Scale(500)), -1
  };
  _statusBar.SetParts(Z7_ARRAY_SIZE(statusParts), statusParts);
  #else
  _listView.Move(0, kHeaderSize, xSize, yListViewSize);
  _statusBar.Move(0, kHeaderSize + yListViewSize, xSize, kStatusBarSize);
  #endif
  // _statusBar2.MoveWindow(0, kHeaderSize + yListViewSize + kStatusBarSize, xSize, kStatusBar2Size);
  // _statusBar.MoveWindow(0, 100, xSize, kStatusBarSize);
  // _statusBar2.MoveWindow(0, 200, xSize, kStatusBar2Size);
}

bool CPanel::OnSize(WPARAM /* wParam */, int xSize, int ySize)
{
  if (!(HWND)*this)
    return true;
  if (_headerReBar)
    #ifndef UNDER_CE
  {
    const int pad = MyMin(NPawzipStyle::Scale(12), xSize / 8);
    CDisableNotify deferHeightNotification(*this);
    NPawzipStyle::PositionChild(_headerReBar, pad, NPawzipStyle::Scale(6), MyMax(xSize - 2 * pad, 0), 0);
  }
    #else
    _headerReBar.Move(0, 0, xSize, 0);
    #endif
  ChangeWindowSize(xSize, ySize);
  return true;
}

bool CPanel::OnNotifyReBar(LPNMHDR header, LRESULT & /* result */)
{
  switch (header->code)
  {
    case RBN_HEIGHTCHANGE:
    {
      RECT rect;
      GetWindowRect(&rect);
      ChangeWindowSize(RECT_SIZE_X(rect), RECT_SIZE_Y(rect));
      #ifndef UNDER_CE
      ::RedrawWindow(*this, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
      #endif
      return false;
    }
  }
  return false;
}

/*
UInt32 g_OnNotify = 0;
UInt32 g_LVIF_TEXT = 0;
UInt32 g_Time = 0;

void Print_OnNotify(const char *name)
{
  char s[256];
  DWORD tim = GetTickCount();
  sprintf(s,
      "Time = %7u ms, Notify = %9u, TEXT = %9u, %s",
      tim - g_Time,
      g_OnNotify,
      g_LVIF_TEXT,
      name);
  g_Time = tim;
  OutputDebugStringA(s);
  g_OnNotify = 0;
  g_LVIF_TEXT = 0;
}
*/

bool CPanel::OnNotify(UINT /* controlID */, LPNMHDR header, LRESULT &result)
{
  /*
  g_OnNotify++;

  if (header->hwndFrom == _listView)
  {
    if (header->code == LVN_GETDISPINFOW)
    {
      LV_DISPINFOW *dispInfo = (LV_DISPINFOW *)header;
        if ((dispInfo->item.mask & LVIF_TEXT))
          g_LVIF_TEXT++;
    }
  }
  */

  if (!_processNotify)
    return false;

  #ifndef UNDER_CE
  if (header->hwndFrom == _headerToolBar && header->code == (UINT)NM_CUSTOMDRAW && !_workspaceHighContrast)
  {
    result = DrawParentButton(*(const NMTBCUSTOMDRAW *)header);
    return true;
  }
  if (header->hwndFrom == (HWND)::SendMessage(_headerToolBar, TB_GETTOOLTIPS, 0, 0)
      && header->code == (UINT)TTN_GETDISPINFOW && header->idFrom == kParentFolderID)
  {
    NMTTDISPINFOW &tip = *(NMTTDISPINFOW *)header;
    tip.lpszText = const_cast<LPWSTR>(g_LangID.IsPrefixedBy(L"zh-")
        ? L"\x8FD4\x56DE\x4E0A\x7EA7" : L"Up one level");
    return true;
  }
  #endif
  if (header->hwndFrom == _headerComboBox)
    return OnNotifyComboBox(header, result);
  else if (header->hwndFrom == _headerReBar)
    return OnNotifyReBar(header, result);
  else if (header->hwndFrom == _listView)
    return OnNotifyList(header, result);
  else if (::GetParent(header->hwndFrom) == _listView)
  {
    // NMHDR:code is UINT
    // NM_RCLICK is unsigned in windows sdk
    // NM_RCLICK is int      in MinGW
    if (header->code == (UINT)NM_RCLICK)
      return OnRightClick((MY_NMLISTVIEW_NMITEMACTIVATE *)header, result);
  }
  return false;
}

bool CPanel::OnCommand(unsigned code, unsigned itemID, LPARAM lParam, LRESULT &result)
{
  if (itemID == kParentFolderID)
  {
    OpenParentFolder();
    result = 0;
    return true;
  }
  /*
  if (itemID == kCreateFolderID)
  {
    CreateFolder();
    result = 0;
    return true;
  }
  */
  if (itemID == _comboBoxID)
  {
    if (OnComboBoxCommand(code, lParam, result))
      return true;
  }
  return CWindow2::OnCommand(code, itemID, lParam, result);
}



/*
void CPanel::MessageBox_Info(LPCWSTR message, LPCWSTR caption) const
  { ::MessageBoxW((HWND)*this, message, caption, MB_OK); }
void CPanel::MessageBox_Warning(LPCWSTR message) const
  { ::MessageBoxW((HWND)*this, message, Z7_UI_PRODUCT_NAME_W, MB_OK | MB_ICONWARNING); }
*/

void CPanel::MessageBox_Error_Caption(LPCWSTR message, LPCWSTR caption) const
  { ::MessageBoxW((HWND)*this, message, caption, MB_OK | MB_ICONSTOP); }

void CPanel::MessageBox_Error(LPCWSTR message) const
  { MessageBox_Error_Caption(message, Z7_UI_PRODUCT_NAME_W); }

static UString ErrorHResult_To_Message(HRESULT errorCode)
{
  if (errorCode == 0)
    errorCode = E_FAIL;
  return HResultToMessage(errorCode);
}

void CPanel::MessageBox_Error_HRESULT_Caption(HRESULT errorCode, LPCWSTR caption) const
{
  MessageBox_Error_Caption(ErrorHResult_To_Message(errorCode), caption);
}

void CPanel::MessageBox_Error_HRESULT(HRESULT errorCode) const
  { MessageBox_Error_HRESULT_Caption(errorCode, Z7_UI_PRODUCT_NAME_W); }

void CPanel::MessageBox_Error_2Lines_Message_HRESULT(LPCWSTR message, HRESULT errorCode) const
{
  UString m = message;
  m.Add_LF();
  m += ErrorHResult_To_Message(errorCode);
  MessageBox_Error(m);
}

void CPanel::MessageBox_LastError(LPCWSTR caption) const
  { MessageBox_Error_HRESULT_Caption(GetLastError_noZero_HRESULT(), caption); }

void CPanel::MessageBox_LastError() const
  { MessageBox_LastError(Z7_UI_PRODUCT_NAME_W); }

void CPanel::MessageBox_Error_LangID(UINT resourceID) const
  { MessageBox_Error(LangString(resourceID)); }

void CPanel::MessageBox_Error_UnsupportOperation() const
  { MessageBox_Error_LangID(IDS_OPERATION_IS_NOT_SUPPORTED); }




void CPanel::SetFocusToList()
{
  _listView.SetFocus();
  // SetCurrentPathText();
}

void CPanel::SetFocusToLastRememberedItem()
{
  if (_lastFocusedIsList
      #ifndef UNDER_CE
      || _compactLayout
      #endif
      )
    SetFocusToList();
  else
    _headerComboBox.SetFocus();
}

UString CPanel::GetFolderTypeID() const
{
  if (!_folder)
    return UString();
  {
    NCOM::CPropVariant prop;
    if (_folder->GetFolderProperty(kpidType, &prop) == S_OK)
      if (prop.vt == VT_BSTR)
        return (const wchar_t *)prop.bstrVal;
  }
  return UString();
}

bool CPanel::IsFolderTypeEqTo(const char *s) const
{
  return StringsAreEqual_Ascii(GetFolderTypeID(), s);
}

bool CPanel::IsRootFolder() const { return IsFolderTypeEqTo("RootFolder"); }
bool CPanel::IsFSFolder() const { return IsFolderTypeEqTo("FSFolder"); }
bool CPanel::IsFSDrivesFolder() const { return IsFolderTypeEqTo("FSDrives"); }
bool CPanel::IsAltStreamsFolder() const { return IsFolderTypeEqTo("AltStreamsFolder"); }
bool CPanel::IsArcFolder() const
{
  return GetFolderTypeID().IsPrefixedBy_Ascii_NoCase("7-Zip");
}

bool CPanel::IsHashFolder() const
{
  if (_folder)
  {
    NCOM::CPropVariant prop;
    if (_folder->GetFolderProperty(kpidIsHash, &prop) == S_OK)
      if (prop.vt == VT_BOOL)
        return VARIANT_BOOLToBool(prop.boolVal);
  }
  return false;
}

UString CPanel::GetFsPath() const
{
  if (IsFSDrivesFolder() && !IsDeviceDrivesPrefix() && !IsSuperDrivesPrefix())
    return UString();
  return _currentFolderPrefix;
}

UString CPanel::GetDriveOrNetworkPrefix() const
{
  if (!IsFSFolder())
    return UString();
  UString drive = GetFsPath();
  drive.DeleteFrom(NFile::NName::GetRootPrefixSize(drive));
  return drive;
}

#ifndef UNDER_CE
void CPanel::ApplyCompactZoom()
{
  const HWND list = _listView;
  const bool hadSlots = _compactThumbnailSlots && ListView_GetImageList(list, LVSIL_NORMAL) == _compactThumbnailSlots;
  bool useSlots = IsCompactThumbnailView();
  bool replacedSlots = false;
  if (useSlots)
  {
    const int edge = NPawzipStyle::Scale(MulDiv(64, _compactZoom, 100));
    int width = 0;
    int height = 0;
    if (!_compactThumbnailSlots || !ImageList_GetIconSize(_compactThumbnailSlots, &width, &height)
        || width != edge || height != edge)
    {
      HIMAGELIST replacement = ImageList_Create(edge, edge, ILC_COLOR32 | ILC_MASK, 8, 8);
      if (replacement)
      {
        _listView.SetImageList(replacement, LVSIL_NORMAL);
        if (_compactThumbnailSlots)
          ImageList_Destroy(_compactThumbnailSlots);
        _compactThumbnailSlots = replacement;
        _compactFallbackIcons.clear();
        replacedSlots = true;
      }
    }
    useSlots = _compactThumbnailSlots != NULL;
    if (useSlots)
    {
      if (ListView_GetImageList(list, LVSIL_NORMAL) != _compactThumbnailSlots)
        _listView.SetImageList(_compactThumbnailSlots, LVSIL_NORMAL);
      ImageList_GetIconSize(_compactThumbnailSlots, &width, &height);
      ListView_SetIconSpacing(list, width + NPawzipStyle::Scale(24),
          height + NPawzipStyle::Scale(MulDiv(30, _compactZoom, 100)));
      SendMessage(list, LVM_ARRANGE, LVA_DEFAULT, 0);
    }
  }
  if (!useSlots && hadSlots)
  {
    _listView.SetImageList(Shell_Get_SysImageList_smallIcons(false), LVSIL_NORMAL);
    ListView_SetIconSpacing(list, -1, -1);
  }
  const HFONT font = _compactLayout && _compactZoomFont ? _compactZoomFont : _workspaceFont;
  ::SendMessage(list, WM_SETFONT, (WPARAM)font, FALSE);
  const HWND header = ListView_GetHeader(list);
  if (header)
    ::SendMessage(header, WM_SETFONT, (WPARAM)(_compactLayout && _compactZoomFont ? _compactZoomFont : _columnFont), TRUE);

  if (hadSlots != useSlots || replacedSlots)
    RefreshListCtrl_SaveFocused();
  ::InvalidateRect(list, NULL, TRUE);
}

int CPanel::GetCompactFallbackIcon(int systemIcon)
{
  const auto found = _compactFallbackIcons.find(systemIcon);
  if (found != _compactFallbackIcons.end())
    return found->second;
  if (!_compactThumbnailSlots)
    return systemIcon;
  HICON icon = ImageList_GetIcon(Shell_Get_SysImageList_smallIcons(false), systemIcon, ILD_TRANSPARENT);
  if (!icon)
    icon = ImageList_GetIcon(Shell_Get_SysImageList_smallIcons(false), 0, ILD_TRANSPARENT);
  const int added = icon ? ImageList_AddIcon(_compactThumbnailSlots, icon) : -1;
  const int slot = added >= 0 ? added : I_IMAGENONE;
  if (icon)
    ::DestroyIcon(icon);
  _compactFallbackIcons.emplace(systemIcon, slot);
  return slot;
}

static int FindCompactThumbnailRow(HWND list, UInt32 index)
{
  LVFINDINFOW query = {};
  query.flags = LVFI_PARAM;
  query.lParam = (LPARAM)index;
  return (int)::SendMessageW(list, LVM_FINDITEMW, (WPARAM)-1, (LPARAM)&query);
}

void CPanel::RestoreCompactFallbackIcon(UInt32 index)
{
  if (index >= _compactSystemIconIndices.Size())
    return;
  const int row = FindCompactThumbnailRow(_listView, index);
  if (row < 0)
    return;
  LVITEMW item = {};
  item.mask = LVIF_IMAGE;
  item.iItem = row;
  item.iImage = GetCompactFallbackIcon(_compactSystemIconIndices[index]);
  ::SendMessageW(_listView, LVM_SETITEMW, 0, (LPARAM)&item);
}

int CPanel::SetCompactThumbnailIcon(UInt32 index, HICON image, int reusableSlot)
{
  if (!IsCompactThumbnailView() || !_compactThumbnailSlots || !image)
    return -1;
  const int row = FindCompactThumbnailRow(_listView, index);
  if (row < 0)
    return -1;
  const int slot = ImageList_ReplaceIcon(_compactThumbnailSlots, reusableSlot, image);
  if (slot < 0)
    return -1;
  LVITEMW item = {};
  item.mask = LVIF_IMAGE;
  item.iItem = row;
  item.iImage = slot;
  ::SendMessageW(_listView, LVM_SETITEMW, 0, (LPARAM)&item);
  return slot;
}

void CPanel::ChangeCompactZoom(int step)
{
  if (!_compactLayout)
    return;
  const int zoom = MyMax(60, MyMin(_compactZoom + step, 220));
  if (zoom == _compactZoom)
    return;
  const HFONT font = NPawzipStyle::CreateUiFont(MulDiv(13, zoom, 100));
  if (!font)
    return;
  const HFONT old = _compactZoomFont;
  _compactZoomFont = font;
  _compactZoom = zoom;
  ApplyCompactZoom();
  if (old)
    ::DeleteObject(old);
  const int focused = _listView.GetFocusedItem();
  if (focused >= 0)
    ListView_EnsureVisible((HWND)_listView, focused, FALSE);
}

void CPanel::ZoomCompactWithWheel(int delta)
{
  _compactWheelDelta += delta;
  const int steps = _compactWheelDelta / WHEEL_DELTA;
  _compactWheelDelta %= WHEEL_DELTA;
  if (steps)
    ChangeCompactZoom(steps * 20);
}

void CPanel::SetCompactLayout(bool compact)
{
  if (_compactLayout == compact)
    return;
  if (compact)
  {
    _workspaceListViewMode = _listViewMode;
    if (_listViewMode == kListMode_Report)
      for (unsigned i = 0; i < _visibleColumns.Size(); ++i)
        _visibleColumns[i].Width = (UInt32)ListView_GetColumnWidth((HWND)_listView, (int)i);
  }
  else
    _compactListViewMode = _listViewMode;
  _compactLayout = compact;
  _compactWheelDelta = 0;
  SetListViewMode(compact ? _compactListViewMode : _workspaceListViewMode);
  const int show = compact ? SW_HIDE : SW_SHOWNA;
  if (_headerReBar)
    ::ShowWindow(_headerReBar, show);
  else
  {
    ::ShowWindow(_headerToolBar, show);
    ::ShowWindow(_headerComboBox, show);
  }
  RECT client;
  GetClientRect(&client);
  OnSize(0, RECT_SIZE_X(client), RECT_SIZE_Y(client));
}

void CPanel::SetWorkspaceAddressInFrame(bool enabled)
{
  if (_workspaceAddressInFrame == enabled)
    return;
  _workspaceAddressInFrame = enabled;
  const int show = enabled || _compactLayout ? SW_HIDE : SW_SHOWNA;
  if (_headerReBar)
    ::ShowWindow(_headerReBar, show);
  else
  {
    ::ShowWindow(_headerToolBar, show);
    ::ShowWindow(_headerComboBox, show);
  }
  ::ShowWindow(_statusBar, enabled ? SW_HIDE : SW_SHOWNA);
  RECT area;
  GetClientRect(&area);
  OnSize(0, area.right, area.bottom);
}

static LRESULT CALLBACK WorkspaceArchiveHeader(HWND header, UINT message, WPARAM wParam,
    LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
  CPanel &panel = *(CPanel *)data;
  if (message == WM_NCDESTROY)
    ::RemoveWindowSubclass(header, WorkspaceArchiveHeader, id);
  if (panel.UsesWorkspaceArchiveRows())
  {
    if (message == HDM_LAYOUT)
    {
      const LRESULT result = ::DefSubclassProc(header, message, wParam, lParam);
      HDLAYOUT &layout = *(HDLAYOUT *)lParam;
      layout.prc->top -= layout.pwpos->cy;
      layout.pwpos->cy = (NPawzipStyle::Scale(59) + 1) / 2;
      layout.prc->top += layout.pwpos->cy;
      return result;
    }
    if (message == WM_LBUTTONDOWN && (short)LOWORD(lParam) >= NPawzipStyle::Scale(8)
        && (short)LOWORD(lParam) <= NPawzipStyle::Scale(29))
    {
      const int count = panel._listView.GetItemCount();
      panel.SelectAll(ListView_GetSelectedCount((HWND)panel._listView) < count);
      ::InvalidateRect(header, NULL, FALSE);
      return 0;
    }
  }
  return ::DefSubclassProc(header, message, wParam, lParam);
}

bool CPanel::UsesWorkspaceArchiveRows() const
{
  return _workspaceAddressInFrame && !_compactLayout && _listViewMode == kListMode_Report
      && !_workspaceHighContrast && _folder && IsArcFolder();
}

void CPanel::LayoutWorkspaceArchiveRows()
{
  using namespace NPawzipStyle;
  const HWND list = _listView;
  if (!list)
    return;
  const bool archive = UsesWorkspaceArchiveRows();
  const HWND header = ListView_GetHeader(list);
  if (archive && !_workspaceRowSpacing)
    _workspaceRowSpacing = ::ImageList_Create(Scale(1), Scale(46), ILC_COLOR32, 0, 1);
  if (header && _workspaceRowSpacing)
    ::SetWindowSubclass(header, WorkspaceArchiveHeader, 1, (DWORD_PTR)this);
  const HIMAGELIST images = archive && _workspaceRowSpacing ? _workspaceRowSpacing :
      Shell_Get_SysImageList_smallIcons(true);
  if (ListView_GetImageList(list, LVSIL_SMALL) != images)
    ListView_SetImageList(list, images, LVSIL_SMALL);

  const unsigned count = _visibleColumns.Size();
  const PROPID standard[] = {kpidName, kpidSize, kpidPackSize, kWorkspaceCompressionRatio, kpidCRC};
  bool fit = archive && (count == 4 || count == 5);
  for (unsigned i = 0; fit && i < count; ++i)
  {
    const int order = _visibleColumns[i].Order;
    fit = order >= 0 && (unsigned)order < count && _visibleColumns[i].ID == standard[order];
  }
  if (!fit && !_workspaceColumnsFit)
    return;
  _workspaceColumnsFit = fit;
  RECT area = {};
  ::GetClientRect(list, &area);
  const int fractions[] = {0, 5, 7, 9, 11, 12};
  const int available = MyMax((int)area.right, Scale(480));
  for (unsigned i = 0; i < count; ++i)
  {
    const unsigned order = _visibleColumns[i].Order;
    const int width = !fit ? (int)_visibleColumns[i].Width :
        (order + 1 == count ? available : available * fractions[order + 1] / (count == 5 ? 12 : 11))
        - available * fractions[order] / (count == 5 ? 12 : 11);
    if (ListView_GetColumnWidth(list, (int)i) != width)
      ListView_SetColumnWidth(list, (int)i, width);
  }
}

void CPanel::FitQuickViewColumns()
{
  const unsigned count = _visibleColumns.Size();
  if (!_listView || count == 0)
    return;

  int widths[4] = {};
  int total = 0;
  int name = -1;
  bool fit = _compactLayout && _listViewMode == kListMode_Report && count <= ARRAYSIZE(widths);
  if (fit)
    for (unsigned i = 0; i < count; ++i)
    {
      int size;
      switch (_visibleColumns[i].ID)
      {
        case kpidName: name = (int)i; size = 74; break;
        case kpidSize: size = 54; break;
        case kpidPackSize: size = 68; break;
        case kpidMTime: size = 144; break;
        default: fit = false; size = 0; break;
      }
      widths[i] = NPawzipStyle::Scale(size);
      total += widths[i];
    }
  RECT client;
  if (!::GetClientRect(_listView, &client))
    return;
  fit = fit && name >= 0 && total <= client.right;
  if (fit)
    widths[name] += client.right - total;
  if (!fit && !_compactColumnsFit)
    return;
  _compactColumnsFit = fit;
  for (unsigned i = 0; i < count; ++i)
  {
    const int width = fit ? widths[i] : (int)_visibleColumns[i].Width;
    if (ListView_GetColumnWidth((HWND)_listView, (int)i) != width)
      _listView.SetColumnWidth((int)i, width);
  }
}
#endif

void CPanel::SetListViewMode(UInt32 index)
{
  if (index >= 4)
    return;
  _listViewMode = index;
  const LONG_PTR oldStyle = _listView.GetStyle();
  DWORD newStyle = kStyles[index];
  DWORD viewMask = LVS_TYPEMASK;
  #ifndef UNDER_CE
  viewMask |= LVS_AUTOARRANGE;
  if (IsCompactThumbnailView())
    newStyle |= LVS_AUTOARRANGE;
  #endif

  if ((oldStyle & viewMask) != (LONG_PTR)newStyle)
    _listView.SetStyle((oldStyle & ~(LONG_PTR)viewMask) | (LONG_PTR)newStyle);
  #ifndef UNDER_CE
  if (_compactLayout || _compactThumbnailSlots || _compactZoomFont)
    ApplyCompactZoom();
  LayoutWorkspaceArchiveRows();
  FitQuickViewColumns();
  #endif
  // RefreshListCtrlSaveFocused();
  /*
  DWORD tickCount2 = GetTickCount();
  char s[256];
  sprintf(s, "SetStyle = %5d",
      tickCount2 - tickCount1
      );
  OutputDebugStringA(s);
  */

}

void CPanel::ChangeFlatMode()
{
  _flatMode = !_flatMode;
  if (!_parentFolders.IsEmpty())
    _flatModeForArc = _flatMode;
  else
    _flatModeForDisk = _flatMode;
  RefreshListCtrl_SaveFocused();
}

/*
void CPanel::Change_ShowNtfsStrems_Mode()
{
  _showNtfsStrems_Mode = !_showNtfsStrems_Mode;
  if (!_parentFolders.IsEmpty())
    _showNtfsStrems_ModeForArc = _showNtfsStrems_Mode;
  else
    _showNtfsStrems_ModeForDisk = _showNtfsStrems_Mode;
  RefreshListCtrlSaveFocused();
}
*/

void CPanel::Post_Refresh_StatusBar()
{
  if (_processStatusBar)
    PostMsg(kRefresh_StatusBar);
}

void CPanel::AddToArchive()
{
  if (!Is_IO_FS_Folder())
  {
    MessageBox_Error_UnsupportOperation();
    return;
  }
  CRecordVector<UInt32> indices;
  Get_ItemIndices_Operated(indices);
  if (indices.Size() == 0)
  {
    MessageBox_Error_LangID(IDS_SELECT_FILES);
    return;
  }
  UString destCurDirPrefix = GetFsPath();
  if (IsFSDrivesFolder())
    destCurDirPrefix = ROOT_FS_FOLDER;
  UStringVector names;
  GetFilePaths(indices, names);
  UString baseName;
  const UString arcName = CreateArchiveName(names,
      false, // isHash
      NULL,  // CFileInfo *fi
      baseName);
  const HRESULT res = CompressFiles(destCurDirPrefix, arcName, L"",
      true,   // addExtension
      names,
      false,  // email
      true,   // showDialog
      false); // waitFinish
  if (res != S_OK)
  {
    if (destCurDirPrefix.Len() >= MAX_PATH)
      MessageBox_Error_LangID(IDS_MESSAGE_UNSUPPORTED_OPERATION_FOR_LONG_PATH_FOLDER);
  }
  // KillSelection();
}

static UString GetSubFolderNameForExtract2(const UString &arcPath)
{
  int slashPos = arcPath.ReverseFind_PathSepar();
  UString s;
  UString name = arcPath;
  if (slashPos >= 0)
  {
    s = arcPath.Left((unsigned)(slashPos + 1));
    name = arcPath.Ptr((unsigned)(slashPos + 1));
  }
  s += GetSubFolderNameForExtract(name);
  return s;
}


int CPanel::FindDir_InOperatedList(const CRecordVector<UInt32> &operatedIndices) const
{
  const bool *isDirVector = _isDirVector.ConstData();
  const UInt32 *indices = operatedIndices.ConstData();
  const unsigned numItems = operatedIndices.Size();
  for (unsigned i = 0; i < numItems; i++)
    if (isDirVector[indices[i]])
      return (int)i;
  return -1;
}


void CPanel::GetFilePaths(const CRecordVector<UInt32> &operatedIndices, UStringVector &paths) const
{
  paths.ClearAndReserve(operatedIndices.Size());
  UString path = GetFsPath();
  const unsigned prefixLen = path.Len();
  const UInt32 *indices = operatedIndices.ConstData();
  const unsigned numItems = operatedIndices.Size();
  // for (unsigned y = 0; y < 10000; y++, paths.Clear())
  for (unsigned i = 0; i < numItems; i++)
  {
    path.DeleteFrom(prefixLen);
    Add_ItemRelPath2_To_String(indices[i], path);
    // ODS_U(path)
    paths.AddInReserved(path);
  }
}


void CPanel::ExtractArchives()
{
  if (!_parentFolders.IsEmpty())
  {
    _panelCallback->OnCopy(false, false);
    return;
  }
  CRecordVector<UInt32> indices;
  Get_ItemIndices_Operated(indices);
  if (indices.IsEmpty() || FindDir_InOperatedList(indices) != -1)
  {
    MessageBox_Error_LangID(IDS_SELECT_FILES);
    return;
  }
  UStringVector paths;
  GetFilePaths(indices, paths);
  UString outFolder = GetFsPath();
  if (indices.Size() == 1)
    outFolder += GetSubFolderNameForExtract2(GetItemRelPath(indices[0]));
  else
    outFolder.Add_Char('*');
  outFolder.Add_PathSepar();
  
  CContextMenuInfo ci;
  ci.Load();

  ::ExtractArchives(paths, outFolder
      , true   // showDialog
      , false  // elimDup
      , ci.WriteZone
      );
}

/*
static void AddValuePair(UINT resourceID, UInt64 value, UString &s)
{
  AddLangString(s, resourceID);
  char sz[32];
  s += ": ";
  ConvertUInt64ToString(value, sz);
  s += sz;
  s.Add_LF();
}

// now we don't need CThreadTest, since now we call CopyTo for "test command

class CThreadTest: public CProgressThreadVirt
{
  HRESULT ProcessVirt();
public:
  CRecordVector<UInt32> Indices;
  CExtractCallbackImp *ExtractCallbackSpec;
  CMyComPtr<IFolderArchiveExtractCallback> ExtractCallback;
  CMyComPtr<IArchiveFolder> ArchiveFolder;
};

HRESULT CThreadTest::ProcessVirt()
{
  RINOK(ArchiveFolder->Extract(&Indices[0], Indices.Size(),
      true, // includeAltStreams
      false, // replaceAltStreamColon
      NExtract::NPathMode::kFullPathnames,
      NExtract::NOverwriteMode::kAskBefore,
      NULL, // path
      BoolToInt(true), // testMode
      ExtractCallback));
  if (ExtractCallbackSpec->IsOK())
  {
    UString s;
    AddValuePair(IDS_PROP_FOLDERS, ExtractCallbackSpec->NumFolders, s);
    AddValuePair(IDS_PROP_FILES, ExtractCallbackSpec->NumFiles, s);
    // AddValuePair(IDS_PROP_SIZE, ExtractCallbackSpec->UnpackSize, s);
    // AddSizePair(IDS_COMPRESSED_COLON, Stat.PackSize, s);
    s.Add_LF();
    AddLangString(s, IDS_MESSAGE_NO_ERRORS);
    FinalMessage.OkMessage.Message = s;
  }
  return S_OK;
}

static void AddSizePair(UInt32 langID, UInt64 value, UString &s)
{
  char sz[32];
  AddLangString(s, langID);
  s += L' ';
  ConvertUInt64ToString(value, sz);
  s += sz;
  ConvertUInt64ToString(value >> 20, sz);
  s += " (";
  s += sz;
  s += " MB)";
  s.Add_LF();
}
*/

void CPanel::TestArchives()
{
  CRecordVector<UInt32> indices;
  Get_ItemIndices_OperSmart(indices);
  CMyComPtr<IArchiveFolder> archiveFolder;
  _folder.QueryInterface(IID_IArchiveFolder, &archiveFolder);
  if (archiveFolder)
  {
    CCopyToOptions options;
    options.streamMode = true;
    options.showErrorMessages = true;
    options.testMode = true;

    UStringVector messages;
    HRESULT res = CopyTo(options, indices, &messages);
    if (res != S_OK)
    {
      if (res != E_ABORT)
        MessageBox_Error_HRESULT(res);
    }
    return;

    /*
    {
    CThreadTest extracter;

    extracter.ArchiveFolder = archiveFolder;
    extracter.ExtractCallbackSpec = new CExtractCallbackImp;
    extracter.ExtractCallback = extracter.ExtractCallbackSpec;
    extracter.ExtractCallbackSpec->ProgressDialog = &extracter.ProgressDialog;
    if (!_parentFolders.IsEmpty())
    {
      const CFolderLink &fl = _parentFolders.Back();
      extracter.ExtractCallbackSpec->PasswordIsDefined = fl.UsePassword;
      extracter.ExtractCallbackSpec->Password = fl.Password;
    }

    if (indices.IsEmpty())
      return;

    extracter.Indices = indices;
    
    const UString title = LangString(IDS_PROGRESS_TESTING);
    
    extracter.ProgressDialog.CompressingMode = false;
    extracter.ProgressDialog.MainWindow = GetParent();
    extracter.ProgressDialog.MainTitle = Z7_UI_PRODUCT_NAME; // LangString(IDS_APP_TITLE);
    extracter.ProgressDialog.MainAddTitle = title + L' ';
    
    extracter.ExtractCallbackSpec->OverwriteMode = NExtract::NOverwriteMode::kAskBefore;
    extracter.ExtractCallbackSpec->Init();
    
    if (extracter.Create(title, GetParent()) != S_OK)
      return;
    
    }
    RefreshTitleAlways();
    return;
    */
  }

  if (!IsFSFolder())
  {
    MessageBox_Error_UnsupportOperation();
    return;
  }
  UStringVector paths;
  GetFilePaths(indices, paths);
  if (paths.IsEmpty())
  {
    MessageBox_Error_LangID(IDS_SELECT_FILES);
    return;
  }
  ::TestArchives(paths);
}
