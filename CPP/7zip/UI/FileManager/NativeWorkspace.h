// NativeWorkspace.h - client area of the Win32 workspace frame.

namespace {

using namespace NPawzipStyle;

const int kWorkspaceFirstTab = 3220;
const int kWorkspaceTabLimit = 12;
const int kWorkspaceThemeFirst = IDM_WORKSPACE_FIRST_THEME;
const int kWorkspaceCloseTab = kWorkspaceThemeFirst + kGlassThemeCount;

struct CWorkspaceTab
{
  UString Caption;
  UStringVector Paths;
  unsigned Position = 0;
};

CObjectVector<CWorkspaceTab> g_WorkspaceTabs;
unsigned g_WorkspaceTab = 0;
bool g_MovingThroughHistory;
RECT g_WorkspaceAddressBounds;
RECT g_WorkspaceSearchBounds;
RECT g_WorkspaceFooter;
RECT g_WorkspaceSelectionBounds;
int g_WorkspaceSelectionLabelRight;
unsigned g_WorkspaceSelectionCount;
UInt64 g_WorkspaceSelectionSize;

LRESULT CALLBACK WorkspaceAddressProcedure(HWND address, UINT message, WPARAM wParam,
    LPARAM lParam, UINT_PTR id, DWORD_PTR)
{
  if (message == WM_NCDESTROY)
    ::RemoveWindowSubclass(address, WorkspaceAddressProcedure, id);
  if ((message == WM_PAINT || message == WM_PRINT || message == WM_PRINTCLIENT)
      && ::GetFocus() != address && !IsHighContrast())
  {
    const CPanel &panel = g_App.GetFocusedPanel();
    if (!panel._parentFolders.IsEmpty())
    {
      const CFolderLink &link = panel._parentFolders.Front();
      const UString &path = panel._currentFolderPrefix;
      UString display = path;
      UString parent;
      if (!link.VirtualPath.IsEmpty() && path.IsPrefixedBy_NoCase(link.VirtualPath))
      {
        const unsigned start = (unsigned)(link.VirtualPath.ReverseFind_PathSepar() + 1);
        parent = path.Left(start);
        display = path.Ptr(start);
      }
      while (!display.IsEmpty() && IS_PATH_SEPAR(display.Back()))
        display.DeleteBack();
      PAINTSTRUCT paint;
      const HDC dc = message == WM_PAINT ? ::BeginPaint(address, &paint) : (HDC)wParam;
      RECT area;
      ::GetClientRect(address, &area);
      DrawAtmosphere(address, dc, area, kAtmosphereInput);
      const int saved = ::SaveDC(dc);
      ::SelectObject(dc, StyleFonts().Body);
      ::SetTextColor(dc, Ink());
      ::SetBkMode(dc, TRANSPARENT);
      if (!parent.IsEmpty())
      {
        SIZE size = {};
        ::GetTextExtentPoint32W(dc, parent, parent.Len(), &size);
        RECT prefix = area;
        prefix.right = MyMin(area.right / 2, size.cx);
        if (prefix.right >= Scale(85))
        {
          ::SetTextColor(dc, MutedInk());
          ::DrawTextW(dc, parent, -1, &prefix, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
          area.left = prefix.right + Scale(8);
          ::SetTextColor(dc, Ink());
        }
      }
      ::DrawTextW(dc, display, -1, &area, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
      ::RestoreDC(dc, saved);
      if (message == WM_PAINT)
        ::EndPaint(address, &paint);
      return 0;
    }
  }
  const LRESULT result = ::DefSubclassProc(address, message, wParam, lParam);
  if (message == WM_SETFOCUS || message == WM_KILLFOCUS)
    ::InvalidateRect(address, NULL, FALSE);
  return result;
}

static int WorkspaceTitleHeight() { return Scale(41); }
static int WorkspaceCommandTop() { return (Scale(153) + 1) / 2; }
static int WorkspaceNavigationTop() { return (Scale(247) + 1) / 2; }
static int WorkspaceHeaderHeight() { return (Scale(337) + 1) / 2; }
static int WorkspaceFooterHeight() { return Scale(33); }
static int WorkspaceCaptionWidth() { return Scale(46); }

struct CWorkspaceButton
{
  int Id;
  EPawzipToolbarGlyph Icon;
  const wchar_t *English;
  const wchar_t *Chinese;
  int Width;
  bool Label;
};

const CWorkspaceButton kWorkspaceButtons[] =
{
  {IDC_WORKSPACE_OPEN, kGlyphPlus, L"Open archive", L"打开压缩包", 29, false},
  {IDC_WORKSPACE_SMART, kGlyphExtract, L"Smart extract", L"智能解压", 102, true},
  {IDC_WORKSPACE_EXTRACT, kGlyphMove, L"Extract to…", L"解压到…", 95, true},
  {IDC_WORKSPACE_NEW, kGlyphDocument, L"New archive", L"新建压缩", 98, true},
  {IDC_WORKSPACE_ADD, kGlyphAdd, L"Add", L"添加", 68, true},
  {IDC_WORKSPACE_TEST, kGlyphTest, L"Test", L"校验", 68, true},
  {IDC_WORKSPACE_DELETE, kGlyphDelete, L"Delete", L"删除", 68, true},
  {IDC_WORKSPACE_PROPERTIES, kGlyphInfo, L"Properties", L"属性", 68, true},
  {IDC_WORKSPACE_NAV_TOGGLE, kGlyphList, L"Navigation pane", L"导航窗格", 32, false},
  {IDC_WORKSPACE_BACK, kGlyphChevronLeft, L"Back", L"后退", 30, false},
  {IDC_WORKSPACE_FORWARD, kGlyphChevronRight, L"Forward", L"前进", 30, false},
  {IDC_WORKSPACE_PARENT, kGlyphParent, L"Up", L"上一级", 30, false},
  {IDC_WORKSPACE_REFRESH, kGlyphRefresh, L"Refresh", L"刷新", 28, false},
  {IDC_WORKSPACE_PREVIEW, kGlyphPreview, L"Preview pane", L"预览窗格", 90, true},
  {IDC_WORKSPACE_DETAILS, kGlyphList, L"List", L"列表", 27, false},
  {IDC_WORKSPACE_GRID, kGlyphThumbnails, L"Icons", L"图标", 27, false},
  {IDC_WORKSPACE_DESIGN_SPEC, kGlyphInfo, L"Design guide", L"设计规范", 82, true},
  {IDC_WORKSPACE_EXTRACT_SELECTION, kGlyphExtract, L"Extract selected", L"仅解压选中", 126, true},
  {IDC_WORKSPACE_CLEAR_SELECTION, kGlyphClose, L"Clear selection", L"取消选择", 119, true},
};

const CWorkspaceButton *WorkspaceButton(int id)
{
  for (const CWorkspaceButton &button : kWorkspaceButtons)
    if (button.Id == id)
      return &button;
  return NULL;
}

const wchar_t *WorkspaceThemeName(unsigned theme)
{
  const wchar_t *const names[kGlassThemeCount] = {
    FeatureText(L"Aurora", L"极光"),
    FeatureText(L"Glacier", L"冰川"),
    FeatureText(L"Frost", L"霜白"),
    FeatureText(L"Endfield Dark", L"终末地深色"),
    FeatureText(L"Endfield Light", L"终末地浅色")
  };
  return names[theme];
}

bool UpdateWorkspaceActions(HWND window)
{
  if (g_CompactMode)
    return false;
  const CPanel &panel = g_App.GetFocusedPanel();
  if (!panel.PanelCreated)
    return false;
  CRecordVector<UInt32> selected;
  panel.Get_ItemIndices_Selected(selected);
  ::EnableWindow(::GetDlgItem(window, IDC_WORKSPACE_DELETE),
      panel.DoesItSupportOperations() && !selected.IsEmpty());
  ::EnableWindow(::GetDlgItem(window, IDC_WORKSPACE_TEST), panel.IsArcFolder() || !selected.IsEmpty());
  const unsigned count = panel.CanExtractCompact() && g_App.NumPanels == 1 ? selected.Size() : 0;
  const bool layoutChanged = (g_WorkspaceSelectionCount != 0) != (count != 0);
  g_WorkspaceSelectionCount = count;
  g_WorkspaceSelectionSize = 0;
  if (count != 0)
    for (unsigned i = 0; i < selected.Size(); ++i)
      g_WorkspaceSelectionSize += panel.GetItemSize(selected[i]);
  ::InvalidateRect(window, &g_WorkspaceSelectionBounds, FALSE);
  return layoutChanged;
}

int LayoutWorkspaceSelection(HWND window, int x, int bottom, int width, bool visible)
{
  const int height = visible ? Scale(39) : 0;
  const int buttonWidth = Scale(width >= Scale(530) ? 126 : 32);
  const int y = bottom - height;
  PlacePane(::GetDlgItem(window, IDC_WORKSPACE_EXTRACT_SELECTION),
      x + width - 2 * buttonWidth - Scale(13), y + Scale(3), buttonWidth, Scale(28), visible);
  PlacePane(::GetDlgItem(window, IDC_WORKSPACE_CLEAR_SELECTION),
      x + width - buttonWidth - Scale(8), y + Scale(3), buttonWidth, Scale(28), visible);
  ::SetRect(&g_WorkspaceSelectionBounds, x, y, x + width, bottom);
  g_WorkspaceSelectionLabelRight = x + width - 2 * buttonWidth - Scale(15);
  return height;
}

void CreateWorkspaceChrome(HWND window)
{
  for (const CWorkspaceButton &button : kWorkspaceButtons)
  {
    const HWND control = ::CreateWindowExW(0, L"BUTTON", FeatureText(button.English, button.Chinese),
        WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, window,
        (HMENU)(UINT_PTR)button.Id, g_hInstance, NULL);
    ::SendMessage(control, WM_SETFONT, (WPARAM)StyleFonts().Body, FALSE);
    InstallKubaiButtonMotion(control, button.Icon);
  }
  for (int i = 0; i < kWorkspaceTabLimit; ++i)
  {
    const HWND tab = ::CreateWindowExW(0, L"BUTTON", NULL, WS_CHILD | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, window, (HMENU)(UINT_PTR)(kWorkspaceFirstTab + i), g_hInstance, NULL);
    InstallKubaiButtonMotion(tab, kGlyphDocument);
  }
  for (unsigned theme = 0; theme <= kThemeFrost; ++theme)
    ::CreateWindowExW(0, L"BUTTON", WorkspaceThemeName(theme),
        WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, window,
        (HMENU)(UINT_PTR)(kWorkspaceThemeFirst + theme), g_hInstance, NULL);
  const HWND address = ::CreateWindowExW(0, L"EDIT", NULL,
      WS_CHILD | WS_TABSTOP | WS_CLIPSIBLINGS | ES_AUTOHSCROLL, 0, 0, 0, 0, window,
      (HMENU)(UINT_PTR)IDC_WORKSPACE_ADDRESS, g_hInstance, NULL);
  ApplyInputTheme(address);
  ::SendMessage(address, WM_SETFONT, (WPARAM)StyleFonts().Body, FALSE);
  ::SetWindowSubclass(address, WorkspaceAddressProcedure, 1, 0);
}

void LayoutWorkspaceTabs(HWND window, int width, bool visible)
{
  int x = Scale(39);
  const int area = MyMax(0, width - 3 * WorkspaceCaptionWidth() - x - Scale(52));
  const unsigned count = g_WorkspaceTabs.Size();
  const unsigned shown = MyMin(count, (unsigned)MyMax(1, area / Scale(100)));
  const unsigned first = count > shown && g_WorkspaceTab >= shown ? g_WorkspaceTab - shown + 1 : 0;
  const int maxTabWidth = MyMin(Scale(205), area / (int)MyMax(shown, 1u));
  for (unsigned i = 0; i < (unsigned)kWorkspaceTabLimit; ++i)
  {
    const HWND tab = ::GetDlgItem(window, kWorkspaceFirstTab + i);
    const bool show = visible && first <= i && i < first + shown;
    if (show)
    {
      ::SetWindowTextW(tab, g_WorkspaceTabs[i].Caption);
      SIZE text = {};
      const HDC dc = ::GetDC(tab);
      if (dc)
      {
        const HGDIOBJ font = ::SelectObject(dc, StyleFonts().Body);
        ::GetTextExtentPoint32W(dc, g_WorkspaceTabs[i].Caption, g_WorkspaceTabs[i].Caption.Len(), &text);
        ::SelectObject(dc, font);
        ::ReleaseDC(tab, dc);
      }
      const int padding = Scale(count > 1 ? 70 : 58);
      const int tabWidth = MyMin(maxTabWidth, MyMax(Scale(100), (int)text.cx + padding));
      PlacePane(tab, x, Scale(8), tabWidth, WorkspaceTitleHeight() - Scale(8), true);
      ::InvalidateRect(tab, NULL, FALSE);
      x += tabWidth + Scale(4);
    }
    else
      ::ShowWindow(tab, SW_HIDE);
  }
  PlacePane(::GetDlgItem(window, IDC_WORKSPACE_OPEN), x + Scale(2), Scale(7), Scale(29), Scale(29), visible);
}

void UpdateWorkspacePath(HWND window)
{
  const HWND address = ::GetDlgItem(window, IDC_WORKSPACE_ADDRESS);
  if (!address)
    return;
  const CPanel &panel = g_App.GetFocusedPanel();
  if (!panel.PanelCreated)
    return;
  const UString &path = panel._currentFolderPrefix;
  ::SetWindowTextW(address, path);
  if (g_WorkspaceTabs.IsEmpty())
    g_WorkspaceTabs.AddNew();
  CWorkspaceTab &tab = g_WorkspaceTabs[g_WorkspaceTab];
  if (!g_MovingThroughHistory && (tab.Paths.IsEmpty() || tab.Paths[tab.Position] != path))
  {
    if (!tab.Paths.IsEmpty())
      tab.Paths.DeleteFrom(tab.Position + 1);
    tab.Position = tab.Paths.Add(path);
  }
  UString caption = panel._parentFolders.IsEmpty() ? path : panel._parentFolders.Front().RelPath;
  while (!caption.IsEmpty() && IS_PATH_SEPAR(caption.Back()))
    caption.DeleteBack();
  if (!caption.IsEmpty())
    caption.DeleteFrontal((unsigned)(caption.ReverseFind_PathSepar() + 1));
  if (caption.IsEmpty())
    caption = FeatureText(L"Workspace", L"工作区");
  tab.Caption = caption;
  RECT client;
  ::GetClientRect(window, &client);
  LayoutWorkspaceTabs(window, client.right, !g_CompactMode);
  ::EnableWindow(::GetDlgItem(window, IDC_WORKSPACE_BACK), tab.Position > 0);
  ::EnableWindow(::GetDlgItem(window, IDC_WORKSPACE_FORWARD), tab.Position + 1 < tab.Paths.Size());
  if (UpdateWorkspaceActions(window))
    g_App.MoveSubWindows(false);
  ::InvalidateRect(window, &g_WorkspaceFooter, FALSE);
}

void LayoutWorkspaceChrome(HWND window, int width, int height, bool visible)
{
  LayoutWorkspaceTabs(window, width, visible);
  const bool narrow = width < Scale(835);
  const int themeWidth = Scale(40);
  const int specX = width - Scale(95);
  const int themeX = specX - Scale(11) - 3 * themeWidth;
  for (unsigned i = 0; i <= kThemeFrost; ++i)
    PlacePane(::GetDlgItem(window, kWorkspaceThemeFirst + i), themeX + i * themeWidth,
        WorkspaceTitleHeight() + Scale(7), themeWidth, Scale(22), visible);
  LayoutPawzipMenuBar(MyMax(0, themeX - Scale(6)), visible);
  const int commandTop = WorkspaceCommandTop() + Scale(8);
  int commandX = Scale(13);
  const int searchWidth = MyMin(Scale(256), width / 3);
  const int searchX = width - searchWidth - Scale(13);
  const int navTop = WorkspaceNavigationTop() + Scale(6);
  const int footTop = height - WorkspaceFooterHeight();
  for (const CWorkspaceButton &button : kWorkspaceButtons)
  {
    const HWND control = ::GetDlgItem(window, button.Id);
    if (!visible)
    {
      ::ShowWindow(control, SW_HIDE);
      continue;
    }
    const bool secondary = button.Id == IDC_WORKSPACE_TEST || button.Id == IDC_WORKSPACE_DELETE
        || button.Id == IDC_WORKSPACE_PROPERTIES;
    const int w = Scale(narrow && secondary ? 32 : button.Width);
    switch (button.Id)
    {
      case IDC_WORKSPACE_OPEN:
      case IDC_WORKSPACE_EXTRACT_SELECTION:
      case IDC_WORKSPACE_CLEAR_SELECTION:
        break;
      case IDC_WORKSPACE_BACK:
      case IDC_WORKSPACE_FORWARD:
      case IDC_WORKSPACE_PARENT:
        PlacePane(control, Scale(13 + (button.Id - IDC_WORKSPACE_BACK) * 30), navTop + Scale(2), Scale(28), Scale(28), true);
        break;
      case IDC_WORKSPACE_REFRESH:
        PlacePane(control, Scale(103), navTop + Scale(2), w, Scale(28), true);
        break;
      case IDC_WORKSPACE_NAV_TOGGLE:
        PlacePane(control, width - Scale(141), commandTop, w, Scale(30), width < Scale(1024));
        break;
      case IDC_WORKSPACE_PREVIEW:
        PlacePane(control, width - w - Scale(13), commandTop, w, Scale(30), true);
        break;
      case IDC_WORKSPACE_DETAILS:
      case IDC_WORKSPACE_GRID:
        PlacePane(control, width - w - Scale(button.Id == IDC_WORKSPACE_GRID ? 14 : 45),
            footTop + Scale(3), w, Scale(27), true);
        break;
      case IDC_WORKSPACE_DESIGN_SPEC:
        PlacePane(control, specX, WorkspaceTitleHeight() + Scale(6), w, Scale(24), true);
        break;
      default:
        PlacePane(control, commandX, commandTop, w, Scale(30), true);
        commandX += w + Scale(button.Id == IDC_WORKSPACE_NEW ? 21 : 6);
        break;
    }
  }
  const HWND address = ::GetDlgItem(window, IDC_WORKSPACE_ADDRESS);
  if (!visible)
  {
    ::ShowWindow(address, SW_HIDE);
    ::SetRectEmpty(&g_WorkspaceFooter);
    return;
  }
  ::SetRect(&g_WorkspaceAddressBounds, Scale(139), navTop, searchX - Scale(8), navTop + Scale(32));
  ::SetRect(&g_WorkspaceSearchBounds, searchX, navTop, width - Scale(13), navTop + Scale(32));
  ::SetRect(&g_WorkspaceFooter, 0, footTop, width, height);
  const int fontHeight = Scale(20);
  PlacePane(address, g_WorkspaceAddressBounds.left + Scale(32), navTop + (Scale(32) - fontHeight) / 2,
      MyMax(0, (int)RECT_SIZE_X(g_WorkspaceAddressBounds) - Scale(42)), fontHeight, true);
}

bool TraceWorkspaceTab(HDC dc, const RECT &area, bool closed)
{
  const LONG baseline = area.bottom - 1;
  const LONG wing = Scale(8);
  const LONG shoulder = Scale(7);
  const LONG left = area.left + wing;
  const LONG right = area.right - wing - 1;
  const LONG top = area.top + 1;
  if (!::BeginPath(dc))
    return false;
  ::MoveToEx(dc, area.left, baseline, NULL);
  const POINT start[] = {
    {area.left + wing / 2, baseline}, {left, baseline - wing / 2}, {left, baseline - wing},
  };
  ::PolyBezierTo(dc, start, Z7_ARRAY_SIZE(start));
  ::LineTo(dc, left, top + shoulder);
  const POINT upperLeft[] = {
    {left, top + shoulder / 2}, {left + shoulder / 2, top}, {left + shoulder, top},
  };
  ::PolyBezierTo(dc, upperLeft, Z7_ARRAY_SIZE(upperLeft));
  ::LineTo(dc, right - shoulder, top);
  const POINT upperRight[] = {
    {right - shoulder / 2, top}, {right, top + shoulder / 2}, {right, top + shoulder},
  };
  ::PolyBezierTo(dc, upperRight, Z7_ARRAY_SIZE(upperRight));
  ::LineTo(dc, right, baseline - wing);
  const POINT end[] = {
    {right, baseline - wing / 2}, {area.right - wing / 2, baseline}, {area.right, baseline},
  };
  ::PolyBezierTo(dc, end, Z7_ARRAY_SIZE(end));
  if (closed)
  {
    ::LineTo(dc, area.right, area.bottom);
    ::LineTo(dc, area.left, area.bottom);
    ::CloseFigure(dc);
  }
  return ::EndPath(dc) != FALSE;
}

void PaintWorkspaceTab(const DRAWITEMSTRUCT &draw, bool active, bool highContrast, bool hot)
{
  const RECT area = draw.rcItem;
  const HDC dc = draw.hDC;
  const COLORREF edge = highContrast ? ::GetSysColor(COLOR_BTNTEXT) : Line();
  if (highContrast)
    Fill(dc, area, ::GetSysColor(COLOR_BTNFACE));
  else
    DrawAtmosphere(draw.hwndItem, dc, area, kAtmosphereTitle);
  if (!active)
  {
    if (hot && !highContrast)
    {
      const RECT hover = {area.left + Scale(8), area.top + 1, area.right - Scale(8), area.bottom - 1};
      DrawAtmosphere(draw.hwndItem, dc, hover, kAtmosphereTitleHover, Scale(12));
    }
    const RECT rule = {area.left, area.bottom - 1, area.right, area.bottom};
    Fill(dc, rule, edge);
    return;
  }
  const int saved = ::SaveDC(dc);
  if (!saved)
    return;
  if (TraceWorkspaceTab(dc, area, true) && ::SelectClipPath(dc, RGN_AND))
  {
    if (highContrast)
      Fill(dc, area, ::GetSysColor(COLOR_HIGHLIGHT));
    else
      DrawAtmosphere(draw.hwndItem, dc, area, kAtmosphereTab);
  }
  ::RestoreDC(dc, saved);
  const HPEN pen = ::CreatePen(PS_SOLID, 1, edge);
  if (pen)
  {
    const HGDIOBJ previous = ::SelectObject(dc, pen);
    if (TraceWorkspaceTab(dc, area, false))
      ::StrokePath(dc);
    ::SelectObject(dc, previous);
    ::DeleteObject(pen);
  }
}

bool DrawWorkspaceButton(HWND window, const DRAWITEMSTRUCT &draw)
{
  const int id = draw.CtlID;
  const CWorkspaceButton *button = WorkspaceButton(id);
  const bool tab = id >= kWorkspaceFirstTab && id < kWorkspaceFirstTab + kWorkspaceTabLimit;
  const bool theme = id >= kWorkspaceThemeFirst && id < kWorkspaceThemeFirst + kGlassThemeCount;
  if (!button && !tab && !theme)
    return false;
  const HDC dc = draw.hDC;
  const RECT area = draw.rcItem;
  const bool highContrast = IsHighContrast();
  const bool pressed = (draw.itemState & ODS_SELECTED) != 0;
  const bool disabled = (draw.itemState & ODS_DISABLED) != 0;
  POINT mouse;
  ::GetCursorPos(&mouse);
  ::ScreenToClient(draw.hwndItem, &mouse);
  const bool hot = !disabled && ::PtInRect(&area, mouse);
  const bool primary = id == IDC_WORKSPACE_SMART;
  const bool active = theme ? id - kWorkspaceThemeFirst == (int)CurrentGlassTheme() :
      tab ? id == kWorkspaceFirstTab + (int)g_WorkspaceTab :
      id == IDC_WORKSPACE_NAV_TOGGLE ? g_App.IsNavigationOpen() :
      id == IDC_WORKSPACE_PREVIEW ? g_App.IsImagePreviewOpen() :
      id == IDC_WORKSPACE_DETAILS || id == IDC_WORKSPACE_GRID
          ? (g_App.GetFocusedPanel().GetWorkspaceListViewMode() == 0) == (id == IDC_WORKSPACE_GRID) : false;
  const bool titleLayer = tab || id == IDC_WORKSPACE_OPEN || id == IDC_WORKSPACE_DETAILS || id == IDC_WORKSPACE_GRID;
  const bool navigationLayer = (id >= IDC_WORKSPACE_BACK && id <= IDC_WORKSPACE_PARENT) || id == IDC_WORKSPACE_REFRESH;
  const EAtmosphericLayer layer = theme || id == IDC_WORKSPACE_DESIGN_SPEC ? kAtmosphereMenu : titleLayer ? kAtmosphereTitle :
      navigationLayer ? kAtmosphereGlass : kAtmosphereCommand;
  if (tab)
    PaintWorkspaceTab(draw, active, highContrast, hot);
  else if (highContrast)
    Fill(dc, area, ::GetSysColor(active || primary ? COLOR_HIGHLIGHT : COLOR_BTNFACE));
  else
  {
    DrawAtmosphere(draw.hwndItem, dc, area, layer);
    if (theme && (active || hot))
      RoundedMaterial(dc, area, Scale(6), active ? PrimaryAction() : Raised(),
          active ? PrimaryAction() : Raised(), Line());
    else if (primary)
    {
      COLORREF face = PrimaryAction();
      if (IsEndfieldTheme())
        face = pressed ? Blend(face, Shadow(), 12) : hot ? AccentHover() : face;
      else if (hot || pressed)
        face = Blend(face, Accent(), pressed ? 30 : 14);
      RoundedMaterial(dc, area, Scale(6), face, face, CLR_INVALID);
    }
    else if (active || hot || pressed || id == IDC_WORKSPACE_EXTRACT || id == IDC_WORKSPACE_NEW ||
        id == IDC_WORKSPACE_PREVIEW || id == IDC_WORKSPACE_DESIGN_SPEC || id == IDC_WORKSPACE_EXTRACT_SELECTION)
      DrawAtmosphere(draw.hwndItem, dc, area, titleLayer ? kAtmosphereTitleHover :
          navigationLayer ? kAtmosphereNavigationHover :
          hot || pressed ? kAtmosphereCommandHover : kAtmosphereSubtle, Scale(12));
  }
  const COLORREF ink = highContrast ? ::GetSysColor(active || primary ? COLOR_HIGHLIGHTTEXT : COLOR_BTNTEXT)
      : disabled ? Blend(MutedInk(), Workspace(), 50) : (primary || (theme && active)) ? OnAccent()
      : tab && !active ? MutedInk() : Ink();
  if (theme)
  {
    const int saved = ::SaveDC(dc);
    static const HFONT themeFont = CreateUiFont(11, FW_SEMIBOLD);
    ::SelectObject(dc, themeFont);
    ::SetBkMode(dc, TRANSPARENT);
    ::SetTextColor(dc, ink);
    RECT label = area;
    ::DrawTextW(dc, WorkspaceThemeName(id - kWorkspaceThemeFirst), -1, &label,
        DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    ::RestoreDC(dc, saved);
    if ((draw.itemState & ODS_FOCUS) && !(draw.itemState & ODS_NOFOCUSRECT))
      FocusRing(dc, area, Scale(6));
    return true;
  }
  const bool hasLabel = tab || (button->Label && area.right >= Scale(48));
  const int icon = Scale(15);
  const int x = hasLabel ? Scale(tab ? 18 : 9) : (area.right - icon) / 2;
  const int y = (area.bottom - icon) / 2;
  const COLORREF glyphInk = !highContrast && !disabled && !primary && (tab || id == IDC_WORKSPACE_EXTRACT)
      ? AccentInk() : ink;
  DrawKubaiButtonGlyph(draw.hwndItem, dc, tab ? kGlyphDocument : button->Icon, x, y, icon, glyphInk);
  if (hasLabel)
  {
    wchar_t label[512] = {};
    ::GetWindowTextW(draw.hwndItem, label, Z7_ARRAY_SIZE(label));
    const int saved = ::SaveDC(dc);
    static const HFONT smallFont = CreateUiFont(12);
    static const HFONT primaryFont = CreateUiFont(13, FW_SEMIBOLD);
    ::SelectObject(dc, primary ? primaryFont :
        (id == IDC_WORKSPACE_DESIGN_SPEC || id == IDC_WORKSPACE_PREVIEW) ? smallFont : StyleFonts().Body);
    ::SetTextColor(dc, ink);
    ::SetBkMode(dc, TRANSPARENT);
    RECT text = {x + icon + Scale(id == IDC_WORKSPACE_DESIGN_SPEC ? 3 : 5), 0,
        area.right - Scale(tab ? (active && g_WorkspaceTabs.Size() > 1 ? 28 : 14) : 4), area.bottom};
    ::DrawTextW(dc, label, -1, &text, DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    ::RestoreDC(dc, saved);
  }
  if (tab && active && g_WorkspaceTabs.Size() > 1)
    DrawPawzipToolbarGlyph(dc, kGlyphClose, area.right - Scale(25), y, Scale(12), MutedInk());
  if ((draw.itemState & ODS_FOCUS) && !(draw.itemState & ODS_NOFOCUSRECT))
    FocusRing(dc, area, Scale(8));
  UNUSED_VAR(window)
  return true;
}

bool PickWorkspaceFile(HWND window, UString &path, bool archive)
{
  wchar_t filename[32768] = {};
  OPENFILENAMEW picker = {};
  picker.lStructSize = sizeof(picker);
  picker.hwndOwner = window;
  picker.lpstrFilter = archive ? L"Archives\0*.7z;*.zip;*.rar;*.tar;*.gz;*.xz;*.bz2;*.zst;*.cab;*.iso;*.wim\0All files\0*.*\0" : L"All files\0*.*\0";
  picker.lpstrFile = filename;
  picker.nMaxFile = Z7_ARRAY_SIZE(filename);
  picker.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
  if (!::GetOpenFileNameW(&picker))
    return false;
  path = filename;
  return true;
}

void ActivateWorkspaceTab(HWND window, unsigned index)
{
  if (index >= g_WorkspaceTabs.Size())
    return;
  g_WorkspaceTab = index;
  const CWorkspaceTab &tab = g_WorkspaceTabs[index];
  if (!tab.Paths.IsEmpty())
  {
    g_MovingThroughHistory = true;
    g_App.GetFocusedPanel().BindToPathAndRefresh(tab.Paths[tab.Position]);
    g_MovingThroughHistory = false;
  }
  UpdateWorkspacePath(window);
}

bool HandleNativeWorkspaceCommand(HWND window, unsigned id, HWND source)
{
  if (g_CompactMode)
    return false;
  CPanel &panel = g_App.GetFocusedPanel();
  if (id == kWorkspaceCloseTab)
  {
    if (g_WorkspaceTabs.Size() > 1)
    {
      g_WorkspaceTabs.Delete(g_WorkspaceTab);
      ActivateWorkspaceTab(window, MyMin(g_WorkspaceTab, g_WorkspaceTabs.Size() - 1));
    }
    return true;
  }
  if (id >= kWorkspaceFirstTab && id < kWorkspaceFirstTab + kWorkspaceTabLimit)
  {
    const unsigned index = id - kWorkspaceFirstTab;
    POINT cursor;
    RECT button;
    ::GetCursorPos(&cursor);
    if (source && index == g_WorkspaceTab && ::GetWindowRect(source, &button)
        && ::PtInRect(&button, cursor) && cursor.x >= button.right - Scale(30))
      return HandleNativeWorkspaceCommand(window, kWorkspaceCloseTab, NULL);
    if (index != g_WorkspaceTab)
      ActivateWorkspaceTab(window, index);
    return true;
  }
  if (id >= kWorkspaceThemeFirst && id < kWorkspaceThemeFirst + kGlassThemeCount)
  {
    SetGlassTheme(id - kWorkspaceThemeFirst);
    ::SendMessage(window, WM_SYSCOLORCHANGE, 0, 0);
    return true;
  }
  switch (id)
  {
    case IDC_WORKSPACE_OPEN:
    {
      UString path;
      if (g_WorkspaceTabs.Size() < kWorkspaceTabLimit && PickWorkspaceFile(window, path, true))
      {
        g_WorkspaceTab = g_WorkspaceTabs.Size();
        g_WorkspaceTabs.AddNew();
        panel.BindToPathAndRefresh(path);
        UpdateWorkspacePath(window);
      }
      break;
    }
    case IDC_WORKSPACE_SMART:
    case IDC_WORKSPACE_EXTRACT:
      if (panel.CanExtractCompact())
      {
        const HRESULT result = panel.ExtractCompact(id == IDC_WORKSPACE_SMART ? kCompactExtractSmart : kCompactExtractChoose);
        if (result != S_OK && result != E_ABORT)
          panel.MessageBox_Error_HRESULT(result);
      }
      else
        g_App.ExtractArchives();
      break;
    case IDC_WORKSPACE_NEW:
      if (panel.Is_IO_FS_Folder())
        g_App.AddToArchive();
      else
      {
        UString sourcePath;
        if (PickWorkspaceFile(window, sourcePath, false))
        {
          UStringVector sources;
          sources.Add(sourcePath);
          const int slash = sourcePath.ReverseFind_PathSepar();
          const UString prefix = sourcePath.Left(slash + 1);
          const UString name = sourcePath.Ptr(slash + 1);
          CompressFiles(prefix, name, L"", true, sources, false, true, false);
        }
      }
      break;
    case IDC_WORKSPACE_ADD:
      if (panel.CanExtractCompact())
      {
        UString path;
        if (PickWorkspaceFile(window, path, false))
        {
          UStringVector sources;
          sources.Add(path);
          panel.CopyFromNoAsk(false, sources);
        }
      }
      else
        g_App.AddToArchive();
      break;
    case IDC_WORKSPACE_TEST: g_App.TestArchives(); break;
    case IDC_WORKSPACE_DELETE:
    {
      CRecordVector<UInt32> selected;
      panel.Get_ItemIndices_Selected(selected);
      if (!selected.IsEmpty())
        OnMenuCommand(window, IDM_DELETE);
      break;
    }
    case IDC_WORKSPACE_EXTRACT_SELECTION:
    {
      CRecordVector<UInt32> selected;
      panel.Get_ItemIndices_Selected(selected);
      if (panel.CanExtractCompact() && !selected.IsEmpty())
      {
        const HRESULT result = panel.ExtractCompact(kCompactExtractChoose);
        if (result != S_OK && result != E_ABORT)
          panel.MessageBox_Error_HRESULT(result);
      }
      break;
    }
    case IDC_WORKSPACE_CLEAR_SELECTION:
      panel.KillSelection();
      panel.SetFocusToList();
      if (UpdateWorkspaceActions(window))
        g_App.MoveSubWindows(false);
      break;
    case IDC_WORKSPACE_PROPERTIES: g_App.Properties(); break;
    case IDC_WORKSPACE_NAV_TOGGLE:
      g_App.ToggleNavigation();
      ::InvalidateRect(::GetDlgItem(window, IDC_WORKSPACE_NAV_TOGGLE), NULL, FALSE);
      break;
    case IDC_WORKSPACE_REFRESH: g_App.RefreshView(); break;
    case IDC_WORKSPACE_DESIGN_SPEC:
      ::MessageBoxW(window, FeatureText(
          L"Windows 11 layout with a tabbed title bar, menu bar, command bar, navigation and a live archive preview.\n\n"
          L"Atmospheric Glass uses layers of tint over the application's own background.",
          L"Windows 11 布局包含标签页、菜单栏、工具栏、导航和归档实时预览。\n\n"
          L"氛围玻璃通过应用内部背景和多层着色呈现。"),
          FeatureText(L"Design guide", L"设计规范"), MB_OK | MB_ICONINFORMATION);
      break;
    case IDC_WORKSPACE_PREVIEW: g_App.ToggleImagePreview(); break;
    case IDC_WORKSPACE_PARENT: panel.OpenParentFolder(); break;
    case IDC_WORKSPACE_DETAILS: OnMenuCommand(window, IDM_VIEW_DETAILS); break;
    case IDC_WORKSPACE_GRID: OnMenuCommand(window, IDM_VIEW_LARGE_ICONS); break;
    case IDC_WORKSPACE_BACK:
    case IDC_WORKSPACE_FORWARD:
    {
      if (!g_WorkspaceTabs.IsEmpty())
      {
        CWorkspaceTab &tab = g_WorkspaceTabs[g_WorkspaceTab];
        if (id == IDC_WORKSPACE_BACK && tab.Position > 0)
          --tab.Position;
        else if (id == IDC_WORKSPACE_FORWARD && tab.Position + 1 < tab.Paths.Size())
          ++tab.Position;
        else
          break;
        ActivateWorkspaceTab(window, g_WorkspaceTab);
      }
      break;
    }
    default: return false;
  }
  return true;
}

} // namespace
