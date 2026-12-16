// WorkspaceNavigation.cpp

#include "StdAfx.h"

#ifndef UNDER_CE

#include <shlobj.h>
#include <windowsx.h>

#include "../../../Windows/FileDir.h"
#include "../../../Windows/FileName.h"

#include "App.h"
#include "../../../Windows/Control/PawzipScrollbars.h"
#include "../../../Windows/Control/PawzipStyle.h"
#include "AtmosphericGlass.h"
#include "FormatUtils.h"
#include "LangUtils.h"
#include "resource.h"
#include "ToolbarGlyphs.h"

extern HINSTANCE g_hInstance;

namespace {

using namespace NPawzipStyle;

enum ENavigationEntry
{
  kLocations,
  kComputer,
  kDesktop,
  kDocuments,
  kDownloads,
  kPictures,
  kFavorites,
  kEmptyFavorites,
  kVolumes,
  kFirstBookmark = 16,
  kFirstVolume = 32,
  kArchiveSection = 64,
  kFirstArchiveFolder = 65
};

const unsigned kBookmarkCount = 10;
const unsigned kVolumeCount = 26;

void VolumePath(unsigned index, wchar_t (&path)[4])
{
  path[0] = (wchar_t)(L'A' + index);
  path[1] = L':';
  path[2] = L'\\';
  path[3] = 0;
}
const UINT kOpenNavigationEntry = WM_APP + 1;

const wchar_t *Label(const wchar_t *english, const wchar_t *chinese)
{
  return g_LangID.IsPrefixedBy(L"zh-") ? chinese : english;
}

UString GetLocationPath(unsigned entry)
{
  HMODULE shell = ::GetModuleHandleW(L"shell32.dll");
  UString path;
  if (entry == kDownloads)
  {
    typedef HRESULT (WINAPI *CGetKnownFolderPath)(const GUID &, DWORD, HANDLE, PWSTR *);
    const CGetKnownFolderPath getKnownFolderPath = Z7_GET_PROC_ADDRESS(
        CGetKnownFolderPath, shell, "SHGetKnownFolderPath");
    static const GUID kDownloadsFolder =
        { 0x374de290, 0x123f, 0x4565, { 0x91, 0x64, 0x39, 0xc4, 0x92, 0x5e, 0x46, 0x7b } };
    if (getKnownFolderPath)
    {
      PWSTR value = NULL;
      if (getKnownFolderPath(kDownloadsFolder, 0, NULL, &value) == S_OK)
        path = value;
      ::CoTaskMemFree(value);
    }
  }
  else
  {
    typedef BOOL (WINAPI *CGetSpecialFolderPath)(HWND, LPWSTR, int, BOOL);
    const CGetSpecialFolderPath getSpecialFolderPath = Z7_GET_PROC_ADDRESS(
        CGetSpecialFolderPath, shell, "SHGetSpecialFolderPathW");
    WCHAR value[MAX_PATH + 1];
    if (getSpecialFolderPath && getSpecialFolderPath(NULL, value,
        entry == kDesktop ? CSIDL_DESKTOPDIRECTORY : (entry == kPictures ? CSIDL_MYPICTURES : CSIDL_PERSONAL), FALSE))
      path = value;
  }

  if (!path.IsEmpty())
    NWindows::NFile::NName::NormalizeDirPathPrefix(path);
  return path;
}

UString BookmarkName(const UString &path)
{
  UString basename(path);
  while (basename.Len() > 0 && IS_PATH_SEPAR(basename.Back()))
    basename.DeleteBack();
  const int sep = basename.ReverseFind(WCHAR_PATH_SEPARATOR);
  return sep >= 0 ? UString(basename.Ptr((unsigned)sep + 1)) : basename;
}

bool IsSection(unsigned entry)
{
  return entry == kLocations || entry == kFavorites || entry == kVolumes || entry == kArchiveSection;
}

HFONT NavigationFont(int height, LONG weight)
{
  return ::CreateFontW(-Scale(height), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
      Label(L"Segoe UI", L"Microsoft YaHei UI"));
}

void DrawSectionChevron(HDC dc, int x, int y, bool expanded)
{
  const int size = Scale(14);
  DrawPawzipToolbarGlyph(dc, expanded ? kGlyphChevronDown : kGlyphChevronRight,
      x - size / 2, y - size / 2, size, MutedInk());
}

void DrawEntryIcon(HDC dc, unsigned entry, int x, int y, int size, COLORREF color)
{
  EPawzipToolbarGlyph icon = kGlyphBookmark;
  switch (entry)
  {
    case kComputer: icon = kGlyphComputer; break;
    case kDesktop: icon = kGlyphDesktop; break;
    case kDocuments: icon = kGlyphDocument; break;
    case kDownloads: icon = kGlyphDownload; break;
    case kPictures: icon = kGlyphThumbnails; break;
    default:
      if (entry >= kFirstVolume)
        icon = kGlyphDrive;
      break;
  }
  DrawPawzipToolbarGlyph(dc, icon, x, y, size, color);
}

} // namespace

class CWorkspaceNavigation Z7_final: public NWindows::NControl::CWindow2
{
  CApp &_app;
  HWND _tree;
  HTREEITEM _volumeItems[kVolumeCount];
  int _volumeUsed[kVolumeCount];
  HFONT _font;
  HFONT _sectionFont;
  HFONT _activeFont;
  HTREEITEM _locations;
  HTREEITEM _favorites;
  HTREEITEM _computer;
  HTREEITEM _active;
  HTREEITEM _hovered;
  bool _keyboard;
  HTREEITEM _locationItems[kPictures + 1];
  HTREEITEM _bookmarkItems[kBookmarkCount];
  UString _locationsPaths[kPictures + 1];
  UString _bookmarkPaths[kBookmarkCount];
  bool _highContrast;
  UString _archiveFolder;
  UStringVector _archivePaths;
  UInt32 _archiveItemCount = 0;
  int _archiveFilterTop = 0;
  HWND _filters[kWorkspaceFilterCount] = {};

  static const int kFilterFirst = 100;
  static int ArchiveSummaryHeight() { return Scale(139); }
  static int ArchiveFilterHeight() { return Scale(90); }

  static const wchar_t *FilterName(unsigned filter)
  {
    const wchar_t *const names[kWorkspaceFilterCount] = {
      Label(L"All", L"全部"), Label(L"Images", L"图片"), Label(L"Code / docs", L"代码/文档"),
      Label(L"Media", L"媒体"), Label(L"Programs", L"程序")
    };
    return names[filter];
  }
  UInt64 _archiveBytes = 0;
  UInt64 _packedBytes = 0;

  void PaintArchiveSummary(HDC dc, RECT area)
  {
    if (_archivePaths.IsEmpty())
      return;
    area.top = MyMax(0L, area.bottom - ArchiveSummaryHeight());
    RECT filterLabel = {Scale(18), _archiveFilterTop + Scale(9), area.right, _archiveFilterTop + Scale(31)};
    const RECT filterRule = {Scale(11), _archiveFilterTop, area.right - Scale(11), _archiveFilterTop + 1};
    Fill(dc, filterRule, _highContrast ? ::GetSysColor(COLOR_WINDOWTEXT) : Line());
    const int labelState = ::SaveDC(dc);
    ::SelectObject(dc, _sectionFont);
    ::SetBkMode(dc, TRANSPARENT);
    ::SetTextColor(dc, _highContrast ? ::GetSysColor(COLOR_WINDOWTEXT) : MutedInk());
    ::DrawTextW(dc, Label(L"File types", L"文件类型筛选"), -1, &filterLabel, DT_VCENTER | DT_SINGLELINE);
    ::RestoreDC(dc, labelState);
    if (_highContrast)
      Fill(dc, area, ::GetSysColor(COLOR_WINDOW));
    else
      DrawAtmosphere(*this, dc, area, kAtmosphereGlass);
    const RECT rule = {0, area.top, area.right, area.top + 1};
    Fill(dc, rule, _highContrast ? ::GetSysColor(COLOR_WINDOWTEXT) : Line());
    ::InflateRect(&area, -Scale(9), -Scale(8));
    if (!_highContrast)
      DrawAtmosphere(*this, dc, area, kAtmosphereSubtle, Scale(10));
    ::InflateRect(&area, -Scale(9), 0);
    const int saved = ::SaveDC(dc);
    ::SelectObject(dc, _font);
    ::SetBkMode(dc, TRANSPARENT);
    ::SetTextColor(dc, _highContrast ? ::GetSysColor(COLOR_WINDOWTEXT) : MutedInk());
    RECT label = {area.left, area.top + Scale(15), area.right, area.top + Scale(30)};
    ::DrawTextW(dc, Label(L"Space savings", L"空间节省率"), -1, &label, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
    const UInt64 savedBytes = _archiveBytes > _packedBytes ? _archiveBytes - _packedBytes : 0;
    const double percent = _archiveBytes ? 100.0 * savedBytes / _archiveBytes : 0;
    wchar_t ratio[16] = {};
    swprintf(ratio, Z7_ARRAY_SIZE(ratio), L"%.1f%%", percent);
    ::SetTextColor(dc, _highContrast ? ::GetSysColor(COLOR_WINDOWTEXT) : Ink());
    static const HFONT ratioFont = CreateUiFont(20, FW_BOLD);
    ::SelectObject(dc, ratioFont);
    label.top = area.top + Scale(42);
    label.bottom = area.top + Scale(65);
    ::DrawTextW(dc, ratio, -1, &label, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    ::SelectObject(dc, _font);
    UString savedSize = Label(L"Saved ", L"节省 ");
    savedSize += FormatWorkspaceBytes(savedBytes);
    ::SetTextColor(dc, _highContrast ? ::GetSysColor(COLOR_WINDOWTEXT) : MutedInk());
    ::DrawTextW(dc, savedSize, -1, &label, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
    RECT rail = {area.left, area.top + Scale(75), area.right, area.top + Scale(80)};
    Fill(dc, rail, _highContrast ? ::GetSysColor(COLOR_BTNFACE) : Line());
    if (_archiveBytes)
      rail.right = rail.left + (int)((rail.right - rail.left) *
          MyMin(1.0, (double)_packedBytes / _archiveBytes));
    else
      rail.right = rail.left;
    Gradient(dc, rail, _highContrast ? ::GetSysColor(COLOR_HIGHLIGHT) : AccentInk(),
        _highContrast ? ::GetSysColor(COLOR_HIGHLIGHT) :
            ThemeColor(RGB(232, 165, 247), RGB(175, 132, 226), RGB(168, 139, 34), RGB(221, 172, 29)), false);
    UString packed = Label(L"Packed ", L"压缩后 ");
    packed += FormatWorkspaceBytes(_packedBytes);
    UString original = Label(L"Original ", L"原始 ");
    original += FormatWorkspaceBytes(_archiveBytes);
    RECT amounts = {area.left, area.top + Scale(91), area.right, area.bottom};
    ::SetTextColor(dc, _highContrast ? ::GetSysColor(COLOR_WINDOWTEXT) : MutedInk());
    ::DrawTextW(dc, packed, -1, &amounts, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    ::DrawTextW(dc, original, -1, &amounts, DT_RIGHT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    ::RestoreDC(dc, saved);
  }

  HTREEITEM RowAt(int y) const
  {
    // Native hit testing excludes some of the whitespace in a custom-drawn row.
    RECT client;
    ::GetClientRect(_tree, &client);
    if (y < client.top || y >= client.bottom)
      return NULL;
    for (HTREEITEM row = TreeView_GetFirstVisible(_tree); row; row = TreeView_GetNextVisible(_tree, row))
    {
      RECT area;
      if (!TreeView_GetItemRect(_tree, row, &area, FALSE) || area.top > y)
        break;
      if (y < area.bottom)
        return row;
    }
    return NULL;
  }

  bool IsSectionRow(HTREEITEM row) const
  {
    TVITEMW item = {};
    return GetEntry(row, item) && IsSection((unsigned)item.lParam);
  }

  void SetHovered(HTREEITEM row)
  {
    if (_hovered != row)
    {
      _hovered = row;
      ::InvalidateRect(_tree, NULL, FALSE);
    }
  }

  static LRESULT CALLBACK TreeProcedure(HWND tree, UINT message, WPARAM wParam, LPARAM lParam,
      UINT_PTR subclassId, DWORD_PTR data)
  {
    CWorkspaceNavigation &navigation = *(CWorkspaceNavigation *)data;
    if (message == WM_NCDESTROY)
      ::RemoveWindowSubclass(tree, TreeProcedure, subclassId);

    if (message == WM_MOUSEMOVE)
    {
      TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, tree, 0};
      ::TrackMouseEvent(&track);
      navigation.SetHovered(navigation.RowAt(GET_Y_LPARAM(lParam)));
    }
    else if (message == WM_MOUSELEAVE)
      navigation.SetHovered(NULL);
    else if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK)
    {
      if (navigation._keyboard)
      {
        navigation._keyboard = false;
        ::InvalidateRect(tree, NULL, FALSE);
      }
      const HTREEITEM row = navigation.RowAt(GET_Y_LPARAM(lParam));
      if (navigation.IsSectionRow(row))
      {
        // The second down message of a double-click must not undo the first click.
        if (message == WM_LBUTTONDOWN)
        {
          ::SetFocus(tree);
          TreeView_SelectItem(tree, row);
          TreeView_Expand(tree, row, TVE_TOGGLE);
        }
        return 0;
      }
    }
    else if (message == WM_KEYDOWN)
    {
      navigation._keyboard = true;
      const HTREEITEM row = TreeView_GetSelection(tree);
      if ((wParam == VK_SPACE || wParam == VK_RETURN) && navigation.IsSectionRow(row))
      {
        if ((lParam & (1L << 30)) == 0)
          TreeView_Expand(tree, row, TVE_TOGGLE);
        return 0;
      }
    }
    else if (message == WM_SETFOCUS || message == WM_KILLFOCUS)
      ::InvalidateRect(tree, NULL, FALSE);

    const bool expanding = message == TVM_EXPAND || (message == WM_KEYDOWN
        && (wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_ADD || wParam == VK_SUBTRACT));
    if (!expanding || !::IsWindowVisible(tree))
      return ::DefSubclassProc(tree, message, wParam, lParam);

    // The native tree can repaint several intermediate scroll positions during expansion.
    ::SendMessage(tree, WM_SETREDRAW, FALSE, 0);
    const LRESULT result = ::DefSubclassProc(tree, message, wParam, lParam);
    ::SendMessage(tree, WM_SETREDRAW, TRUE, 0);
    ::RedrawWindow(tree, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
    return result;
  }

  HTREEITEM AddItem(HTREEITEM parent, const wchar_t *text, unsigned entry)
  {
    TVINSERTSTRUCTW item = {};
    item.hParent = parent;
    item.hInsertAfter = TVI_LAST;
    item.item.mask = TVIF_TEXT | TVIF_PARAM;
    item.item.pszText = (LPWSTR)text;
    item.item.lParam = entry;
    return (HTREEITEM)::SendMessageW(_tree, TVM_INSERTITEMW, 0, (LPARAM)&item);
  }

  void ReloadFavorites()
  {
    const bool alreadyPopulated = TreeView_GetChild(_tree, _favorites) != NULL;
    const bool expanded = (TreeView_GetItemState(_tree, _favorites, TVIS_EXPANDED) & TVIS_EXPANDED) != 0;
    SetHovered(NULL);
    HTREEITEM row;
    while ((row = TreeView_GetChild(_tree, _favorites)) != NULL)
      TreeView_DeleteItem(_tree, row);

    bool any = false;
    for (unsigned i = 0; i < kBookmarkCount; ++i)
    {
      const UString &path = _bookmarkPaths[i];
      _bookmarkItems[i] = NULL;
      if (!path.IsEmpty())
      {
        const UString name = BookmarkName(path);
        _bookmarkItems[i] = AddItem(_favorites, name.IsEmpty() ? (const wchar_t *)path : (const wchar_t *)name,
            kFirstBookmark + i);
        any = true;
      }
    }

    if (!any)
      AddItem(_favorites, Label(L"No favorites yet", L"暂无收藏"), kEmptyFavorites);
    if (!alreadyPopulated || expanded)
      TreeView_Expand(_tree, _favorites, TVE_EXPAND);
  }

  void ReloadTree()
  {
    SetHovered(NULL);
    TreeView_DeleteAllItems(_tree);
    _active = NULL;
    _locations = AddItem(TVI_ROOT, Label(L"Quick access", L"快速访问"), kLocations);
    _computer = AddItem(_locations, LangString(IDS_COMPUTER), kComputer);
    for (unsigned i = kDesktop; i <= kPictures; ++i)
    {
      _locationsPaths[i] = GetLocationPath(i);
      _locationItems[i] = NULL;
      if (!_locationsPaths[i].IsEmpty())
      {
        const wchar_t *name = i == kDesktop ? Label(L"Desktop", L"桌面")
            : (i == kDocuments ? Label(L"Documents", L"文档") : (i == kPictures ? Label(L"Pictures", L"图片") : Label(L"Downloads", L"下载")));
        _locationItems[i] = AddItem(_locations, name, i);
      }
    }
    TreeView_Expand(_tree, _locations, TVE_EXPAND);
    _favorites = AddItem(TVI_ROOT, Label(L"Workspace", L"工作区"), kFavorites);
    ReloadFavorites();

    const HTREEITEM volumes = AddItem(TVI_ROOT, Label(L"Volumes", L"磁盘"), kVolumes);
    const DWORD drives = ::GetLogicalDrives();
    for (unsigned i = 0; i < kVolumeCount; ++i)
    {
      _volumeItems[i] = NULL;
      _volumeUsed[i] = -1;
      if (!(drives & (1UL << i)))
        continue;
      wchar_t path[4];
      VolumePath(i, path);
      const UINT driveType = ::GetDriveTypeW(path);
      if (driveType == DRIVE_FIXED)
      {
        ULARGE_INTEGER freeBytes, totalBytes;
        if (::GetDiskFreeSpaceExW(path, NULL, &totalBytes, &freeBytes) && totalBytes.QuadPart)
          _volumeUsed[i] = (int)(100.0 * (totalBytes.QuadPart - freeBytes.QuadPart) / totalBytes.QuadPart);
      }
      path[2] = 0;
      _volumeItems[i] = AddItem(volumes, path, kFirstVolume + i);
    }
    TreeView_Expand(_tree, volumes, TVE_EXPAND);
  }

  void ReloadArchiveTree(const CPanel &panel)
  {
    SetHovered(NULL);
    ::SendMessage(_tree, WM_SETREDRAW, FALSE, 0);
    TreeView_DeleteAllItems(_tree);
    _archivePaths.Clear();
    const HTREEITEM heading = AddItem(TVI_ROOT, Label(L"Archive folders", L"归档目录树"), kArchiveSection);
    const CFolderLink &archive = panel._parentFolders.Front();
    UString root = archive.VirtualPath;
    if (root.IsEmpty())
      root = archive.ParentFolderPath + archive.RelPath;
    NWindows::NFile::NName::NormalizeDirPathPrefix(root);
    _archivePaths.Add(root);
    HTREEITEM parent = AddItem(heading, Label(L"Root folder", L"根目录"), kFirstArchiveFolder);
    TreeView_Expand(_tree, heading, TVE_EXPAND);
    if (_archiveFolder.IsPrefixedBy_NoCase(root))
    {
      UString path = root;
      for (unsigned start = root.Len(); start < _archiveFolder.Len();)
      {
        unsigned end = start;
        while (end < _archiveFolder.Len() && !IS_PATH_SEPAR(_archiveFolder[end]))
          ++end;
        const UString name = _archiveFolder.Mid(start, end - start);
        path += name;
        NWindows::NFile::NName::NormalizeDirPathPrefix(path);
        const HTREEITEM child = AddItem(parent, name, kFirstArchiveFolder + _archivePaths.Add(path));
        TreeView_Expand(_tree, parent, TVE_EXPAND);
        parent = child;
        start = end + 1;
      }
    }
    _active = parent;
    _archiveBytes = _packedBytes = 0;
    for (UInt32 index = 0; index < _archiveItemCount; ++index)
    {
      _archiveBytes += panel.GetItemSize(index);
      _packedBytes += panel.GetItem_UInt64Prop(index, kpidPackSize);
      if (!panel.IsItem_Folder(index))
        continue;
      UString path = _archiveFolder + panel.GetItemRelPath2(index);
      NWindows::NFile::NName::NormalizeDirPathPrefix(path);
      AddItem(parent, panel.GetItemName(index), kFirstArchiveFolder + _archivePaths.Add(path));
    }
    TreeView_Expand(_tree, parent, TVE_EXPAND);
    TreeView_SelectItem(_tree, parent);
    ::SendMessage(_tree, WM_SETREDRAW, TRUE, 0);
    ::InvalidateRect(_tree, NULL, FALSE);
    RECT client;
    GetClientRect(&client);
    OnSize(0, client.right, client.bottom);
    ::InvalidateRect(*this, NULL, TRUE);
  }

  bool GetEntry(HTREEITEM row, TVITEMW &item) const
  {
    item.hItem = row;
    item.mask |= TVIF_PARAM;
    return row && ::SendMessageW(_tree, TVM_GETITEMW, 0, (LPARAM)&item) != 0;
  }

  void OpenRow(HTREEITEM row)
  {
    TVITEMW item = {};
    if (GetEntry(row, item) && !IsSection((unsigned)item.lParam) && item.lParam != kEmptyFavorites)
      ::PostMessageW(*this, kOpenNavigationEntry, (WPARAM)item.lParam, 0);
  }

  void OpenLocation(unsigned entry)
  {
    if (entry == kComputer)
      _app.OpenRootFolder();
    else if (entry >= kDesktop && entry <= kPictures && !_locationsPaths[entry].IsEmpty())
      _app.GetFocusedPanel().BindToPathAndRefresh(_locationsPaths[entry]);
    else if (entry >= kFirstBookmark && entry < kFirstBookmark + kBookmarkCount
        && !_bookmarkPaths[entry - kFirstBookmark].IsEmpty())
      _app.OpenBookmark(entry - kFirstBookmark);
    else if (entry >= kFirstVolume && entry < kFirstVolume + kVolumeCount)
    {
      wchar_t path[4];
      VolumePath(entry - kFirstVolume, path);
      _app.GetFocusedPanel().BindToPathAndRefresh(path);
    }
    else if (entry >= kFirstArchiveFolder && entry - kFirstArchiveFolder < _archivePaths.Size())
    {
      const UString path = _archivePaths[entry - kFirstArchiveFolder];
      _app.GetFocusedPanel().BindToPathAndRefresh(path);
    }
    _app.RefreshTitle(true);
  }

  bool DrawTree(const NMTVCUSTOMDRAW &draw, LRESULT &result)
  {
    if (draw.nmcd.dwDrawStage == CDDS_PREPAINT)
    {
      if (!_highContrast)
      {
        RECT client;
        ::GetClientRect(_tree, &client);
        DrawAtmosphere(_tree, draw.nmcd.hdc, client, kAtmosphereGlass);
      }
      // Focus and selection changes can repaint only the affected rows.
      result = CDRF_NOTIFYITEMDRAW;
      return true;
    }
    if (draw.nmcd.dwDrawStage != CDDS_ITEMPREPAINT || _highContrast)
      return false;

    const HTREEITEM handle = (HTREEITEM)draw.nmcd.dwItemSpec;
    wchar_t text[1024];
    TVITEMW item = {};
    item.mask = TVIF_TEXT | TVIF_STATE;
    item.pszText = text;
    item.cchTextMax = Z7_ARRAY_SIZE(text);
    item.stateMask = TVIS_EXPANDED | TVIS_SELECTED;
    if (!GetEntry(handle, item))
      return false;

    HDC dc = draw.nmcd.hdc;
    RECT row = draw.nmcd.rc;
    RECT tree;
    ::GetClientRect(_tree, &tree);
    row.left = 0;
    row.right = tree.right;
    const unsigned entry = (unsigned)item.lParam;
    const bool heading = IsSection(entry);
    const int saved = ::SaveDC(dc);
    if (!saved)
      return false;
    ::IntersectClipRect(dc, row.left, row.top, row.right, row.bottom);
    DrawAtmosphere(_tree, dc, row, kAtmosphereGlass);
    const bool active = handle == _active;
    const bool hovered = handle == _hovered && entry != kEmptyFavorites;
    const bool focused = _keyboard && (item.state & TVIS_SELECTED) && ::GetFocus() == _tree;
    RECT pill = row;
    ::InflateRect(&pill, -Scale(2), -Scale(2));
    if (active || hovered || focused)
    {
      DrawAtmosphere(_tree, dc, pill, active ? kAtmosphereNavigationActive : kAtmosphereNavigationHover, Scale(12));
      if (focused)
        FocusRing(dc, pill);
      if (active)
      {
        const RECT marker = {pill.left + Scale(1), pill.top + Scale(6),
            pill.left + Scale(3), pill.bottom - Scale(6)};
        RoundedMaterial(dc, marker, Scale(2), Accent(), Accent(), CLR_INVALID);
      }
    }

    RECT caption = row;
    const int center = (row.top + row.bottom) / 2;
    int depth = 0;
    if (entry >= kFirstArchiveFolder)
      for (HTREEITEM parent = TreeView_GetParent(_tree, handle); parent; parent = TreeView_GetParent(_tree, parent))
        ++depth;
    const int indent = Scale(MyMin(4, MyMax(0, depth - 1)) * 12);
    caption.left = Scale(36) + indent;
    caption.right -= Scale(9);
    ::SetBkMode(dc, TRANSPARENT);
    ::SetTextColor(dc, heading || entry == kEmptyFavorites ? MutedInk() : Ink());
    const HFONT font = heading ? _sectionFont : (active ? _activeFont : _font);
    if (font)
      ::SelectObject(dc, font);

    if (heading && entry != kArchiveSection)
      DrawSectionChevron(dc, Scale(20), center, (item.state & TVIS_EXPANDED) != 0);
    else if (entry == kArchiveSection)
      caption.left = Scale(12);
    else if (entry >= kFirstArchiveFolder)
    {
      const int icon = Scale(15);
      DrawPawzipToolbarGlyph(dc, entry == kFirstArchiveFolder ? kGlyphDocument : kGlyphFolder,
          Scale(12) + indent, center - icon / 2, icon,
          entry == kFirstArchiveFolder ? AccentInk() : Color(RGB(252, 211, 77), RGB(152, 100, 15)));
    }
    else if (entry != kEmptyFavorites)
    {
      const int iconSize = Scale(16);
      DrawEntryIcon(dc, entry, Scale(12), center - iconSize / 2, iconSize,
          active ? AccentInk() : MutedInk());
    }
    ::DrawTextW(dc, text, -1, &caption, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);

    if (entry >= kFirstVolume && entry < kFirstVolume + kVolumeCount)
    {
      const int used = _volumeUsed[entry - kFirstVolume];
      if (used >= 0)
      {
        RECT track = {caption.left + Scale(27), center - Scale(1), caption.right, center + Scale(1)};
        const COLORREF trackColor = Blend(Sidebar(), Ink(), 12);
        RoundedMaterial(dc, track, Scale(2), trackColor, trackColor, CLR_INVALID);
        track.right = track.left + (track.right - track.left) * used / 100;
        const COLORREF bar = active ? Accent() : Blend(Sidebar(), MutedInk(), 66);
        RoundedMaterial(dc, track, Scale(2), bar, bar, CLR_INVALID);
      }
    }
    ::RestoreDC(dc, saved);
    result = CDRF_SKIPDEFAULT;
    return true;
  }

  bool OnCreate(CREATESTRUCT *) Z7_override
  {
    INITCOMMONCONTROLSEX controls = { sizeof(controls), ICC_TREEVIEW_CLASSES };
    ::InitCommonControlsEx(&controls);
    _tree = ::CreateWindowExW(0, WC_TREEVIEWW, Label(L"Navigation", L"导航"),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_HASBUTTONS | TVS_FULLROWSELECT
        | TVS_SHOWSELALWAYS | TVS_NOHSCROLL, 0, 0, 0, 0, *this,
        (HMENU)(UINT_PTR)IDC_WORKSPACE_LOCATIONS, g_hInstance, NULL);
    if (!_tree)
      return false;

    ::SetWindowSubclass(_tree, TreeProcedure, 1, (DWORD_PTR)this);
    #if defined(TVM_SETEXTENDEDSTYLE) && defined(TVS_EX_DOUBLEBUFFER)
    ::SendMessage(_tree, TVM_SETEXTENDEDSTYLE, TVS_EX_DOUBLEBUFFER, TVS_EX_DOUBLEBUFFER);
    #endif
    _font = NavigationFont(13, FW_NORMAL);
    _sectionFont = NavigationFont(12, FW_SEMIBOLD);
    _activeFont = NavigationFont(13, FW_SEMIBOLD);

    if (_font)
      ::SendMessageW(_tree, WM_SETFONT, (WPARAM)_font, FALSE);
    for (unsigned i = 0; i < kWorkspaceFilterCount; ++i)
    {
      _filters[i] = ::CreateWindowExW(0, L"BUTTON", FilterName(i),
          WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, *this,
          (HMENU)(UINT_PTR)(kFilterFirst + i), g_hInstance, NULL);
      ::SendMessage(_filters[i], WM_SETFONT, (WPARAM)_font, FALSE);
    }
    InstallScrollbars(_tree, kScrollTree, kScrollSidebar);
    TreeView_SetIndent(_tree, Scale(17));
    TreeView_SetItemHeight(_tree, Scale(30));
    ApplyColors();
    ReloadTree();
    return true;
  }

  bool OnSize(WPARAM, int width, int height) Z7_override
  {
    const int inset = Scale(10);
    const bool archive = !_archivePaths.IsEmpty();
    const int toolsHeight = archive ? ArchiveSummaryHeight() + ArchiveFilterHeight() : 0;
    int treeHeight = MyMax(0, height - 2 * inset - toolsHeight);
    if (archive)
      treeHeight = MyMin(treeHeight, (int)TreeView_GetCount(_tree) * TreeView_GetItemHeight(_tree));
    PositionChild(_tree, inset, inset, MyMax(0, width - 2 * inset), treeHeight);
    _archiveFilterTop = 2 * inset + treeHeight;
    const int widths[kWorkspaceFilterCount] = {42, 39, 67, 39, 43};
    int x = Scale(15);
    int y = _archiveFilterTop + Scale(35);
    for (unsigned i = 0; i < kWorkspaceFilterCount; ++i)
    {
      const int pillWidth = Scale(widths[i]);
      if (x + pillWidth > width - inset)
      {
        x = Scale(15);
        y += Scale(29);
      }
      PlacePane(_filters[i], x, y, pillWidth, Scale(25), archive);
      x += pillWidth + Scale(2);
    }
    return true;
  }

  bool OnNotify(UINT, LPNMHDR header, LRESULT &result) Z7_override
  {
    if (header->hwndFrom != _tree)
      return false;
    if (header->code == (UINT)NM_CUSTOMDRAW)
      return DrawTree(*(NMTVCUSTOMDRAW *)header, result);
    if (header->code == (UINT)NM_CLICK)
    {
      TVHITTESTINFO hit = {};
      const DWORD pos = ::GetMessagePos();
      hit.pt.x = GET_X_LPARAM(pos);
      hit.pt.y = GET_Y_LPARAM(pos);
      ::ScreenToClient(_tree, &hit.pt);
      OpenRow(RowAt(hit.pt.y));
    }
    if (header->code == (UINT)NM_RETURN)
      OpenRow(TreeView_GetSelection(_tree));
    if (header->code == TVN_KEYDOWN)
    {
      const WORD key = ((NMTVKEYDOWN *)header)->wVKey;
      if (key == VK_TAB || key == VK_ESCAPE)
        _app.GetFocusedPanel().SetFocusToList();
      else if (key == 'L' && (::GetKeyState(VK_CONTROL) < 0)
          && (::GetKeyState(VK_SHIFT) < 0) && (::GetKeyState(VK_MENU) >= 0))
        ::PostMessageW(GetParent(), WM_COMMAND, IDM_VIEW_NAVIGATION, 0);
    }
    return false;
  }

  void OnDestroy() Z7_override {}

  LRESULT OnMessage(UINT message, WPARAM wParam, LPARAM lParam) Z7_override
  {
    if (message == WM_ERASEBKGND)
    {
      RECT rect;
      GetClientRect(&rect);
      if (_highContrast)
        Fill((HDC)wParam, rect, ::GetSysColor(COLOR_WINDOW));
      else
      {
        DrawAtmosphere(*this, (HDC)wParam, rect, kAtmosphereGlass);
        const RECT divider = {rect.right - 1, 0, rect.right, rect.bottom};
        Fill((HDC)wParam, divider, Line());
      }
      PaintArchiveSummary((HDC)wParam, rect);
      return 1;
    }
    if (message == WM_COMMAND && LOWORD(wParam) >= kFilterFirst
        && LOWORD(wParam) < kFilterFirst + kWorkspaceFilterCount)
    {
      _app.GetFocusedPanel().SetWorkspaceTypeFilter((EWorkspaceTypeFilter)(LOWORD(wParam) - kFilterFirst));
      for (const HWND filter : _filters)
        ::InvalidateRect(filter, NULL, FALSE);
      return 0;
    }
    if (message == WM_DRAWITEM && wParam >= kFilterFirst && wParam < kFilterFirst + kWorkspaceFilterCount)
    {
      const DRAWITEMSTRUCT &button = *(const DRAWITEMSTRUCT *)lParam;
      const unsigned index = (unsigned)wParam - kFilterFirst;
      const bool active = _app.GetFocusedPanel().GetWorkspaceTypeFilter() == index;
      RECT label = button.rcItem;
      if (_highContrast)
        Fill(button.hDC, label, ::GetSysColor(active ? COLOR_HIGHLIGHT : COLOR_BTNFACE));
      else
      {
        DrawAtmosphere(button.hwndItem, button.hDC, label, kAtmosphereGlass);
        if (active)
          RoundedMaterial(button.hDC, label, Scale(5), Selection(), Selection(), Line());
      }
      const int state = ::SaveDC(button.hDC);
      ::SelectObject(button.hDC, _font);
      ::SetBkMode(button.hDC, TRANSPARENT);
      ::SetTextColor(button.hDC, _highContrast ? ::GetSysColor(active ? COLOR_HIGHLIGHTTEXT : COLOR_BTNTEXT) : Ink());
      ::DrawTextW(button.hDC, FilterName(index), -1, &label,
          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
      if (button.itemState & ODS_FOCUS)
        FocusRing(button.hDC, label, Scale(5));
      ::RestoreDC(button.hDC, state);
      return TRUE;
    }
    if (message == kOpenNavigationEntry)
    {
      OpenLocation((unsigned)wParam);
      return 0;
    }
    if (message == WM_SETTINGCHANGE || message == WM_SYSCOLORCHANGE)
      ApplyColors();
    return CWindow2::OnMessage(message, wParam, lParam);
  }

public:
  CWorkspaceNavigation(CApp &app): _app(app), _tree(NULL), _font(NULL), _sectionFont(NULL),
      _activeFont(NULL), _locations(NULL), _favorites(NULL), _computer(NULL),
      _active(NULL), _hovered(NULL), _keyboard(false), _highContrast(false)
  {
    memset(_locationItems, 0, sizeof(_locationItems));
    memset(_bookmarkItems, 0, sizeof(_bookmarkItems));
  }

  ~CWorkspaceNavigation()
  {
    if (_font)
      ::DeleteObject(_font);
    if (_sectionFont)
      ::DeleteObject(_sectionFont);
    if (_activeFont)
      ::DeleteObject(_activeFont);
  }

  void ApplyColors()
  {
    _highContrast = IsHighContrast();
    TreeView_SetBkColor(_tree, _highContrast ? ::GetSysColor(COLOR_WINDOW) : Sidebar());
    TreeView_SetTextColor(_tree, _highContrast ? ::GetSysColor(COLOR_WINDOWTEXT) : Ink());
    ::InvalidateRect(*this, NULL, TRUE);
  }

  void FocusTree() { ::SetFocus(_tree); }

  void Refresh(const UString &path, bool drives, bool reloadLanguage)
  {
    const CPanel &panel = _app.GetFocusedPanel();
    if (!panel._parentFolders.IsEmpty() && panel._listView)
    {
      UInt32 items = 0;
      panel._folder->GetNumberOfItems(&items);
      if (_archiveFolder != path || _archiveItemCount != items || reloadLanguage)
      {
        _archiveFolder = path;
        _archiveItemCount = items;
        ReloadArchiveTree(panel);
      }
      return;
    }
    if (!_archivePaths.IsEmpty())
    {
      _archivePaths.Clear();
      _archiveFolder.Empty();
      RECT client;
      GetClientRect(&client);
      OnSize(0, client.right, client.bottom);
      reloadLanguage = true;
    }
    bool bookmarksChanged = false;
    for (unsigned i = 0; i < kBookmarkCount; ++i)
    {
      const UString saved = _app.AppState.FastFolders.GetString(i);
      if (_bookmarkPaths[i] != saved)
      {
        _bookmarkPaths[i] = saved;
        bookmarksChanged = true;
      }
    }

    if (reloadLanguage)
      ReloadTree();
    else if (bookmarksChanged)
      ReloadFavorites();

    HTREEITEM active = drives ? _computer : NULL;
    unsigned bestLength = 0;
    for (unsigned i = kDesktop; i <= kPictures; ++i)
    {
      const UString &location = _locationsPaths[i];
      if (!location.IsEmpty() && location.Len() > bestLength && path.IsPrefixedBy_NoCase(location))
      {
        active = _locationItems[i];
        bestLength = location.Len();
      }
    }

    for (unsigned i = 0; i < kBookmarkCount; ++i)
    {
      const UString &bookmark = _bookmarkPaths[i];
      if (!bookmark.IsEmpty() && bookmark.Len() >= bestLength
          && (path == bookmark || (IS_PATH_SEPAR(bookmark.Back()) && path.IsPrefixedBy_NoCase(bookmark))))
      {
        active = _bookmarkItems[i];
        bestLength = bookmark.Len();
      }
    }

    if (_active != active || bookmarksChanged || reloadLanguage)
    {
      _active = active;
      if (::GetFocus() != _tree || _highContrast)
        TreeView_SelectItem(_tree, active);
      ::InvalidateRect(_tree, NULL, TRUE);
    }
  }
};

int CApp::NavigationWidth(int windowWidth) const
{
  if (!_navigationOpen)
    return 0;
  const int minimumCenter = NPawzipStyle::Scale(NumPanels > 1 ? 440 : 345);
  const int width = MyMin(NPawzipStyle::Scale(windowWidth >= NPawzipStyle::Scale(1160) ? 240 : 224), windowWidth - minimumCenter);
  return width >= NPawzipStyle::Scale(140) ? width : 0;
}

void CApp::MoveNavigation(int y, int width, int height)
{
  if (!_navigation && width > 0)
  {
    CWorkspaceNavigation *navigation = new CWorkspaceNavigation(*this);
    if (!navigation->CreateEx(0, TEXT("PawzipNavigation"), NULL, WS_CHILD | WS_CLIPCHILDREN,
        0, y, width, height, _window, (HMENU)(UINT_PTR)IDC_WORKSPACE_NAVIGATION, g_hInstance))
    {
      delete navigation;
      return;
    }
    _navigation = navigation;
    RefreshNavigation();
  }
  if (_navigation)
  {
    NPawzipStyle::PlacePane(*_navigation, 0, y, width, height, width > 0 && height > 0);
  }
}

void CApp::ToggleNavigation(bool focusSidebar)
{
  const HWND focus = ::GetFocus();
  const bool sidebarFocused = _navigation && (focus == (HWND)*_navigation || ::IsChild(*_navigation, focus));
  _navigationOpen = !_navigationOpen;
  if (!_navigationOpen && sidebarFocused)
    GetFocusedPanel().SetFocusToList();
  MoveSubWindows(false);
  if (_navigationOpen && focusSidebar && _navigation && ::IsWindowVisible(*_navigation))
    _navigation->FocusTree();
}

void CApp::RefreshNavigation(bool reloadLanguage)
{
  if (_navigation)
  {
    const CPanel &panel = GetFocusedPanel();
    _navigation->Refresh(panel._currentFolderPrefix, panel.IsFSDrivesFolder(), reloadLanguage);
  }
}

void CApp::ReleaseNavigation()
{
  if (_navigation)
  {
    _navigation->Destroy();
    delete _navigation;
    _navigation = NULL;
  }
}

#endif
