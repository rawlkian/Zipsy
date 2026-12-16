// FM.cpp

#include "StdAfx.h"
#include "../Common/ProductName.h"

#include "../../../Common/MyWindows.h"

#if defined(__MINGW32__) || defined(__MINGW64__)
#include <shlwapi.h>
#else
#include <Shlwapi.h>
#endif

#include "../../../../C/Compiler.h"
#include "../../../../C/Alloc.h"
#ifdef _WIN32
#include "../../../../C/DllSecur.h"
#endif

#include "../../../Common/StringConvert.h"
#include "../../../Common/StringToInt.h"

#include "../../../Windows/ErrorMsg.h"
#include "../../../Windows/MemoryLock.h"
#include "../../../Windows/DLL.h"
#include "../../../Windows/ProcessUtils.h"
#include "../../../Windows/NtCheck.h"
#include "../../../Windows/System.h"

#ifndef UNDER_CE
#include "../../../Windows/SecurityUtils.h"
#endif

#include "../GUI/ExtractRes.h"

#ifndef UNDER_CE
#include <shlobj.h>
#include <commdlg.h>
#include "../Common/CompressCall.h"
#include "../Common/ZipRegistry.h"
#include "PasswordDialog.h"
#include "FileBox.h"
#include "../../../Windows/FileDir.h"
#include "../../../Windows/Handle.h"
#include "SysIconUtils.h"
#endif

#include "resource.h"
#include "ToolbarGlyphs.h"

#include "App.h"
#include "AtmosphericGlass.h"
#include "../../../Windows/Control/PawzipScrollbars.h"
#include "BrowseDialog.h"
#include "FormatUtils.h"
#include "../../../Windows/Control/PawzipCaption.h"
#include "LangUtils.h"
#include "MyLoadMenu.h"
#include "Panel.h"
#include "RegistryUtils.h"
#include "StringUtils.h"
#include "ViewSettings.h"

using namespace NWindows;
using namespace NFile;
using namespace NFind;

// #define MAX_LOADSTRING 100

extern
bool g_DisableUserQuestions;
bool g_DisableUserQuestions;

extern
bool g_RAM_Size_Defined;
bool g_RAM_Size_Defined;

extern
bool g_LargePagesMode;
bool g_LargePagesMode = false;
// static bool g_OpenArchive = false;

#ifdef UNDER_CE
static bool g_Maximized = false;
#endif

extern
size_t g_RAM_Size;
size_t g_RAM_Size;

#ifdef _WIN32
extern
HINSTANCE g_hInstance;
HINSTANCE g_hInstance;
#endif

HWND g_HWND;

static UString g_MainPath;
static UString g_ArcFormat;

#ifndef UNDER_CE
static void ErrorMessage(const wchar_t *s);
static bool g_CompactMode;
static bool g_OpenedCompact;
static bool g_FileBoxMode;
static bool g_FileBoxExpanded;
static int g_FileBoxListHeight;
static const int kFileBoxMinWidth = 268;
static const int kFileBoxMinHeight = 205;
static const int kFileBoxMinListHeight = 112;
static const int kFileBoxMargin = 12;
static const int kFileBoxActionHeight = 30;
static UInt32 g_FileBoxListRevision;
static bool g_FileBoxListPopulated;
static UStringVector g_FileBoxReferences;
static CRecordVector<WIN32_FILE_ATTRIBUTE_DATA> g_FileBoxFileInfo;
static UInt32 g_FileBoxRevision;
static const UINT kFileBoxReferencesChanged = WM_APP + 32;
static const wchar_t kFileBoxPathsValue[] = L"FileBoxPaths";
static const DWORD kFileBoxMaxBytes = 4u << 20;
static bool g_WorkspaceSearchOpen;
static const wchar_t kFileBoxWindowClass[] = Z7_UI_PRODUCT_NAME_W L"::FileBoxOverview";

static ECompactExtractMode g_CompactExtractMode = kCompactExtractSmart;
static HWND g_CompactTooltips;
static bool g_CompactUpdateQueued;
static const UINT kUpdateCompactActions = WM_APP + 29;
static const UINT kCompactViewButtons[] = {
  IDC_COMPACT_THUMBNAILS, IDC_COMPACT_SMALL_ICONS, IDC_COMPACT_LIST, IDC_COMPACT_DETAILS
};
static RECT g_WorkspaceRect;
static bool g_WorkspaceMaximized;
static const wchar_t kOpenSettingsKey[] = L"Software\\Pawzip\\Workspace";
static const wchar_t kLegacyWorkspaceKey[] = L"Software\\Originium\\Workspace";

static const wchar_t *FeatureText(const wchar_t *en, const wchar_t *zh)
{
  return g_LangID.IsPrefixedBy(L"zh-") ? zh : en;
}

static DWORD ReadWorkspaceSetting(const wchar_t *name, DWORD fallback)
{
  DWORD value = fallback;
  DWORD size = sizeof(value);
  LONG result = ::RegGetValueW(HKEY_CURRENT_USER, kOpenSettingsKey, name, RRF_RT_REG_DWORD, NULL, &value, &size);
  if (result == ERROR_FILE_NOT_FOUND)
  {
    size = sizeof(value);
    result = ::RegGetValueW(HKEY_CURRENT_USER, kLegacyWorkspaceKey, name, RRF_RT_REG_DWORD, NULL, &value, &size);
  }
  return result == ERROR_SUCCESS ? value : fallback;
}

unsigned GetPawzipOpenAction()
{
  const DWORD action = ReadWorkspaceSetting(L"ArchiveOpenAction", IDM_OPEN_WORKSPACE);
  return action >= IDM_OPEN_WORKSPACE && action <= IDM_OPEN_EXTRACT ? (unsigned)action : IDM_OPEN_WORKSPACE;
}

static bool WriteWorkspaceSetting(const wchar_t *name, DWORD value)
{
  HKEY key;
  LONG result = ::RegCreateKeyExW(HKEY_CURRENT_USER, kOpenSettingsKey, 0, NULL, 0,
      KEY_SET_VALUE, NULL, &key, NULL);
  if (result == ERROR_SUCCESS)
  {
    result = ::RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
    ::RegCloseKey(key);
  }
  if (result != ERROR_SUCCESS)
    ErrorMessage(HResultToMessage(HRESULT_FROM_WIN32(result)));
  return result == ERROR_SUCCESS;
}

bool SetPawzipOpenAction(DWORD action)
{
  return WriteWorkspaceSetting(L"ArchiveOpenAction", action);
}

bool IsPawzipCompactMode()
{
  return g_CompactMode;
}

bool IsPawzipFileBoxMode()
{
  return g_FileBoxMode;
}

static int CompactResizeBorder(HWND window)
{
  return g_CompactMode && !::IsZoomed(window) ? NPawzipStyle::Scale(9) : 0;
}

static void PositionCompactWindow(HWND window)
{
  POINT point;
  ::GetCursorPos(&point);
  const HMONITOR display = ::MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST);
  MONITORINFO monitor = {};
  monitor.cbSize = sizeof(monitor);
  if (!::GetMonitorInfo(display, &monitor))
    return;
  const RECT &area = monitor.rcWork;
  const int width = MyMin((int)(area.right - area.left), NPawzipStyle::Scale(g_FileBoxMode ? 348 : 550));
  const int height = MyMin((int)(area.bottom - area.top), NPawzipStyle::Scale(g_FileBoxMode ? 270 : 410));
  int x = point.x - NPawzipStyle::Scale(30);
  int y = point.y + NPawzipStyle::Scale(12);
  x = MyMax(area.left, MyMin((LONG)x, area.right - width));
  y = MyMax(area.top, MyMin((LONG)y, area.bottom - height));
  ::SetWindowPos(window, NULL, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
}

static bool SetCompactPinned(HWND window, bool pinned);

static void SetCompactMode(HWND window, bool compact)
{
  WINDOWPLACEMENT placement = {};
  placement.length = sizeof(placement);
  if (!::GetWindowPlacement(window, &placement))
    return;
  if (compact)
  {
    g_WorkspaceRect = placement.rcNormalPosition;
    g_WorkspaceMaximized = placement.showCmd == SW_SHOWMAXIMIZED;
    if (::IsZoomed(window))
      ::ShowWindow(window, SW_RESTORE);
    g_CompactMode = true;
    PositionCompactWindow(window);
  }
  else
  {
    const HWND pin = ::GetDlgItem(window, IDM_WINDOW_PIN);
    if (::SendMessage(pin, BM_GETCHECK, 0, 0) == BST_CHECKED && !SetCompactPinned(window, false))
      return;
    g_CompactMode = false;
    placement.rcNormalPosition = g_WorkspaceRect;
    placement.showCmd = !::IsWindowVisible(window) ? SW_HIDE
        : g_WorkspaceMaximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
    ::SetWindowPlacement(window, &placement);
  }
  g_App.MoveSubWindows();
  g_App.RefreshTitle(true);
  g_App.SetFocusToLastItem();
}

static void ExtractArchiveHere(const UString &path, bool showDialog)
{
  if (path.IsEmpty())
    return;
  UStringVector paths;
  paths.Add(path);
  UString directory = path.Left((unsigned)(path.ReverseFind_PathSepar() + 1));
  CContextMenuInfo info;
  info.Load();
  ::ExtractArchives(paths, directory, showDialog, false, info.WriteZone);
}

void ApplyPawzipOpenAction(CPanel &panel, const UString &path)
{
  if (g_FileBoxMode)
    return;
  const unsigned action = GetPawzipOpenAction();
  if (action == IDM_OPEN_COMPACT && !g_CompactMode)
    SetCompactMode(panel._mainWindow, true);
  else if (action == IDM_OPEN_EXTRACT)
  {
    panel.OpenParentFolder();
    if (!panel.IsArcFolder())
      ExtractArchiveHere(path, false);
  }
}

const UStringVector &GetFileBoxReferences() { return g_FileBoxReferences; }
UInt32 GetFileBoxRevision() { return g_FileBoxRevision; }

class CFileBoxLock
{
  NWindows::CHandle _mutex;
  bool _locked = false;
public:
  CFileBoxLock()
  {
    _mutex.Attach(::CreateMutexW(NULL, FALSE, L"Local\\Pawzip.FileBoxPaths"));
    if (_mutex)
    {
      const DWORD waited = ::WaitForSingleObject(_mutex, 2000);
      _locked = waited == WAIT_OBJECT_0 || waited == WAIT_ABANDONED;
    }
  }
  ~CFileBoxLock() { if (_locked) ::ReleaseMutex(_mutex); }
  bool Locked() const { return _locked; }
};

static HRESULT SaveFileBoxPaths(const UStringVector &paths)
{
  size_t chars = 1;
  FOR_VECTOR (i, paths)
    chars += (size_t)paths[i].Len() + 1;
  chars = MyMax(chars, (size_t)2);
  if (chars > kFileBoxMaxBytes / sizeof(wchar_t))
    return HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
  CRecordVector<wchar_t> multiString;
  multiString.ClearAndSetSize((unsigned)chars);
  wchar_t *write = multiString.NonConstData();
  FOR_VECTOR (i, paths)
  {
    const unsigned len = paths[i].Len() + 1;
    memcpy(write, paths[i].Ptr(), (size_t)len * sizeof(wchar_t));
    write += len;
  }
  while (write < multiString.NonConstData() + chars)
    *write++ = 0;

  HKEY key;
  LONG result = ::RegCreateKeyExW(HKEY_CURRENT_USER, kOpenSettingsKey, 0, NULL, 0,
      KEY_SET_VALUE, NULL, &key, NULL);
  if (result == ERROR_SUCCESS)
  {
    result = ::RegSetValueExW(key, kFileBoxPathsValue, 0, REG_MULTI_SZ,
        (const BYTE *)multiString.ConstData(), (DWORD)(chars * sizeof(wchar_t)));
    ::RegCloseKey(key);
  }
  return HRESULT_FROM_WIN32(result);
}

static HRESULT LoadFileBoxPaths(const wchar_t *subkey, UStringVector &paths)
{
  HKEY key;
  LONG result = ::RegOpenKeyExW(HKEY_CURRENT_USER, subkey, 0, KEY_QUERY_VALUE, &key);
  if (result != ERROR_SUCCESS)
    return result == ERROR_FILE_NOT_FOUND ? S_FALSE : HRESULT_FROM_WIN32(result);
  DWORD bytes = 0;
  result = ::RegGetValueW(key, NULL, kFileBoxPathsValue, RRF_RT_REG_MULTI_SZ, NULL, NULL, &bytes);
  if (result == ERROR_SUCCESS && (bytes < sizeof(wchar_t) || bytes > kFileBoxMaxBytes ||
      bytes % sizeof(wchar_t)))
    result = ERROR_INVALID_DATA;
  CRecordVector<wchar_t> buffer;
  if (result == ERROR_SUCCESS)
  {
    buffer.ClearAndSetSize(bytes / sizeof(wchar_t) + 2);
    bytes = buffer.Size() * sizeof(wchar_t);
    result = ::RegGetValueW(key, NULL, kFileBoxPathsValue, RRF_RT_REG_MULTI_SZ, NULL,
        buffer.NonConstData(), &bytes);
  }
  ::RegCloseKey(key);
  if (result != ERROR_SUCCESS)
    return result == ERROR_FILE_NOT_FOUND ? S_FALSE : HRESULT_FROM_WIN32(result);
  const wchar_t *read = buffer.ConstData();
  const wchar_t *end = read + bytes / sizeof(wchar_t);
  while (read < end && *read)
  {
    const wchar_t *start = read;
    while (read < end && *read)
      ++read;
    if (read == end)
      return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    UString path;
    path.SetFrom(start, (unsigned)(read - start));
    paths.Add(path);
    ++read;
  }
  return S_OK;
}

static HRESULT LoadOrMigrateFileBoxPaths(UStringVector &paths)
{
  const HRESULT existing = LoadFileBoxPaths(kOpenSettingsKey, paths);
  if (existing != S_FALSE)
    return existing;
  const HRESULT legacyPaths = LoadFileBoxPaths(kLegacyWorkspaceKey, paths);
  if (legacyPaths != S_FALSE)
    return legacyPaths == S_OK ? SaveFileBoxPaths(paths) : legacyPaths;

  // Existing copies remain accessible at their old location. Record them once.
  wchar_t local[MAX_PATH];
  const HRESULT located = ::SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, SHGFP_TYPE_CURRENT, local);
  RINOK(located)
  UString legacy(local);
  legacy += L"\\Originium\\File Box\\";
  CEnumerator enumerator;
  enumerator.SetDirPrefix(us2fs(legacy));
  CFileInfo info;
  while (enumerator.Next(info))
    paths.Add(legacy + fs2us(info.Name));

  return SaveFileBoxPaths(paths);
}

static unsigned FindFileBoxPath(const UStringVector &paths, const UString &path)
{
  FOR_VECTOR (i, paths)
    if (paths[i].IsEqualTo_NoCase(path))
      return i;
  return paths.Size();
}

static HRESULT ChangeFileBoxPaths(const UStringVector &selected, bool add)
{
  const CFileBoxLock lock;
  if (!lock.Locked())
    return HRESULT_FROM_WIN32(ERROR_BUSY);
  UStringVector paths;
  RINOK(LoadOrMigrateFileBoxPaths(paths))
  bool changed = false;
  for (unsigned i = selected.Size(); i != 0;)
  {
    const UString &path = selected[--i];
    const unsigned found = FindFileBoxPath(paths, path);
    if (add)
    {
      if (found == paths.Size() && NFile::NName::IsAbsolutePath(path))
      {
        paths.Insert(0, path);
        changed = true;
      }
    }
    else if (found < paths.Size())
    {
      paths.Delete(found);
      changed = true;
    }
  }
  return changed ? SaveFileBoxPaths(paths) : S_OK;
}

static void NotifyFileBoxChanged()
{
  const HWND box = ::FindWindowW(kFileBoxWindowClass, NULL);
  if (box)
    ::PostMessage(box, kFileBoxReferencesChanged, 0, 0);
}

HRESULT AddFileBoxReferences(HWND owner, const UStringVector &paths)
{
  const HRESULT result = ChangeFileBoxPaths(paths, true);
  if (result == S_OK)
    NotifyFileBoxChanged();
  else
    ::MessageBoxW(owner, HResultToMessage(result), FeatureText(L"File Box", L"文件盒"), MB_OK | MB_ICONERROR);
  return result;
}

void StageFileBoxArchiveItems(CPanel &panel, const CRecordVector<UInt32> &items)
{
  if (items.IsEmpty())
    return;

  NDir::CTempDir stage;
  if (!stage.Create(FTEXT("Pawzip-FileBox-")))
  {
    ErrorMessage(HResultToMessage(GetLastError_noZero_HRESULT()));
    return;
  }

  CCopyToOptions options;
  options.folder = fs2us(stage.GetPath());
  NName::NormalizeDirPathPrefix(options.folder);
  options.includeAltStreams = false;
  options.showErrorMessages = true;

  UStringVector messages;
  if (panel.CopyTo(options, items, &messages) != S_OK || !messages.IsEmpty())
    return;

  // Use the actual output names after the extractor has made them valid on disk.
  CEnumerator enumerator;
  enumerator.SetDirPrefix(us2fs(options.folder));
  UStringVector paths;
  CFileInfo info;
  bool found;
  for (;;)
  {
    if (!enumerator.Next(info, found))
    {
      ErrorMessage(HResultToMessage(GetLastError_noZero_HRESULT()));
      return;
    }
    if (!found)
      break;
    paths.Add(options.folder + fs2us(info.Name));
  }

  if (!paths.IsEmpty() && AddFileBoxReferences(panel._mainWindow, paths) == S_OK)
    stage.DisableDeleting();
}

static UString FileBoxName(const UString &path)
{
  UString name = path;
  while (name.Len() > 3 && IsPathSepar(name.Back()))
    name.DeleteFrom(name.Len() - 1);
  const int split = name.ReverseFind_PathSepar();
  if (split >= 0 && (unsigned)split + 1 < name.Len())
    name.DeleteFrontal((unsigned)split + 1);
  return name;
}

static bool ReloadFileBoxReferences()
{
  UStringVector paths;
  {
    const CFileBoxLock lock;
    if (!lock.Locked() || LoadOrMigrateFileBoxPaths(paths) != S_OK)
      return false;
  }
  CRecordVector<WIN32_FILE_ATTRIBUTE_DATA> fileInfo;
  bool changed = paths.Size() != g_FileBoxReferences.Size();
  FOR_VECTOR (i, paths)
  {
    WIN32_FILE_ATTRIBUTE_DATA info = {};
    if (!::GetFileAttributesExW(paths[i], GetFileExInfoStandard, &info))
      info.dwFileAttributes = INVALID_FILE_ATTRIBUTES;
    fileInfo.Add(info);
    if (!changed)
    {
      const WIN32_FILE_ATTRIBUTE_DATA &previous = g_FileBoxFileInfo[i];
      changed = paths[i] != g_FileBoxReferences[i] || info.dwFileAttributes != previous.dwFileAttributes
          || info.nFileSizeHigh != previous.nFileSizeHigh || info.nFileSizeLow != previous.nFileSizeLow
          || ::CompareFileTime(&info.ftLastWriteTime, &previous.ftLastWriteTime) != 0;
    }
  }
  if (changed)
  {
    g_FileBoxReferences = paths;
    g_FileBoxFileInfo = fileInfo;
    ++g_FileBoxRevision;
  }
  return changed;
}

static void ShowFileBoxWindow()
{
  const HWND existing = ::FindWindowW(kFileBoxWindowClass, NULL);
  if (existing)
  {
    ::ShowWindow(existing, SW_RESTORE);
    ::SetForegroundWindow(existing);
    return;
  }
  FString path;
  if (!NDLL::MyGetModuleFileName(path))
  {
    ErrorMessage(HResultToMessage(HRESULT_FROM_WIN32(::GetLastError())));
    return;
  }
  const UString application = fs2us(path);
  SHELLEXECUTEINFOW launch = {};
  launch.cbSize = sizeof(launch);
  launch.fMask = SEE_MASK_NOASYNC;
  launch.hwnd = g_HWND;
  launch.lpFile = application;
  launch.lpParameters = L"--file-box";
  launch.nShow = SW_SHOWNORMAL;
  if (!::ShellExecuteExW(&launch))
    ErrorMessage(HResultToMessage(HRESULT_FROM_WIN32(::GetLastError())));
}

static void RunDirectAction(HWND window, CPanel &panel)
{
  CRecordVector<UInt32> items;
  panel.Get_ItemIndices_Operated(items);
  if (items.Size() != 1 || panel.IsItem_Folder(items[0]))
  {
    ::MessageBoxW(window, FeatureText(L"Select one file.", L"请选择一个文件。"),
        L"Direct", MB_OK | MB_ICONINFORMATION);
    return;
  }
  const unsigned index = items[0];
  const UString name = panel.GetItemName(index);
  const int dot = name.ReverseFind_Dot();
  const wchar_t *ext = dot < 0 ? L"" : name.Ptr((unsigned)(dot + 1));
  const bool installer = StringsAreEqualNoCase_Ascii(ext, "msi")
      || StringsAreEqualNoCase_Ascii(ext, "msix")
      || StringsAreEqualNoCase_Ascii(ext, "appx");
  const bool font = StringsAreEqualNoCase_Ascii(ext, "ttf") || StringsAreEqualNoCase_Ascii(ext, "otf");
  const wchar_t *action = installer ? FeatureText(L"Run installer", L"运行安装程序") :
      font ? FeatureText(L"Open font for installation", L"打开字体以安装") :
      FeatureText(L"Open with default application", L"用默认应用打开");
  HMENU menu = ::CreatePopupMenu();
  if (!menu)
    return;
  ::AppendMenuW(menu, MF_STRING, 1, action);
  if (panel.IsArcFolder() && !installer && !font)
    ::AppendMenuW(menu, MF_STRING, 2, FeatureText(L"Edit with configured editor", L"用已配置的编辑器编辑"));
  ::AppendMenuW(menu, MF_STRING, 3, FeatureText(L"Copy to File Box", L"复制到文件盒"));
  POINT point;
  ::GetCursorPos(&point);
  const UINT selected = (UINT)::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
      point.x, point.y, 0, window, NULL);
  ::DestroyMenu(menu);
  switch (selected)
  {
    case 1: panel.OpenItem(index, false, true); break;
    case 2: panel.EditItem(index, true); break;
    case 3: ::SendMessage(window, WM_COMMAND, IDM_SEND_TO_FILE_BOX, 0); break;
  }
}

static const wchar_t *CompactExtractModeText(ECompactExtractMode mode)
{
  switch (mode)
  {
    case kCompactExtractHere: return FeatureText(L"Extract directly here", L"直接解压到当前文件夹");
    case kCompactExtractChoose: return FeatureText(L"Extract to a specified folder", L"解压到指定文件夹");
    default: return FeatureText(L"Smart extract here", L"智能解压到当前文件夹");
  }
}

static void SetCompactTooltip(HWND window, UINT id, const wchar_t *text, bool add = false)
{
  const HWND button = ::GetDlgItem(window, id);
  if (!g_CompactTooltips || !button)
    return;
  TTTOOLINFOW info = {};
  info.cbSize = sizeof(info);
  info.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
  info.hwnd = window;
  info.uId = (UINT_PTR)button;
  info.lpszText = const_cast<wchar_t *>(text);
  ::SendMessageW(g_CompactTooltips, add ? TTM_ADDTOOLW : TTM_UPDATETIPTEXTW, 0, (LPARAM)&info);
}

static bool SetCompactPinned(HWND window, bool pinned)
{
  if (!::SetWindowPos(window, pinned ? HWND_TOPMOST : HWND_NOTOPMOST,
      0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE))
  {
    ErrorMessage(HResultToMessage(HRESULT_FROM_WIN32(::GetLastError())));
    return false;
  }

  const HWND button = ::GetDlgItem(window, IDM_WINDOW_PIN);
  const wchar_t *label = pinned ? FeatureText(L"Unpin window", L"取消窗口置顶")
      : FeatureText(L"Pin window", L"窗口置顶");
  ::SendMessage(button, BM_SETCHECK, pinned ? BST_CHECKED : BST_UNCHECKED, 0);
  ::SetWindowTextW(button, label);
  SetCompactTooltip(window, IDM_WINDOW_PIN, label);
  ::InvalidateRect(button, NULL, FALSE);
  return true;
}

static HMENU CreateCompactExtractModeMenu(ECompactExtractMode current)
{
  HMENU menu = ::CreatePopupMenu();
  if (!menu)
    return NULL;

  for (unsigned i = kCompactExtractSmart; i <= kCompactExtractChoose; ++i)
  {
    MENUITEMINFOW item = {};
    item.cbSize = sizeof(item);
    item.fMask = MIIM_ID | MIIM_STRING | MIIM_STATE;
    item.fState = i == (unsigned)current ? MFS_CHECKED : MFS_UNCHECKED;
    item.wID = i + 1;
    item.dwTypeData = const_cast<wchar_t *>(CompactExtractModeText((ECompactExtractMode)i));
    if (!::InsertMenuItemW(menu, i, TRUE, &item))
    {
      ::DestroyMenu(menu);
      return NULL;
    }
  }
  return menu;
}

static void ChooseCompactExtractMode(HWND window)
{
  const HWND button = ::GetDlgItem(window, IDC_COMPACT_EXTRACT_MENU);
  if (!button)
    return;
  HMENU menu = CreateCompactExtractModeMenu(g_CompactExtractMode);
  if (!menu)
    return;
  RECT bounds;
  ::GetWindowRect(button, &bounds);
  const UINT choice = (UINT)::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTALIGN,
      bounds.right, bounds.bottom, 0, window, NULL);
  ::DestroyMenu(menu);
  if (choice >= 1 && choice <= 3)
  {
    g_CompactExtractMode = (ECompactExtractMode)(choice - 1);
    SetCompactTooltip(window, IDC_COMPACT_EXTRACT_MENU, CompactExtractModeText(g_CompactExtractMode));
    WriteWorkspaceSetting(L"CompactExtractMode", (DWORD)g_CompactExtractMode);
  }
}

void CApp::QueueCompactActionsUpdate()
{
  if (!g_CompactUpdateQueued)
    g_CompactUpdateQueued = ::PostMessage(_window, kUpdateCompactActions, 0, 0) != FALSE;
}

static int FileBoxIconIndex(unsigned index, const UString &name)
{
  DWORD attributes = g_FileBoxFileInfo[index].dwFileAttributes;
  if (attributes == INVALID_FILE_ATTRIBUTES)
    attributes = FILE_ATTRIBUTE_NORMAL;
  return g_Ext_to_Icon_Map.GetIconIndex(attributes, name);
}

static void UpdateFileBoxDelete(HWND window)
{
  const HWND files = ::GetDlgItem(window, IDC_FILE_BOX_FILES);
  ::EnableWindow(::GetDlgItem(window, IDM_FILE_BOX_DELETE), g_FileBoxExpanded
      ? ListView_GetSelectedCount(files) != 0 : g_FileBoxReferences.Size() != 0);
}

static void FitFileBoxColumn(HWND files)
{
  // The vertical scrollbar can appear or disappear after updating the rows or window size.
  // Re-read the available width so the name column never forces a horizontal scrollbar.
  for (int attempt = 0; attempt < 2; ++attempt)
  {
    RECT area;
    if (!::GetClientRect(files, &area) || area.right <= 0 ||
        ListView_GetColumnWidth(files, 0) == area.right)
      break;
    ListView_SetColumnWidth(files, 0, area.right);
  }
}

static void UpdateFileBoxList(HWND window)
{
  const HWND files = ::GetDlgItem(window, IDC_FILE_BOX_FILES);
  if (!files || !g_FileBoxExpanded
      || (g_FileBoxListPopulated && g_FileBoxListRevision == g_FileBoxRevision))
    return;

  g_FileBoxListRevision = g_FileBoxRevision;
  g_FileBoxListPopulated = true;
  ::SendMessage(files, WM_SETREDRAW, FALSE, 0);
  ListView_DeleteAllItems(files);
  FOR_VECTOR (index, g_FileBoxReferences)
  {
    UString name = FileBoxName(g_FileBoxReferences[index]);
    const int image = FileBoxIconIndex(index, name);
    if (g_FileBoxFileInfo[index].dwFileAttributes == INVALID_FILE_ATTRIBUTES)
      name += FeatureText(L" (original missing)", L"（原文件找不到）");
    LVITEMW item = {};
    item.mask = LVIF_TEXT | LVIF_IMAGE | LVIF_PARAM;
    item.iItem = index;
    item.pszText = name.GetBuf();
    item.iImage = image;
    item.lParam = index;
    ::SendMessageW(files, LVM_INSERTITEMW, 0, (LPARAM)&item);
  }
  ::SendMessage(files, WM_SETREDRAW, TRUE, 0);
  FitFileBoxColumn(files);
  ::RedrawWindow(files, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
  UpdateFileBoxDelete(window);
}

void CApp::UpdateCompactActions()
{
  if (!g_CompactMode)
    return;
  const HWND extract = ::GetDlgItem(_window, IDM_EXTRACT_ALL);
  if (!extract)
    return;

  CPanel &panel = GetFocusedPanel();
  if (g_FileBoxMode)
  {
    const UInt32 count = g_FileBoxReferences.Size();
    UString name;
    name.Add_UInt32(count);
    name += FeatureText(count == 1 ? L" file" : L" files", L" 个文件");
    const HWND toggle = ::GetDlgItem(_window, IDM_FILE_BOX_LIST);
    UString old;
    NWindows::CWindow(toggle).GetText(old);
    if (old != name)
      ::SetWindowTextW(toggle, name);
    UpdateFileBoxList(_window);
    UpdateFileBoxDelete(_window);
    return;
  }
  CRecordVector<UInt32> selected;
  panel.Get_ItemIndices_Operated(selected);
  const wchar_t *label = selected.IsEmpty()
      ? FeatureText(L"Extract all", L"解压全部")
      : FeatureText(L"Extract selected", L"解压所选");
  UString current;
  NWindows::CWindow(extract).GetText(current);
  if (current != label)
    ::SetWindowTextW(extract, label);
  const bool available = panel.CanExtractCompact();
  ::EnableWindow(extract, available);
  ::EnableWindow(::GetDlgItem(_window, IDC_COMPACT_EXTRACT_MENU), available);
}

static EPawzipToolbarGlyph CompactControlGlyph(UINT id, bool pinned)
{
  switch (id)
  {
    case IDC_COMPACT_THUMBNAILS: return kGlyphThumbnails;
    case IDC_COMPACT_SMALL_ICONS: return kGlyphSmallIcons;
    case IDC_COMPACT_LIST: return kGlyphList;
    case IDC_COMPACT_DETAILS: return kGlyphDetails;
    case IDM_OPEN_PARENT_FOLDER: return kGlyphParent;
    case IDM_WINDOW_PIN: return pinned ? kGlyphPinFilled : kGlyphPin;
    case IDM_FILE_BOX_ADD: return kGlyphPlus;
    case IDM_FILE_BOX_DELETE: return kGlyphDelete;
    case IDM_FILE_BOX_LIST: return g_FileBoxExpanded ? kGlyphChevronUp : kGlyphChevronDown;
    case IDM_EXTRACT_ALL: return kGlyphExtract;
    case IDC_COMPACT_EXTRACT_MENU: return kGlyphChevronDown;
    default: return kGlyphExpand;
  }
}

static void CreateCompactControls(HWND window)
{
  g_CompactTooltips = ::CreateWindowExW(WS_EX_TOOLWINDOW, TOOLTIPS_CLASSW, NULL,
      WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0, 0, 0, window, NULL, g_hInstance, NULL);
  const struct
  {
    UINT Id;
    const wchar_t *Label;
    const wchar_t *Tooltip;
  } controls[] = {
    {IDM_WINDOW_PIN, FeatureText(L"Pin window", L"窗口置顶"), NULL},
    {IDM_FILE_BOX_LIST, FeatureText(L"View files", L"查看文件"), NULL},
    {IDM_FILE_BOX_ADD, FeatureText(L"Add a file", L"添加文件"), NULL},
    {IDM_FILE_BOX_DELETE, FeatureText(L"Manage files in the list", L"在列表中管理文件"), NULL},
    {IDM_OPEN_PARENT_FOLDER, FeatureText(L"Up one level", L"向上一级"), NULL},
    {IDC_COMPACT_THUMBNAILS, FeatureText(L"Thumbnails", L"缩略图"), NULL},
    {IDC_COMPACT_SMALL_ICONS, FeatureText(L"Small icons", L"小图标"), NULL},
    {IDC_COMPACT_LIST, FeatureText(L"List", L"列表"), NULL},
    {IDC_COMPACT_DETAILS, FeatureText(L"Details", L"详细信息"), NULL},
    {IDM_EXTRACT_ALL, FeatureText(L"Extract all", L"解压全部"), NULL},
    {IDC_COMPACT_EXTRACT_MENU, FeatureText(L"Extraction mode", L"解压模式"), CompactExtractModeText(g_CompactExtractMode)},
    {IDM_COMPACT_MODE, FeatureText(L"Back to workspace", L"返回工作区"), NULL}
  };
  for (unsigned i = 0; i < Z7_ARRAY_SIZE(controls); ++i)
  {
    const DWORD style = controls[i].Id == IDM_WINDOW_PIN ? BS_CHECKBOX | BS_PUSHLIKE : BS_PUSHBUTTON;
    const HWND button = ::CreateWindowW(L"BUTTON", controls[i].Label,
        WS_CHILD | WS_TABSTOP | style, 0, 0, 0, 0, window,
        (HMENU)(UINT_PTR)controls[i].Id, g_hInstance, NULL);
    if (!button)
      continue;
    ::SendMessage(button, WM_SETFONT, (WPARAM)NPawzipStyle::StyleFonts().Body, FALSE);
    InstallKubaiButtonMotion(button, CompactControlGlyph(controls[i].Id, false));
    if (controls[i].Id != IDM_EXTRACT_ALL)
      SetCompactTooltip(window, controls[i].Id, controls[i].Tooltip ? controls[i].Tooltip : controls[i].Label, true);
  }
}

static void CreateFileBoxList(HWND window)
{
  using namespace NPawzipStyle;
  const HWND files = ::CreateWindowW(WC_LISTVIEWW, FeatureText(L"Files", L"文件列表"),
      WS_CHILD | WS_TABSTOP | LVS_REPORT | LVS_NOCOLUMNHEADER | LVS_SHOWSELALWAYS | LVS_SHAREIMAGELISTS,
      0, 0, 0, 0, window, (HMENU)(UINT_PTR)IDC_FILE_BOX_FILES, g_hInstance, NULL);
  if (!files)
    return;
  InstallScrollbars(files, kScrollList, kScrollRaised);
  ::SendMessage(files, WM_SETFONT, (WPARAM)StyleFonts().Body, FALSE);
  ListView_SetExtendedListViewStyle(files, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_INFOTIP);
  ListView_SetImageList(files, Shell_Get_SysImageList_smallIcons(true), LVSIL_SMALL);
  LVCOLUMNW column = {};
  column.mask = LVCF_WIDTH;
  column.cx = Scale(260);
  ::SendMessageW(files, LVM_INSERTCOLUMNW, 0, (LPARAM)&column);
}

static int FileBoxListHeight()
{
  return g_FileBoxExpanded
      ? MyMax(g_FileBoxListHeight, NPawzipStyle::Scale(kFileBoxMinListHeight)) : 0;
}

static int FileBoxOverviewBottom(int clientHeight)
{
  return clientHeight - FileBoxListHeight();
}

static const int kCompactButtonSide = 32;
static const int kCompactExtractWidth = 126;
static const int kCompactExtractArrowWidth = 28;

static void LayoutCompactControls(HWND window, int width, int top)
{
  using namespace NPawzipStyle;
  const int pad = Scale(14);
  const int height = Scale(kCompactButtonSide);
  const int side = height;
  const int y = top + (CommandHeight() - height) / 2;
  const bool compactList = g_CompactMode && !g_FileBoxMode;
  PlacePane(::GetDlgItem(window, IDM_OPEN_PARENT_FOLDER), pad, y, side, height, compactList);
  for (unsigned i = 0; i < Z7_ARRAY_SIZE(kCompactViewButtons); ++i)
    PlacePane(::GetDlgItem(window, kCompactViewButtons[i]),
        pad + side + Scale(11) + (int)i * side, y, side, height, compactList);

  int right = width - pad;
  PlacePane(::GetDlgItem(window, IDM_COMPACT_MODE), right - side, y, side, height, compactList);
  right -= side + Scale(10);
  const int arrowWidth = Scale(kCompactExtractArrowWidth);
  PlacePane(::GetDlgItem(window, IDC_COMPACT_EXTRACT_MENU), right - arrowWidth, y,
      arrowWidth, height, compactList);
  right -= arrowWidth;
  const int extractWidth = Scale(kCompactExtractWidth);
  PlacePane(::GetDlgItem(window, IDM_EXTRACT_ALL), right - extractWidth, y,
      extractWidth, height, compactList);

  if (g_FileBoxMode)
  {
    RECT client = {};
    ::GetClientRect(window, &client);
    const int overviewBottom = FileBoxOverviewBottom(client.bottom);
    const int margin = Scale(kFileBoxMargin);
    const int actionHeight = Scale(kFileBoxActionHeight);
    const int footer = overviewBottom - actionHeight - margin;
    const int listWidth = Scale(114);
    PlacePane(::GetDlgItem(window, IDM_FILE_BOX_ADD), margin, footer, actionHeight, actionHeight, true);
    PlacePane(::GetDlgItem(window, IDM_FILE_BOX_LIST), (width - listWidth) / 2, footer,
        listWidth, actionHeight, true);
    PlacePane(::GetDlgItem(window, IDM_FILE_BOX_DELETE), width - margin - actionHeight,
        footer, actionHeight, actionHeight, true);
    const HWND files = ::GetDlgItem(window, IDC_FILE_BOX_FILES);
    if (files)
    {
      const bool highContrast = IsHighContrast();
      const COLORREF paper = highContrast ? ::GetSysColor(COLOR_WINDOW) : Raised();
      ListView_SetBkColor(files, paper);
      ListView_SetTextBkColor(files, paper);
      ListView_SetTextColor(files, highContrast ? ::GetSysColor(COLOR_WINDOWTEXT) : Ink());
      const int listY = overviewBottom + Scale(10);
      const int listInset = margin + Scale(7);
      PlacePane(files, listInset, listY, width - 2 * listInset,
          MyMax(0, (int)client.bottom - listY - margin - Scale(5)), g_FileBoxExpanded);
      if (g_FileBoxExpanded)
        FitFileBoxColumn(files);
    }
  }
}

static bool DrawCompactControl(const NMHDR *notice, LRESULT &result)
{
  if (!notice || notice->code != (UINT)NM_CUSTOMDRAW)
    return false;
  const UINT id = (UINT)notice->idFrom;
  const bool view = id >= IDC_COMPACT_THUMBNAILS && id <= IDC_COMPACT_DETAILS;
  if (!view && id != IDM_EXTRACT_ALL && id != IDC_COMPACT_EXTRACT_MENU
      && id != IDM_COMPACT_MODE && id != IDM_OPEN_PARENT_FOLDER && id != IDM_WINDOW_PIN
      && id != IDM_FILE_BOX_LIST && id != IDM_FILE_BOX_ADD && id != IDM_FILE_BOX_DELETE)
    return false;
  const NMCUSTOMDRAW &draw = *(const NMCUSTOMDRAW *)notice;
  if (draw.dwDrawStage != CDDS_PREPAINT)
    return false;

  using namespace NPawzipStyle;
  const HDC dc = draw.hdc;
  const RECT area = draw.rc;
  const bool highContrast = IsHighContrast();
  const bool enabled = (draw.uItemState & CDIS_DISABLED) == 0;
  const bool hot = (draw.uItemState & CDIS_HOT) != 0;
  const bool pressed = (draw.uItemState & CDIS_SELECTED) != 0;
  const bool checked = (view && id - IDC_COMPACT_THUMBNAILS == g_App.GetListViewMode())
      || (id == IDM_WINDOW_PIN && ::SendMessage(notice->hwndFrom, BM_GETCHECK, 0, 0) == BST_CHECKED);
  const bool split = id == IDM_EXTRACT_ALL || id == IDC_COMPACT_EXTRACT_MENU;
  const bool pin = id == IDM_WINDOW_PIN;
  const bool fileBoxAction = g_FileBoxMode && !pin;
  const bool fileBoxListOpen = id == IDM_FILE_BOX_LIST && g_FileBoxExpanded;
  const bool accent = split || checked || id == IDM_FILE_BOX_ADD || (highContrast && fileBoxListOpen);
  const bool compactToolbar = !g_FileBoxMode && !pin;
  if (highContrast)
    Fill(dc, area, ::GetSysColor(COLOR_BTNFACE));
  else
    DrawAtmosphere(notice->hwndFrom, dc, area, kAtmosphereCanvas);

  RECT button = area;
  ::InflateRect(&button, -1, -1);
  if (pin)
  {
    if (checked || pressed || hot)
    {
      const COLORREF face = highContrast ? ::GetSysColor(checked ? COLOR_HIGHLIGHT : COLOR_BTNFACE)
          : checked ? (hot ? AccentHover() : Accent()) : Blend(Header(), Ink(), pressed ? 17 : 9);
      RoundedMaterial(dc, button, Scale(18), face, face, CLR_INVALID);
    }
  }
  else if (highContrast)
  {
    Fill(dc, button, ::GetSysColor(accent ? COLOR_HIGHLIGHT : COLOR_BTNFACE));
    ::SetDCBrushColor(dc, ::GetSysColor(COLOR_BTNTEXT));
    ::FrameRect(dc, &button, (HBRUSH)::GetStockObject(DC_BRUSH));
  }
  else if (compactToolbar && split)
  {
    if (id == IDM_EXTRACT_ALL)
      button.right += Scale(kCompactExtractArrowWidth) + 1;
    else
      button.left -= Scale(kCompactExtractWidth) + 1;
    const COLORREF face = !enabled ? Blend(Header(), Accent(), 15)
        : pressed ? Blend(PrimaryAction(), OnAccent(), 17) : hot ? AccentHover() : PrimaryAction();
    RoundedMaterial(dc, button, Scale(22), face, face, CLR_INVALID);
  }
  else if (compactToolbar)
  {
    if (view)
    {
      const int segment = id - IDC_COMPACT_THUMBNAILS;
      const int side = Scale(kCompactButtonSide);
      const RECT backing = {area.left - segment * side, area.top,
          area.right + (3 - segment) * side, area.bottom};
      DrawAtmosphere(notice->hwndFrom, dc, backing, kAtmosphereGlass, Scale(24));
      ::InflateRect(&button, -Scale(3), -Scale(3));
    }
    if (checked || hot || pressed || !view)
    {
      const COLORREF face = checked ? (hot ? AccentHover() : Accent())
          : pressed ? Blend(Raised(), Ink(), 12) : hot ? Blend(Raised(), Ink(), 7) : Raised();
      if (checked)
        RoundedMaterial(dc, button, Scale(16), face, face, CLR_INVALID);
      else
        DrawAtmosphere(notice->hwndFrom, dc, button, hot || pressed ? kAtmosphereElevated : kAtmosphereGlass, Scale(20));
    }
  }
  else if (fileBoxAction)
  {
    if (accent)
      Button(dc, button, true, pressed, hot, enabled);
    else if (enabled || id != IDM_FILE_BOX_DELETE)
      DrawAtmosphere(notice->hwndFrom, dc, button,
          hot || pressed || fileBoxListOpen ? kAtmosphereElevated : kAtmosphereGlass, Scale(24));
  }

  const COLORREF ink = highContrast
      ? ::GetSysColor(!enabled ? COLOR_GRAYTEXT : accent ? COLOR_HIGHLIGHTTEXT : COLOR_BTNTEXT)
      : !enabled ? MutedInk() : accent ? OnAccent() : fileBoxListOpen ? AccentInk() : Ink();
  if (id == IDC_COMPACT_EXTRACT_MENU)
  {
    RECT seam = {area.left, area.top + Scale(6), area.left + 1, area.bottom - Scale(6)};
    Fill(dc, seam, highContrast || !enabled ? ink : Blend(Accent(), OnAccent(), 30));
  }

  const EPawzipToolbarGlyph glyph = CompactControlGlyph(id, checked);
  const bool labeled = id == IDM_EXTRACT_ALL || id == IDM_FILE_BOX_LIST;
  const int size = Scale(id == IDC_COMPACT_EXTRACT_MENU || id == IDM_WINDOW_PIN ? 16 : 20);
  const int iconX = id == IDM_FILE_BOX_LIST ? area.right - size - Scale(9)
      : labeled ? area.left + Scale(10) : (area.left + area.right - size) / 2;
  DrawKubaiButtonGlyph(notice->hwndFrom, dc, glyph, iconX,
      (area.top + area.bottom - size) / 2, size, ink);

  const int saved = ::SaveDC(dc);
  if (saved)
  {
    if (labeled)
    {
      UString label;
      NWindows::CWindow(notice->hwndFrom).GetText(label);
      RECT text = {iconX + size + Scale(6), area.top, area.right - Scale(6), area.bottom};
      if (id == IDM_FILE_BOX_LIST)
      {
        text.left = area.left + Scale(9);
        text.right = iconX - Scale(1);
      }
      ::SetBkMode(dc, TRANSPARENT);
      ::SetTextColor(dc, ink);
      ::SelectObject(dc, StyleFonts().Body);
      ::DrawTextW(dc, label, -1, &text, (id == IDM_FILE_BOX_LIST ? DT_CENTER : DT_LEFT)
          | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    if ((draw.uItemState & CDIS_FOCUS)
        && !(::SendMessage(notice->hwndFrom, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS))
    {
      RECT focus = area;
      ::InflateRect(&focus, -Scale(4), -Scale(4));
      ::DrawFocusRect(dc, &focus);
    }
    ::RestoreDC(dc, saved);
  }
  result = CDRF_SKIPDEFAULT;
  return true;
}

static void AddFileToBox(HWND window)
{
  CBrowseInfo picker;
  picker.hwndOwner = window;
  picker.lpstrTitle = FeatureText(L"Add a file to the File Box", L"添加文件到文件盒");
  CObjectVector<CBrowseFilterInfo> filters;
  CBrowseFilterInfo &any = filters.AddNew();
  any.Description = FeatureText(L"All files", L"所有文件");
  any.Masks.Add(UString(L"*"));
  if (!picker.BrowseForFile(filters))
    return;
  UStringVector paths;
  paths.Add(picker.FilePath);
  AddFileBoxReferences(window, paths);
}

static void ToggleFileBoxList(HWND window)
{
  const HWND files = ::GetDlgItem(window, IDC_FILE_BOX_FILES);
  if (!files)
    return;
  RECT bounds;
  ::GetWindowRect(window, &bounds);
  MONITORINFO monitor = {};
  monitor.cbSize = sizeof(monitor);
  int top = bounds.top;
  int height = RECT_SIZE_Y(bounds);
  g_FileBoxExpanded = !g_FileBoxExpanded;
  if (g_FileBoxExpanded)
  {
    g_FileBoxListHeight = NPawzipStyle::Scale(168);
    if (::GetMonitorInfo(::MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor))
    {
      const RECT &work = monitor.rcWork;
      g_FileBoxListHeight = MyMax(0, MyMin(g_FileBoxListHeight, (int)RECT_SIZE_Y(work) - height));
      top = MyMax(work.top, MyMin(bounds.top, work.bottom - height - g_FileBoxListHeight));
    }
    height += g_FileBoxListHeight;
  }
  else
  {
    height = MyMax(NPawzipStyle::Scale(kFileBoxMinHeight), height - g_FileBoxListHeight);
    ::SetFocus(::GetDlgItem(window, IDM_FILE_BOX_LIST));
  }
  SetCompactTooltip(window, IDM_FILE_BOX_LIST, g_FileBoxExpanded
      ? FeatureText(L"Collapse file list", L"收起文件列表")
      : FeatureText(L"View files", L"查看文件"), false);
  SetCompactTooltip(window, IDM_FILE_BOX_DELETE, g_FileBoxExpanded
      ? FeatureText(L"Remove selected references", L"移除所选引用")
      : FeatureText(L"Manage files in the list", L"在列表中管理文件"));
  ::SetWindowPos(window, NULL, bounds.left, top, RECT_SIZE_X(bounds), height, SWP_NOACTIVATE | SWP_NOZORDER);
  g_App.MoveSubWindows();
  if (g_FileBoxExpanded)
    ::SetFocus(files);
}

static int FileBoxListIndex(HWND files, int row)
{
  LVITEMW item = {};
  item.mask = LVIF_PARAM;
  item.iItem = row;
  return ::SendMessageW(files, LVM_GETITEMW, 0, (LPARAM)&item) ? (int)item.lParam : -1;
}

static void GetSelectedFileBoxPaths(HWND files, UStringVector &paths, bool requireExisting)
{
  int row = -1;
  while ((row = ListView_GetNextItem(files, row, LVNI_SELECTED)) >= 0)
  {
    const int index = FileBoxListIndex(files, row);
    if (index >= 0 && (unsigned)index < g_FileBoxReferences.Size() &&
        (!requireExisting || ::GetFileAttributesW(g_FileBoxReferences[index]) != INVALID_FILE_ATTRIBUTES))
      paths.Add(g_FileBoxReferences[index]);
  }
}

static void RefreshFileBoxWindow(HWND window)
{
  const HWND list = ::GetDlgItem(window, IDC_FILE_BOX_FILES);
  UStringVector selected;
  if (g_FileBoxExpanded && list)
    GetSelectedFileBoxPaths(list, selected, false);
  if (ReloadFileBoxReferences())
  {
    g_App.UpdateCompactActions();
    FOR_VECTOR (i, selected)
    {
      const unsigned index = FindFileBoxPath(g_FileBoxReferences, selected[i]);
      if (index != g_FileBoxReferences.Size())
        ListView_SetItemState(list, index, LVIS_SELECTED, LVIS_SELECTED);
    }
    ::InvalidateRect(window, NULL, TRUE);
  }
}

static void RemoveFileBoxSelection(HWND window)
{
  if (!g_FileBoxExpanded)
  {
    ToggleFileBoxList(window);
    return;
  }
  UStringVector paths;
  GetSelectedFileBoxPaths(::GetDlgItem(window, IDC_FILE_BOX_FILES), paths, false);
  if (paths.IsEmpty())
    return;
  const HRESULT result = ChangeFileBoxPaths(paths, false);
  if (result != S_OK)
    ErrorMessage(HResultToMessage(result));
  else
    RefreshFileBoxWindow(window);
}

static void OpenFileBoxItem(HWND files, int row)
{
  if (row < 0)
    row = ListView_GetNextItem(files, -1, LVNI_SELECTED);
  const int index = FileBoxListIndex(files, row);
  if (index < 0 || (unsigned)index >= g_FileBoxReferences.Size())
    return;
  const UString path = g_FileBoxReferences[index];
  if (::GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
  {
    ::MessageBoxW(g_HWND, FeatureText(L"The original file has been moved or deleted.",
        L"原文件可能已移动或删除。"), FeatureText(L"File Box", L"文件盒"), MB_OK | MB_ICONINFORMATION);
    RefreshFileBoxWindow(g_HWND);
    return;
  }
  const INT_PTR result = (INT_PTR)::ShellExecuteW(g_HWND, L"open", path, NULL, NULL, SW_SHOWNORMAL);
  if (result <= 32)
    ErrorMessage(HResultToMessage(HRESULT_FROM_WIN32((DWORD)result)));
}

static void HandleFileBoxListNotify(HWND window, const NMHDR *notice)
{
  const HWND files = notice->hwndFrom;
  switch (notice->code)
  {
    case LVN_ITEMCHANGED:
      UpdateFileBoxDelete(window);
      break;
    case NM_DBLCLK:
    {
      const int row = ((const NMITEMACTIVATE *)notice)->iItem;
      if (row >= 0)
        OpenFileBoxItem(files, row);
      break;
    }
    case LVN_BEGINDRAG:
    {
      UStringVector paths;
      GetSelectedFileBoxPaths(files, paths, true);
      DragFileBoxReferences(paths);
      RefreshFileBoxWindow(window);
      break;
    }
    case LVN_GETINFOTIPW:
    {
      NMLVGETINFOTIPW &tip = *(NMLVGETINFOTIPW *)notice;
      const int index = FileBoxListIndex(files, tip.iItem);
      if (index >= 0 && (unsigned)index < g_FileBoxReferences.Size() && tip.cchTextMax > 0)
        ::lstrcpynW(tip.pszText, g_FileBoxReferences[index], tip.cchTextMax);
      break;
    }
    case LVN_KEYDOWN:
      switch (((const NMLVKEYDOWN *)notice)->wVKey)
      {
        case VK_RETURN: OpenFileBoxItem(files, -1); break;
        case VK_ESCAPE: ToggleFileBoxList(window); break;
      }
      break;
  }
}

static void FocusWorkspaceSearch(HWND window);
static void RunWorkspaceSearch(HWND window);

static bool HandleWorkspaceCommand(HWND window, unsigned command)
{
  if (!g_CompactMode && command == IDM_ARCHIVE_FIND)
  {
    FocusWorkspaceSearch(window);
    return true;
  }
  if (!g_CompactMode && command == IDM_ARCHIVE_FIND_NEXT)
  {
    RunWorkspaceSearch(window);
    return true;
  }
  if (g_FileBoxMode)
  {
    switch (command)
    {
      case IDM_FILE_BOX_LIST:
        ToggleFileBoxList(window);
        return true;
      case IDM_FILE_BOX_ADD:
        AddFileToBox(window);
        return true;
      case IDM_FILE_BOX_DELETE:
        RemoveFileBoxSelection(window);
        return true;
      case IDM_WINDOW_PIN:
        SetCompactPinned(window, (::GetWindowLongPtr(window, GWL_EXSTYLE) & WS_EX_TOPMOST) == 0);
        return true;
      default:
        // The File Box popup does not dispatch file manager operations to its hidden panel.
        return true;
    }
  }
  if (g_CompactMode && command == IDM_WINDOW_PIN)
  {
    SetCompactPinned(window, (::GetWindowLongPtr(window, GWL_EXSTYLE) & WS_EX_TOPMOST) == 0);
    return true;
  }
  if (g_CompactMode && (command == IDM_COMPACT_ZOOM_IN || command == IDM_COMPACT_ZOOM_OUT))
  {
    g_App.GetFocusedPanel().ChangeCompactZoom(command == IDM_COMPACT_ZOOM_IN ? 20 : -20);
    return true;
  }
  if (g_CompactMode && command == IDM_OPEN_PARENT_FOLDER)
  {
    CPanel &panel = g_App.GetFocusedPanel();
    panel.OpenParentFolder();
    return true;
  }
  if (g_CompactMode && command >= IDC_COMPACT_THUMBNAILS && command <= IDC_COMPACT_DETAILS)
  {
    const UInt32 oldView = g_App.GetListViewMode();
    g_App.SetListViewMode(command - IDC_COMPACT_THUMBNAILS);
    g_App.GetFocusedPanel().SetFocusToList();
    ::InvalidateRect(::GetDlgItem(window, kCompactViewButtons[oldView]), NULL, FALSE);
    ::InvalidateRect(::GetDlgItem(window, command), NULL, FALSE);
    return true;
  }
  if (command == IDC_COMPACT_EXTRACT_MENU && g_CompactMode)
  {
    ChooseCompactExtractMode(window);
    return true;
  }
  if ((command < IDM_COMPACT_MODE || command > IDM_EXTRACT_ALL)
      && (command < IDM_BROWSE_IN_COLUMNS || command > IDM_DISCARD_ARCHIVE_EDIT))
    return false;
  CPanel &panel = g_App.GetFocusedPanel();
  switch (command)
  {
    case IDM_COMPACT_MODE:
      SetCompactMode(window, !g_CompactMode);
      break;
    case IDM_DIRECT_ACTION:
      RunDirectAction(window, panel);
      break;
    case IDM_PASSWORD_BOOK:
      ManagePasswordBook(window);
      break;
    case IDM_FILE_BOX:
      ShowFileBoxWindow();
      break;
    case IDM_SEND_TO_FILE_BOX:
    {
      CRecordVector<UInt32> items;
      panel.Get_ItemIndices_Operated(items);
      if (panel.IsArcFolder())
      {
        StageFileBoxArchiveItems(panel, items);
        break;
      }
      if (!panel.IsFSFolder())
        break;

      UStringVector paths;
      FOR_VECTOR (i, items)
        paths.Add(panel.GetItemFullPath(items[i]));
      if (!paths.IsEmpty())
        AddFileBoxReferences(window, paths);
      break;
    }
    case IDM_START_ARCHIVE_EDIT:
      panel.StartArchiveEdit();
      break;
    case IDM_SAVE_ARCHIVE_EDIT:
      panel.FinishArchiveEdit(true);
      break;
    case IDM_DISCARD_ARCHIVE_EDIT:
      if (!panel.ArchiveEditChanged() || ::MessageBoxW(window,
          FeatureText(L"Discard the changes in the working copy?", L"放弃副本中的所有修改吗？"),
          L"Originium", MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES)
        panel.FinishArchiveEdit(false);
      break;
    case IDM_UNDO_ARCHIVE_EDIT:
      panel.UndoArchiveEdit();
      break;
    case IDM_BROWSE_IN_COLUMNS:
    {
      CRecordVector<UInt32> items;
      panel.Get_ItemIndices_Operated(items);
      if (items.Size() != 1 || !panel.IsItem_Folder(items[0]))
      {
        ErrorMessage(FeatureText(L"Select one folder.", L"请选择一个文件夹。"));
        break;
      }
      if (g_CompactMode)
        SetCompactMode(window, false);
      UString path = panel.IsFSFolder() ? panel.GetItemFullPath(items[0])
          : panel._currentFolderPrefix + panel.GetItemRelPath2(items[0]);
      NFile::NName::NormalizeDirPathPrefix(path);
      HRESULT result = S_OK;
      if (g_App.NumPanels == 1)
        result = g_App.SwitchOnOffOnePanel();
      if (result == S_OK)
        result = g_App.Panels[1 - g_App.LastFocusedPanel].BindToPathAndRefresh(path);
      if (result != S_OK && result != E_ABORT)
        ErrorMessage(HResultToMessage(result));
      break;
    }
    case IDM_EXTRACT_ALL:
      if (g_CompactMode && panel.CanExtractCompact())
      {
        const HRESULT result = panel.ExtractCompact(g_CompactExtractMode);
        if (result != S_OK && result != E_ABORT)
          panel.MessageBox_Error_HRESULT(result);
      }
      break;
  }
  return true;
}
#endif

// HRESULT LoadGlobalCodecs();
void FreeGlobalCodecs();

#ifndef UNDER_CE

#ifdef Z7_USE_DYN_ComCtl32Version
Z7_DIAGNOSTIC_IGNORE_CAST_FUNCTION

DWORD g_ComCtl32Version;

static DWORD GetDllVersion(LPCTSTR dllName)
{
  DWORD dwVersion = 0;
  const HMODULE hmodule = LoadLibrary(dllName);
  if (hmodule)
  {
    const
     DLLGETVERSIONPROC f_DllGetVersion = Z7_GET_PROC_ADDRESS(
     DLLGETVERSIONPROC, hmodule,
    "DllGetVersion");
    if (f_DllGetVersion)
    {
      DLLVERSIONINFO dvi;
      ZeroMemory(&dvi, sizeof(dvi));
      dvi.cbSize = sizeof(dvi);
      const HRESULT hr = f_DllGetVersion(&dvi);
      if (SUCCEEDED(hr))
        dwVersion = (DWORD)MAKELONG(dvi.dwMinorVersion, dvi.dwMajorVersion);
    }
    FreeLibrary(hmodule);
  }
  return dwVersion;
}

#endif
#endif

bool g_IsSmallScreen = false;

extern
bool g_LVN_ITEMACTIVATE_Support;
bool g_LVN_ITEMACTIVATE_Support = true;
// LVN_ITEMACTIVATE replaces both NM_DBLCLK & NM_RETURN
// Windows 2000
// NT/98 + IE 3 (g_ComCtl32Version >= 4.70)


static const int kNumDefaultPanels = 1;
static int WorkspaceSplitterWidth()
{
  #ifndef UNDER_CE
  return NPawzipStyle::Scale(10) | 1;
  #else
  return 4;
  #endif
}
static const int kSplitterRateMax = 1 << 16;
static const int kPanelSizeMin = 120;


class CSplitterPos
{
  int _ratio; // 10000 is max
  int _pos;
  int _fullWidth;
  void SetRatioFromPos(HWND hWnd)
    { _ratio = (_pos + WorkspaceSplitterWidth() / 2) * kSplitterRateMax /
        MyMax(GetWidth(hWnd), 1); }
public:
  int GetPos() const
    { return _pos; }
  int GetLayoutPos(int width) const
  {
    const int available = MyMax(width - WorkspaceSplitterWidth(), 0);
    if (available < kPanelSizeMin * 2)
      return available / 2;
    if (width == _fullWidth)
      return _pos;
    return MyMax(kPanelSizeMin, MyMin(available - kPanelSizeMin,
        MulDiv(width, _ratio, kSplitterRateMax) - WorkspaceSplitterWidth() / 2));
  }
  int GetWidth(HWND hWnd) const
  {
    RECT rect;
    ::GetClientRect(hWnd, &rect);
    return rect.right;
  }
  void SetRatio(HWND hWnd, int aRatio)
  {
    _ratio = aRatio;
    SetPosFromRatio(hWnd);
  }
  void SetPosPure(HWND hWnd, int pos)
  {
    int posMax = GetWidth(hWnd) - WorkspaceSplitterWidth();
    if (posMax < kPanelSizeMin * 2)
      pos = posMax / 2;
    else
    {
      if (pos > posMax - kPanelSizeMin)
        pos = posMax - kPanelSizeMin;
      else if (pos < kPanelSizeMin)
        pos = kPanelSizeMin;
    }
    _pos = pos;
  }
  void SetPos(HWND hWnd, int pos)
  {
    _fullWidth = GetWidth(hWnd);
    SetPosPure(hWnd, pos);
    SetRatioFromPos(hWnd);
  }
  #ifndef UNDER_CE
  void SetPosInLayout(HWND window, int width, int pos)
  {
    const int available = MyMax(0, width - WorkspaceSplitterWidth());
    pos = available < kPanelSizeMin * 2 ? available / 2
        : MyMax(kPanelSizeMin, MyMin(pos, available - kPanelSizeMin));
    _ratio = MulDiv(pos + WorkspaceSplitterWidth() / 2, kSplitterRateMax, MyMax(width, 1));
    _fullWidth = GetWidth(window);
    SetPosPure(window, MulDiv(_fullWidth, _ratio, kSplitterRateMax) - WorkspaceSplitterWidth() / 2);
  }
  #endif
  void SetPosFromRatio(HWND hWnd)
  {
    int fullWidth = GetWidth(hWnd);
    if (_fullWidth != fullWidth && fullWidth != 0)
    {
      _fullWidth = fullWidth;
      SetPosPure(hWnd, GetWidth(hWnd) * _ratio / kSplitterRateMax - WorkspaceSplitterWidth() / 2);
    }
  }
};

static bool g_CanChangeSplitter = false;
static UInt32 g_SplitterPos = 0;
static CSplitterPos g_Splitter;
static bool g_PanelsInfoDefined = false;
static bool g_WindowWasCreated = false;

static int g_StartCaptureMousePos;
static int g_StartCaptureSplitterPos;
#ifndef UNDER_CE
static bool g_SplitterDragging;
static bool g_SplitterHot;
static RECT g_WorkspaceSplitterBounds;
static int g_WorkspacePaneLeft;
static int g_WorkspacePaneWidth;

static void LayoutWorkspacePanels(CApp &app, int left, int top, int width, int height)
{
  const int first = g_Splitter.GetLayoutPos(width);
  const int second = first + WorkspaceSplitterWidth();
  g_WorkspacePaneLeft = left;
  g_WorkspacePaneWidth = width;
  ::SetRect(&g_WorkspaceSplitterBounds, left + first, top, left + second, top + height);
  NPawzipStyle::PositionChild(app.Panels[0], left, top, first, height);
  NPawzipStyle::PositionChild(app.Panels[1], left + second, top, MyMax(0, width - second), height);
}

static void MoveWorkspaceSplitter(HWND window, int pos)
{
  const RECT previous = g_WorkspaceSplitterBounds;
  g_Splitter.SetPosInLayout(window, g_WorkspacePaneWidth, pos);
  if (g_WorkspacePaneLeft + g_Splitter.GetLayoutPos(g_WorkspacePaneWidth) == previous.left)
    return;
  LayoutWorkspacePanels(g_App, g_WorkspacePaneLeft, previous.top, g_WorkspacePaneWidth, RECT_SIZE_Y(previous));
  ::RedrawWindow(window, &g_WorkspaceSplitterBounds, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_NOCHILDREN);
  for (unsigned i = 0; i < 2; ++i)
    if (g_App.Panels[i].PanelCreated)
      ::RedrawWindow(g_App.Panels[i], NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

static bool IsOverWorkspaceSplitter(POINT point)
{
  return ::PtInRect(&g_WorkspaceSplitterBounds, point) != FALSE;
}

static void SetWorkspaceSplitterHot(HWND window, bool hot)
{
  if (g_SplitterHot == hot)
    return;
  g_SplitterHot = hot;
  ::InvalidateRect(window, &g_WorkspaceSplitterBounds, TRUE);
  if (hot)
  {
    TRACKMOUSEEVENT tracking = {};
    tracking.cbSize = sizeof(tracking);
    tracking.dwFlags = TME_LEAVE;
    tracking.hwndTrack = window;
    ::TrackMouseEvent(&tracking);
  }
}

static bool ZoomCompactFileList(HWND window, WPARAM key)
{
  switch (key)
  {
    case VK_OEM_PLUS:
    case VK_ADD:
      ::SendMessage(window, WM_COMMAND, IDM_COMPACT_ZOOM_IN, 0);
      return true;
    case VK_OEM_MINUS:
    case VK_SUBTRACT:
      ::SendMessage(window, WM_COMMAND, IDM_COMPACT_ZOOM_OUT, 0);
      return true;
  }
  return false;
}
#endif

CApp g_App;

#ifndef UNDER_CE
static bool HandleCrateSearch(HWND window, const MSG &message);
#endif

LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);

static const wchar_t * const kWindowClass = Z7_UI_PRODUCT_NAME_W L"::FM";

#ifdef UNDER_CE
#define WS_OVERLAPPEDWINDOW ( \
  WS_OVERLAPPED   | \
  WS_CAPTION      | \
  WS_SYSMENU      | \
  WS_THICKFRAME   | \
  WS_MINIMIZEBOX  | \
  WS_MAXIMIZEBOX)
#endif


/*
typedef HRESULT (WINAPI *Func_SetWindowTheme)(
  HWND    hwnd,
  LPCWSTR pszSubAppName,
  LPCWSTR pszSubIdList
);

typedef BOOL (WINAPI *Func_AllowDarkModeForWindow)(
  HWND a_HWND, BOOL a_Allow);

enum PreferredAppMode
{
  Default,
  AllowDark,
  ForceDark,
  ForceLight,
  Max
};
// ordinal 135, in 1903
typedef BOOL (WINAPI *Func_SetPreferredAppMode)(PreferredAppMode appMode);

typedef HRESULT (WINAPI *Func_DwmSetWindowAttribute)(
       HWND    hwnd,
       DWORD   dwAttribute,
       LPCVOID pvAttribute,
       DWORD   cbAttribute
);
*/

static BOOL InitInstance(int nCmdShow)
{
  CWindow wnd;

  // LoadString(hInstance, IDS_CLASS, windowClass, MAX_LOADSTRING);

  UString title ("Originium");

  /*
  //If it is already running, then focus on the window
  hWnd = FindWindow(windowClass, title);
  if (hWnd)
  {
    SetForegroundWindow ((HWND) (((DWORD)hWnd) | 0x01));
    return 0;
  }
  */

  WNDCLASSW wc;

  // wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.style = 0;
  wc.lpfnWndProc = (WNDPROC) WndProc;
  wc.cbClsExtra = 0;
  wc.cbWndExtra = 0;
  wc.hInstance = g_hInstance;
  wc.hIcon = LoadIcon(g_hInstance, MAKEINTRESOURCE(IDI_ICON));

  // wc.hCursor = LoadCursor (NULL, IDC_ARROW);
  wc.hCursor = ::LoadCursor(NULL, IDC_ARROW);
  // wc.hbrBackground = (HBRUSH) GetStockObject(WHITE_BRUSH);
  wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);

  wc.lpszMenuName =
    #ifdef UNDER_CE
    0
    #else
    MAKEINTRESOURCEW(IDM_MENU)
    #endif
    ;

  #ifndef UNDER_CE
  const wchar_t *windowClass = g_FileBoxMode ? kFileBoxWindowClass : kWindowClass;
  #else
  const wchar_t *windowClass = kWindowClass;
  #endif
  wc.lpszClassName = windowClass;

  if (MyRegisterClass(&wc) == 0)
    return FALSE;

  // RECT rect;
  // GetClientRect(hWnd, &rect);

  #ifdef UNDER_CE
  const DWORD style = WS_POPUP | WS_THICKFRAME | WS_CLIPCHILDREN;
  const DWORD exStyle = 0;
  #else
  const DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
  const DWORD exStyle = WS_EX_APPWINDOW;
  #endif
  // DWORD style = 0;

  CWindowInfo info;
  info.maximized = false;
  int x, y, xSize, ySize;
  x = y = xSize = ySize = CW_USEDEFAULT;
  bool windowPosIsRead;
  info.Read(windowPosIsRead, g_PanelsInfoDefined);

  if (windowPosIsRead)
  {
    x = info.rect.left;
    y = info.rect.top;

    xSize = RECT_SIZE_X(info.rect);
    ySize = RECT_SIZE_Y(info.rect);
  }


  if (g_PanelsInfoDefined)
  {
    g_SplitterPos = info.splitterPos;
    if (info.numPanels < 1 || info.numPanels > 2)
      info.numPanels = kNumDefaultPanels;
    if (info.currentPanel >= 2)
      info.currentPanel = 0;
  }
  else
  {
    info.numPanels = kNumDefaultPanels;
    info.currentPanel = 0;
  }

  g_App.NumPanels = info.numPanels;
  g_App.LastFocusedPanel = info.currentPanel;

  #ifndef UNDER_CE
  if (g_FileBoxMode || ReadWorkspaceSetting(L"NativeGlassLayout", 0) == 0)
  {
    g_App.NumPanels = 1;
    if (g_FileBoxMode)
      g_App.LastFocusedPanel = 0;
  }
  #endif

  const HWND owner = NULL;
  if (!wnd.CreateEx(exStyle, windowClass, title, style,
    x, y, xSize, ySize, owner, NULL, g_hInstance, NULL))
    return FALSE;

  #ifndef UNDER_CE
  NPawzipStyle::ApplyFrame(wnd);
  #endif

  /*
  // doesn't work
  {
    const HMODULE hmodule = LoadLibrary("UxTheme.dll");
    if (hmodule)
    {
      {
        const
          Func_AllowDarkModeForWindow f = Z7_GET_PROC_ADDRESS(
          Func_AllowDarkModeForWindow, hmodule,
          MAKEINTRESOURCEA(133));
        if (f)
        {
          BOOL res = f((HWND)wnd, TRUE);
          res = res;
        }
      }
      {
        const
          Func_SetPreferredAppMode f = Z7_GET_PROC_ADDRESS(
          Func_SetPreferredAppMode, hmodule,
          MAKEINTRESOURCEA(135));
        if (f)
        {
          f(ForceDark);
        }
      }
      {
        const
          Func_SetWindowTheme f = Z7_GET_PROC_ADDRESS(
          Func_SetWindowTheme, hmodule,
          "SetWindowTheme");
        if (f)
        {
          // HRESULT hres = f((HWND)wnd, L"DarkMode_Explorer", NULL);
          HRESULT hres = f((HWND)wnd, L"Explorer", NULL);
          hres = hres;
        }
      }
      FreeLibrary(hmodule);
    }
  }
  {
    const HMODULE hmodule = LoadLibrary("Dwmapi.dll");
    if (hmodule)
    {
      const
        Func_DwmSetWindowAttribute f = Z7_GET_PROC_ADDRESS(
        Func_DwmSetWindowAttribute, hmodule,
        "DwmSetWindowAttribute");
      if (f)
      {
        #ifndef Z7_WIN_DWMWA_USE_IMMERSIVE_DARK_MODE
        #define Z7_WIN_DWMWA_USE_IMMERSIVE_DARK_MODE 20
        #endif
        BOOL value = TRUE;
        f((HWND)wnd, Z7_WIN_DWMWA_USE_IMMERSIVE_DARK_MODE, &value, sizeof(value));
      }
      FreeLibrary(hmodule);
    }
  }
  */

  #ifndef UNDER_CE
  if (g_OpenedCompact)
  {
    SetCompactMode(wnd, true);
    g_OpenedCompact = false;
    wnd.Show(nCmdShow == SW_HIDE ? SW_HIDE : SW_SHOWNORMAL);
    return TRUE;
  }
  #endif

  if (nCmdShow == SW_SHOWNORMAL ||
      nCmdShow == SW_SHOW
      #ifndef UNDER_CE
      || nCmdShow == SW_SHOWDEFAULT
      #endif
      )
  {
    if (info.maximized)
      nCmdShow = SW_SHOWMAXIMIZED;
    else
      nCmdShow = SW_SHOWNORMAL;
  }

#ifdef UNDER_CE
  if (nCmdShow == SW_SHOWMAXIMIZED)
    g_Maximized = true;
#endif

  #ifndef UNDER_CE
  WINDOWPLACEMENT placement;
  placement.length = sizeof(placement);
  if (wnd.GetPlacement(&placement))
  {
    if (windowPosIsRead)
      placement.rcNormalPosition = info.rect;
    placement.showCmd = (UINT)nCmdShow;
    wnd.SetPlacement(&placement);
  }
  else
  #endif
    wnd.Show(nCmdShow);

  return TRUE;
}

/*
static void GetCommands(const UString &aCommandLine, UString &aCommands)
{
  UString aProgramName;
  aCommands.Empty();
  bool aQuoteMode = false;
  for (int i = 0; i < aCommandLine.Length(); i++)
  {
    wchar_t aChar = aCommandLine[i];
    if (aChar == L'\"')
      aQuoteMode = !aQuoteMode;
    else if (aChar == L' ' && !aQuoteMode)
    {
      if (!aQuoteMode)
      {
        i++;
        break;
      }
    }
    else
      aProgramName += aChar;
  }
  aCommands = aCommandLine.Ptr(i);
}
*/

#if defined(_WIN32) && !defined(_WIN64) && !defined(UNDER_CE)

extern
bool g_Is_Wow64;
bool g_Is_Wow64;

typedef BOOL (WINAPI *Func_IsWow64Process)(HANDLE, PBOOL);
Z7_DIAGNOSTIC_IGNORE_CAST_FUNCTION

static void Set_Wow64()
{
  g_Is_Wow64 = false;
  const
  Func_IsWow64Process fn = Z7_GET_PROC_ADDRESS(
  Func_IsWow64Process, GetModuleHandleA("kernel32.dll"),
      "IsWow64Process");
  if (fn)
  {
    BOOL isWow;
    if (fn(GetCurrentProcess(), &isWow))
      g_Is_Wow64 = (isWow != FALSE);
  }
}

#endif

#if _MSC_VER > 1400 /* && _MSC_VER <= 1900 */
  // GetVersion was declared deprecated
  #pragma warning(disable : 4996)
#endif
#ifdef __clang__
  #pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif

bool IsLargePageSupported();
bool IsLargePageSupported()
{
  #ifdef _WIN64
  return true;
  #else

  DWORD v = GetVersion();
  // low byte is major version:
  // next byte is minor version:
  v = ((v & 0xff) << 8) | ((v >> 8) & 0xFF);
  return (v > 0x501);
  // if ((Byte)v < 5) return false;
  // if ((Byte)v > 5) return true;
  // return ((Byte)(v >> 8) > 1);
  /* large pages work in 5.1 (XP-32bit) if it's (g_Is_Wow64) mode;
     but here we don't enable them in (XP-32bit). */
  #endif
}

#ifndef UNDER_CE

static void SetMemoryLock()
{
  if (!IsLargePageSupported())
    return;
  // if (ReadLockMemoryAdd())
  NSecurity::AddLockMemoryPrivilege();

  if (ReadLockMemoryEnable())
  if (NSecurity::Get_LargePages_RiskLevel() == 0)
  {
    // note: child processes can inherit that Privilege
    g_LargePagesMode = NSecurity::EnablePrivilege_LockMemory();
  }
}

extern
bool g_SymLink_Supported;
bool g_SymLink_Supported = false;

static void Set_SymLink_Supported()
{
  // g_SymLink_Supported = false;
  const DWORD v = GetVersion();
  // low byte is major version:
  if ((Byte)v < 6)
    return;
  g_SymLink_Supported = true;
  // if (g_SymLink_Supported)
  {
    NSecurity::EnablePrivilege_SymLink();
  }
}

#endif

/*
static const int kNumSwitches = 1;

namespace NKey {
enum Enum
{
  kOpenArachive = 0
};

}

static const CSwitchForm kSwitchForms[kNumSwitches] =
  {
    { L"SOA", NSwitchType::kSimple, false },
  };
*/

// int APIENTRY WinMain2(HINSTANCE hInstance, HINSTANCE /* hPrevInstance */, LPSTR /* lpCmdLine */, int /* nCmdShow */);

static void ErrorMessage(const wchar_t *s)
{
  MessageBoxW(NULL, s, Z7_UI_PRODUCT_NAME_W, MB_ICONERROR);
}

static void ErrorMessage(const char *s)
{
  ErrorMessage(GetUnicodeString(s));
}


#if defined(_UNICODE) && !defined(_WIN64) && !defined(UNDER_CE)
#define NT_CHECK_FAIL_ACTION ErrorMessage("Unsupported Windows version"); return 1;
#endif

static int WINAPI WinMain2(int nCmdShow)
{
  g_RAM_Size_Defined = NSystem::GetRamSize(g_RAM_Size);

  #ifdef _WIN32

  /*
  #ifndef _WIN64
  #ifndef UNDER_CE
  {
    HMODULE hMod = GetModuleHandle("Kernel32.dll");
    if (hMod)
    {
      typedef BOOL (WINAPI *PSETDEP)(DWORD);
      #define MY_PROCESS_DEP_ENABLE 1
      PSETDEP procSet = (PSETDEP)GetProcAddress(hMod,"SetProcessDEPPolicy");
      if (procSet)
        procSet(MY_PROCESS_DEP_ENABLE);

      typedef BOOL (WINAPI *HSI)(HANDLE, HEAP_INFORMATION_CLASS ,PVOID, SIZE_T);
      HSI hsi = (HSI)GetProcAddress(hMod, "HeapSetInformation");
      #define MY_HeapEnableTerminationOnCorruption ((HEAP_INFORMATION_CLASS)1)
      if (hsi)
        hsi(NULL, MY_HeapEnableTerminationOnCorruption, NULL, 0);
    }
  }
  #endif
  #endif
  */

  NT_CHECK
  #ifdef Z7_LARGE_PAGES
  z7_LargePage_Set(0, 0, 0);
  #endif

  #endif

  #ifdef Z7_LANG
  LoadLangOneTime();
  #endif

  InitCommonControls();

#ifdef Z7_USE_DYN_ComCtl32Version
  g_ComCtl32Version = ::GetDllVersion(TEXT("comctl32.dll"));
  g_LVN_ITEMACTIVATE_Support = (g_ComCtl32Version >= MAKELONG(71, 4));
#endif

  #if defined(_WIN32) && !defined(_WIN64) && !defined(UNDER_CE)
  Set_Wow64();
  #endif


  g_IsSmallScreen = !NWindows::NControl::IsDialogSizeOK(200, 200);

  // OleInitialize is required for drag and drop.
  #ifndef UNDER_CE
  OleInitialize(NULL);
  #endif
  // Maybe needs CoInitializeEx also ?
  // NCOM::CComInitializer comInitializer;

  UString commandsString;
  // MessageBoxW(NULL, GetCommandLineW(), L"", 0);

  #ifdef UNDER_CE
  commandsString = GetCommandLineW();
  #else
  UString programString;
  SplitStringToTwoStrings(GetCommandLineW(), programString, commandsString);
  #endif

  commandsString.Trim();
  UString paramString, tailString;
  SplitStringToTwoStrings(commandsString, paramString, tailString);
  paramString.Trim();
  tailString.Trim();
  if (tailString.IsPrefixedBy("-t"))
    g_ArcFormat = tailString.Ptr(2);

  /*
  UStringVector switches;
  for (;;)
  {
    if (tailString.IsEmpty())
      break;
    UString s1, s2;
    SplitStringToTwoStrings(tailString, s1, s2);
    if (s2.IsEmpty())
    {
      tailString.Trim();
      switches.Add(tailString);
      break;
    }
    s1.Trim();
    switches.Add(s1);
    tailString = s2;
  }

  FOR_VECTOR(i, switches)
  {
    const UString &sw = switches[i];
    if (sw.IsPrefixedBy(L"-t"))
      g_ArcFormat = sw.Ptr(2);
    //
    else if (sw.IsPrefixedBy(L"-stp"))
    {
      const wchar_t *end;
      UInt32 val = ConvertStringToUInt32(sw.Ptr(4), &end);
      if (*end != 0)
        throw 111;
      g_TypeParseLevel = val;
    }
    else
    //
      throw 112;
  }
  */

  if (!paramString.IsEmpty())
  {
    g_MainPath = paramString;
    // return WinMain2(hInstance, hPrevInstance, lpCmdLine, nCmdShow);

    // MessageBoxW(NULL, paramString, L"", 0);
  }
  /*
  UStringVector commandStrings;
  NCommandLineParser::SplitCommandLine(GetCommandLineW(), commandStrings);
  NCommandLineParser::CParser parser(kNumSwitches);
  try
  {
    parser.ParseStrings(kSwitchForms, commandStrings);
    const UStringVector &nonSwitchStrings = parser.NonSwitchStrings;
    if (nonSwitchStrings.Size() > 1)
    {
      g_MainPath = nonSwitchStrings[1];
      // g_OpenArchive = parser[NKey::kOpenArachive].ThereIs;
      CFileInfoW fileInfo;
      if (FindFile(g_MainPath, fileInfo))
      {
        if (!fileInfo.IsDir())
          g_OpenArchive = true;
      }
    }
  }
  catch(...) { }
  */


  #if defined(_WIN32) && !defined(UNDER_CE)
  SetMemoryLock();
  Set_SymLink_Supported();
  #endif

  g_App.ReloadLangItems();

  #ifndef UNDER_CE
  const DWORD compactMode = ReadWorkspaceSetting(L"CompactExtractMode", kCompactExtractSmart);
  if (compactMode <= kCompactExtractChoose)
    g_CompactExtractMode = (ECompactExtractMode)compactMode;
  if (g_MainPath.IsEqualTo("--file-box"))
  {
    g_FileBoxMode = true;
    g_OpenedCompact = true;
    g_MainPath.Empty();
    ReloadFileBoxReferences();
  }
  const unsigned openAction = GetPawzipOpenAction();
  if (!g_FileBoxMode && !g_MainPath.IsEmpty() && NFile::NFind::DoesFileExist_FollowLink(us2fs(g_MainPath)))
  {
    g_OpenedCompact = openAction == IDM_OPEN_COMPACT;
    if (openAction == IDM_OPEN_EXTRACT)
    {
      FString absolutePath;
      if (NFile::NName::GetFullPath(us2fs(g_MainPath), absolutePath))
      {
        ExtractArchiveHere(fs2us(absolutePath), false);
        ::OleUninitialize();
        return 0;
      }
    }
  }
  #endif

  MSG msg;
  if (!InitInstance (nCmdShow))
    return FALSE;

  // we will load Global_Codecs at first use instead.
  /*
  OutputDebugStringW(L"Before LoadGlobalCodecs");
  LoadGlobalCodecs();
  OutputDebugStringW(L"After LoadGlobalCodecs");
  */

  #ifndef _UNICODE
  if (g_IsNT)
  {
    HACCEL hAccels = LoadAcceleratorsW(g_hInstance, MAKEINTRESOURCEW(IDR_ACCELERATOR1));
    while (GetMessageW(&msg, NULL, 0, 0))
    {
      #ifndef UNDER_CE
      if (HandleCrateSearch(g_HWND, msg) || (!g_CompactMode && TranslatePawzipMenuBar(g_HWND, msg)))
        continue;
      #endif
      if (
          #ifndef UNDER_CE
          g_FileBoxMode ||
          #endif
          TranslateAcceleratorW(g_HWND, hAccels, &msg) == 0)
      {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
    }
  }
  else
  #endif
  {
    HACCEL hAccels = LoadAccelerators(g_hInstance, MAKEINTRESOURCE(IDR_ACCELERATOR1));
    while (GetMessage(&msg, NULL, 0, 0))
    {
      #ifndef UNDER_CE
      if (HandleCrateSearch(g_HWND, msg) || (!g_CompactMode && TranslatePawzipMenuBar(g_HWND, msg)))
        continue;
      #endif
      if (
          #ifndef UNDER_CE
          g_FileBoxMode ||
          #endif
          TranslateAccelerator(g_HWND, hAccels, &msg) == 0)
      {
        // if (g_Hwnd != NULL || !IsDialogMessage(g_Hwnd, &msg))
        // if (!IsDialogMessage(g_Hwnd, &msg))
        TranslateMessage(&msg);
        DispatchMessage(&msg);
      }
    }
  }

  // Destructor of g_CodecsReleaser can release DLLs.
  // But we suppose that it's better to release DLLs here (before destructor).
  FreeGlobalCodecs();

  g_HWND = NULL;
  #ifndef UNDER_CE
  OleUninitialize();
  #endif
  return (int)msg.wParam;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE /* hPrevInstance */,
    #ifdef UNDER_CE
    LPWSTR
    #else
    LPSTR
    #endif
    /* lpCmdLine */, int nCmdShow)
{
  g_hInstance = hInstance;
  #if defined(PAWZIP_GUI) && !defined(UNDER_CE)
  const NPawzipStyle::CDialogCaptionScope captionScope;
  #endif

  try
  {
    try
    {
      #ifdef _WIN32
      My_SetDefaultDllDirectories();
      #endif
      #ifndef UNDER_CE
      UString program, arguments;
      SplitStringToTwoStrings(::GetCommandLineW(), program, arguments);
      UString command, parameters;
      SplitStringToTwoStrings(arguments, command, parameters);
      if (command.IsEqualTo("--render-preview-pdf"))
      {
        parameters.Trim();
        return RunQuickPdfPreviewWorker(parameters);
      }
      #endif
      return WinMain2(nCmdShow);
    }
    catch (...)
    {
      g_ExitEventLauncher.Exit(true);
      throw;
    }
  }
  catch(const CNewException &)
  {
    ErrorMessage(LangString(IDS_MEM_ERROR));
    return 1;
  }
  catch(const UString &s)
  {
    ErrorMessage(s);
    return 1;
  }
  catch(const AString &s)
  {
    ErrorMessage(s.Ptr());
    return 1;
  }
  catch(const wchar_t *s)
  {
    ErrorMessage(s);
    return 1;
  }
  catch(const char *s)
  {
    ErrorMessage(s);
    return 1;
  }
  catch(int v)
  {
    AString e ("Error: ");
    e.Add_UInt32((unsigned)v);
    ErrorMessage(e);
    return 1;
  }
  catch(...)
  {
    ErrorMessage("Unknown error");
    return 1;
  }
}

static void SaveWindowInfo(HWND aWnd)
{
  CWindowInfo info;

  #ifdef UNDER_CE

  if (!::GetWindowRect(aWnd, &info.rect))
    return;
  info.maximized = g_Maximized;

  #else

  WINDOWPLACEMENT placement;
  placement.length = sizeof(placement);
  if (!::GetWindowPlacement(aWnd, &placement))
    return;
  info.rect = g_CompactMode ? g_WorkspaceRect : placement.rcNormalPosition;
  info.maximized = g_CompactMode ? g_WorkspaceMaximized : BOOLToBool(::IsZoomed(aWnd));

  #endif

  info.numPanels = g_App.NumPanels;
  info.currentPanel = g_App.LastFocusedPanel;
  info.splitterPos = (unsigned)g_Splitter.GetPos();

  info.Save();
  #ifndef UNDER_CE
  WriteWorkspaceSetting(L"NativeGlassLayout", 1);
  #endif
}

static void ExecuteCommand(UINT commandID)
{
  CPanel::CDisableTimerProcessing disableTimerProcessing1(g_App.Panels[0]);
  CPanel::CDisableTimerProcessing disableTimerProcessing2(g_App.Panels[1]);

  switch (commandID)
  {
    case kMenuCmdID_Toolbar_Add: g_App.AddToArchive(); break;
    case kMenuCmdID_Toolbar_Extract: g_App.ExtractArchives(); break;
    case kMenuCmdID_Toolbar_Test: g_App.TestArchives(); break;
  }
}

#ifndef UNDER_CE
static bool FindPanelItem(CPanel &panel, const wchar_t *query)
{
  const HWND list = panel._listView;
  const int count = panel._listView.GetItemCount();
  int item = panel._listView.GetFocusedItem();
  const int queryLength = ::lstrlenW(query);
  for (int offset = 0; offset < count; ++offset)
  {
    item = (item + 1) % count;
    const unsigned index = panel.GetRealItemIndex(item);
    if (index == kParentIndex)
      continue;
    const UString path = panel.GetItemRelPath2(index);
    for (int start = 0; start <= (int)path.Len() - queryLength; ++start)
      if (::CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE,
          path.Ptr((unsigned)start), queryLength, query, queryLength) == CSTR_EQUAL)
      {
        panel.KillSelection();
        ListView_SetItemState(list, item, LVIS_FOCUSED | LVIS_SELECTED, LVIS_FOCUSED | LVIS_SELECTED);
        ListView_EnsureVisible(list, item, FALSE);
        ::SetFocus(list);
        return true;
      }
  }
  return false;
}

static void FocusWorkspaceSearch(HWND window)
{
  const HWND search = ::GetDlgItem(window, IDC_CRATE_SEARCH);
  if (!search)
    return;
  if ((::GetWindowLongPtr(search, GWL_STYLE) & WS_VISIBLE) == 0)
  {
    g_WorkspaceSearchOpen = true;
    g_App.MoveSubWindows();
  }
  ::SetFocus(search);
  ::SendMessage(search, EM_SETSEL, 0, -1);
}

static bool FindInArchive(CPanel &panel, const wchar_t *query)
{
  if (!panel.IsArcFolder() || !panel._folder)
    return false;
  const UString path = panel._currentFolderPrefix;
  const UString innerPath = GetFolderPath(panel._folder);
  const bool wasFlat = panel.GetFlatMode();
  if (!innerPath.IsEmpty())
  {
    if (innerPath.Len() >= path.Len())
      return false;
    const UString archiveRoot = path.Left(path.Len() - innerPath.Len());
    if (panel.BindToPathAndRefresh(archiveRoot) != S_OK)
      return false;
  }
  else if (wasFlat)
    return false;
  if (!panel.GetFlatMode())
    panel.ChangeFlatMode();
  if (FindPanelItem(panel, query))
    return true;
  if (panel.GetFlatMode() != wasFlat)
    panel.ChangeFlatMode();
  if (!innerPath.IsEmpty())
    panel.BindToPathAndRefresh(path);
  return false;
}

static void RunWorkspaceSearch(HWND window)
{
  wchar_t query[256];
  const HWND search = ::GetDlgItem(window, IDC_CRATE_SEARCH);
  if (!search || !::GetWindowTextW(search, query, Z7_ARRAY_SIZE(query)))
    return;
  CPanel &panel = g_App.GetFocusedPanel();
  if (!FindPanelItem(panel, query) && !FindInArchive(panel, query))
  {
    ::MessageBeep(MB_OK);
    ::SetFocus(search);
  }
}

#include "NativeWorkspace.h"

static bool HandleCrateSearch(HWND window, const MSG &message)
{
  if (g_App.HandleQuickPreviewInput(message))
    return true;
  if (message.message == WM_MOUSEWHEEL && (LOWORD(message.wParam) & MK_CONTROL)
      && g_CompactMode && !g_FileBoxMode && ::GetAncestor(message.hwnd, GA_ROOT) == window)
  {
    for (unsigned i = 0; i < Z7_ARRAY_SIZE(g_App.Panels); ++i)
    {
      CPanel &panel = g_App.Panels[i];
      const HWND list = panel._listView;
      RECT bounds;
      const POINT cursor = {(short)LOWORD(message.lParam), (short)HIWORD(message.lParam)};
      if (list && ::IsWindowVisible(list) && ::GetWindowRect(list, &bounds) && ::PtInRect(&bounds, cursor))
      {
        panel.ZoomCompactWithWheel((short)HIWORD(message.wParam));
        return true;
      }
    }
  }
  if (message.message != WM_KEYDOWN)
    return false;
  const bool control = ::GetKeyState(VK_CONTROL) < 0;
  if (!g_CompactMode)
  {
    const HWND address = ::GetDlgItem(window, IDC_WORKSPACE_ADDRESS);
    if (message.hwnd == address && message.wParam == VK_RETURN)
    {
      UString path;
      NWindows::CWindow(address).GetText(path);
      CPanel &panel = g_App.GetFocusedPanel();
      panel.BindToPathAndRefresh(path);
      panel.SetFocusToList();
      return true;
    }
    const unsigned command = control && message.wParam == 'O' ? IDC_WORKSPACE_OPEN
        : control && message.wParam == 'N' ? IDC_WORKSPACE_NEW
        : control && message.wParam == 'W' ? kWorkspaceCloseTab
        : 0;
    if (command)
      return HandleNativeWorkspaceCommand(window, command, NULL);
  }
  if (g_CompactMode && message.wParam == VK_TAB && !control)
  {
    const HWND controls[] = {g_App.GetFocusedPanel()._listView, ::GetDlgItem(window, IDM_OPEN_PARENT_FOLDER),
        ::GetDlgItem(window, IDC_COMPACT_THUMBNAILS), ::GetDlgItem(window, IDC_COMPACT_SMALL_ICONS),
        ::GetDlgItem(window, IDC_COMPACT_LIST), ::GetDlgItem(window, IDC_COMPACT_DETAILS),
        ::GetDlgItem(window, IDM_EXTRACT_ALL), ::GetDlgItem(window, IDC_COMPACT_EXTRACT_MENU),
        ::GetDlgItem(window, IDM_COMPACT_MODE), ::GetDlgItem(window, IDM_WINDOW_PIN),
        ::GetDlgItem(window, IDM_FILE_BOX_ADD), ::GetDlgItem(window, IDM_FILE_BOX_LIST),
        ::GetDlgItem(window, IDM_FILE_BOX_DELETE), ::GetDlgItem(window, IDC_FILE_BOX_FILES)};
    for (unsigned i = 0; i < Z7_ARRAY_SIZE(controls); ++i)
      if (message.hwnd == controls[i])
      {
        const unsigned step = ::GetKeyState(VK_SHIFT) < 0 ? Z7_ARRAY_SIZE(controls) - 1 : 1;
        for (unsigned j = step; j % Z7_ARRAY_SIZE(controls) != 0; j += step)
        {
          const HWND next = controls[(i + j) % Z7_ARRAY_SIZE(controls)];
          if (next && (::GetWindowLongPtr(next, GWL_STYLE) & WS_VISIBLE) && ::IsWindowEnabled(next))
          {
            ::SetFocus(next);
            break;
          }
        }
        return true;
      }
  }
  if (g_FileBoxMode && g_FileBoxExpanded && message.wParam == VK_ESCAPE)
  {
    ToggleFileBoxList(window);
    return true;
  }
  if (g_CompactMode && message.wParam == VK_ESCAPE)
  {
    ::PostMessage(window, WM_CLOSE, 0, 0);
    return true;
  }
  if (g_FileBoxMode)
  {
    const HWND list = ::GetDlgItem(window, IDC_FILE_BOX_FILES);
    if (message.hwnd != list)
      return false;
    if (message.wParam == VK_DELETE)
    {
      if ((message.lParam & (1L << 30)) == 0)
        RemoveFileBoxSelection(window);
      return true;
    }
    if (control && message.wParam == 'A')
    {
      ListView_SetItemState(list, -1, LVIS_SELECTED, LVIS_SELECTED);
      return true;
    }
    if (!control && message.wParam == VK_SPACE && ::GetKeyState(VK_SHIFT) >= 0 && ::GetKeyState(VK_MENU) >= 0)
    {
      const int row = ListView_GetNextItem(list, -1, LVNI_SELECTED);
      const int index = row < 0 ? -1 : FileBoxListIndex(list, row);
      if (index >= 0 && (unsigned)index < g_FileBoxReferences.Size() && (message.lParam & (1L << 30)) == 0)
        return g_App.ToggleFileBoxQuickPreview(g_FileBoxReferences[index], list);
    }
    return false;
  }
  if (g_CompactMode && !control && ::GetKeyState(VK_SHIFT) >= 0
      && ::GetKeyState(VK_MENU) >= 0 && message.wParam == VK_RETURN
      && message.hwnd == (HWND)g_App.GetFocusedPanel()._listView
      && g_App.GetFocusedPanel().IsArcFolder())
  {
    ::SendMessage(window, WM_COMMAND, IDM_EXTRACT_ALL, 0);
    return true;
  }
  const bool plain = ::GetKeyState(VK_SHIFT) >= 0 && ::GetKeyState(VK_MENU) >= 0;
  CPanel &focusedPanel = g_App.GetFocusedPanel();
  const bool inFileList = message.hwnd == (HWND)focusedPanel._listView;
  if (g_CompactMode && control && (inFileList || (message.hwnd && ::GetParent(message.hwnd) == window))
      && ::GetKeyState(VK_MENU) >= 0
      && ZoomCompactFileList(window, message.wParam))
    return true;
  if (!control && plain && message.wParam == VK_SPACE)
  {
    if (inFileList)
    {
      if ((message.lParam & (1L << 30)) != 0 || g_App.ToggleQuickPreview(focusedPanel, message.hwnd))
        return true;
    }

  }
  if (control && inFileList && ::GetKeyState(VK_SHIFT) < 0 && ::GetKeyState(VK_MENU) >= 0
      && message.wParam == 'D')
  {
    ::PostMessage(window, WM_COMMAND, IDM_DIRECT_ACTION, 0);
    return true;
  }
  if (control && plain)
  {
    int command = 0;
    switch (message.wParam)
    {
      case 'F':
        if (!g_CompactMode)
          command = IDM_ARCHIVE_FIND;
        break;
      case 'N': command = kMenuCmdID_Toolbar_Add; break;
      case 'E': command = kMenuCmdID_Toolbar_Extract; break;
      case 'T': command = kMenuCmdID_Toolbar_Test; break;
      case 'S':
        if (g_App.GetFocusedPanel().ArchiveEdit)
          command = IDM_SAVE_ARCHIVE_EDIT;
        break;
      case 'Z':
        if (message.hwnd == (HWND)g_App.GetFocusedPanel()._listView
            && g_App.GetFocusedPanel().IsArcFolder())
          command = IDM_UNDO_ARCHIVE_EDIT;
        break;
    }
    if (command)
    {
      ::SendMessage(window, WM_COMMAND, command, 0);
      return true;
    }
  }
  const HWND search = ::GetDlgItem(window, IDC_CRATE_SEARCH);
  if (!search || !::IsWindowVisible(search))
    return false;
  if (message.wParam == VK_F3 && plain && !control &&
      message.hwnd == (HWND)g_App.GetFocusedPanel()._listView && g_App.GetFocusedPanel().IsArcFolder())
  {
    if (::GetWindowTextLengthW(search))
    {
      RunWorkspaceSearch(window);
      return true;
    }
  }
  if (message.hwnd != search)
    return false;
  if (message.wParam == VK_ESCAPE)
  {
    ::SetWindowTextW(search, L"");
    if (g_WorkspaceSearchOpen)
    {
      g_WorkspaceSearchOpen = false;
      g_App.MoveSubWindows();
    }
    g_App.SetFocusToLastItem();
    return true;
  }
  if (message.wParam != VK_RETURN)
    return false;
  RunWorkspaceSearch(window);
  return true;
}

static void PaintFileBoxOverview(HWND window, HDC dc, const RECT &client, bool highContrast)
{
  using namespace NPawzipStyle;
  const COLORREF ink = highContrast ? ::GetSysColor(COLOR_WINDOWTEXT) : Ink();
  const COLORREF paper = highContrast ? ::GetSysColor(COLOR_WINDOW) : Raised();
  const int margin = Scale(kFileBoxMargin);
  const int overviewBottom = FileBoxOverviewBottom(client.bottom);
  const RECT surface = {margin, MenuHeight() + Scale(10),
      client.right - margin, overviewBottom - Scale(kFileBoxActionHeight + 10) - margin};
  if (RECT_SIZE_X(surface) < Scale(60) || RECT_SIZE_Y(surface) < Scale(60))
    return;

  if (highContrast)
    RoundedMaterial(dc, surface, Scale(24), paper, paper, ink);
  else
    DrawAtmosphere(window, dc, surface, kAtmosphereElevated, Scale(32), true);
  if (g_FileBoxExpanded)
  {
    const RECT listSurface = {surface.left, overviewBottom + Scale(3), surface.right,
        client.bottom - margin};
    if (highContrast)
      RoundedMaterial(dc, listSurface, Scale(20), paper, paper, ink);
    else
      DrawAtmosphere(window, dc, listSurface, kAtmosphereGlass, Scale(24));
  }

  const int x = (surface.left + surface.right) / 2;
  const int y = (surface.top + surface.bottom) / 2;
  if (g_FileBoxReferences.IsEmpty())
  {
    const int iconSize = Scale(36);
    const int iconTop = y - (iconSize + Scale(23)) / 2;
    if (!highContrast)
    {
      const RECT halo = {x - Scale(27), iconTop - Scale(9), x + Scale(27), iconTop + iconSize + Scale(9)};
      DrawAtmosphere(window, dc, halo, kAtmosphereElevated, Scale(54));
    }
    DrawPawzipToolbarGlyph(dc, kGlyphPlus, x - iconSize / 2, iconTop, iconSize, ink);
    RECT text = {surface.left + Scale(9), iconTop + iconSize + Scale(9),
        surface.right - Scale(9), iconTop + iconSize + Scale(24)};
    const int saved = ::SaveDC(dc);
    if (saved)
    {
      ::SelectObject(dc, StyleFonts().Body);
      ::SetBkMode(dc, TRANSPARENT);
      ::SetTextColor(dc, ink);
      ::DrawTextW(dc, FeatureText(L"Drop files here or click Add", L"拖入文件，或点击添加"), -1, &text,
          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
      ::RestoreDC(dc, saved);
    }
    return;
  }

  const int shown = (int)MyMin(g_FileBoxReferences.Size(), (unsigned)CApp::kFileBoxStackLimit);
  const int height = MyMin(Scale(126), (int)RECT_SIZE_Y(surface) - Scale(25));
  const int width = MyMin(Scale(152), height * 4 / 3);
  const int step = shown > 1 ? MyMin(Scale(49),
      ((int)RECT_SIZE_X(surface) - width - Scale(34)) / (shown - 1)) : 0;
  const int left = x - (width + (shown - 1) * step) / 2;
  const HIMAGELIST icons = Shell_Get_SysImageList_smallIcons(false);
  for (int slot = shown - 1; slot >= 0; --slot)
  {
    const int cardX = left + slot * step;
    const int cardY = y - height / 2 + Scale(5 - slot * 5);
    RECT card = {cardX, cardY, cardX + width, cardY + height};
    if (highContrast)
      RoundedMaterial(dc, card, Scale(20), paper, paper, ink);
    else
      DrawAtmosphere(window, dc, card, slot == 0 ? kAtmosphereElevated : kAtmosphereGlass, Scale(24));
    ::InflateRect(&card, -Scale(7), -Scale(7));
    if (g_App.DrawFileBoxPreview(dc, card, slot))
      continue;

    const int iconIndex = FileBoxIconIndex((unsigned)slot, FileBoxName(g_FileBoxReferences[(unsigned)slot]));
    const int size = MyMin(Scale(42), slot == 0 ? height - Scale(18) : MyMax(Scale(16), step - Scale(4)));
    const int iconX = slot == 0 ? cardX + width / 2 : cardX + width - step / 2;
    const int iconY = cardY + height / 2;
    const HICON icon = icons && iconIndex >= 0 ? ImageList_GetIcon(icons, iconIndex, ILD_TRANSPARENT) : NULL;
    if (icon)
    {
      ::DrawIconEx(dc, iconX - size / 2, iconY - size / 2, icon, size, size, 0, NULL, DI_NORMAL);
      ::DestroyIcon(icon);
    }
    else
      DrawPawzipToolbarGlyph(dc, kGlyphDocument, iconX - size / 2, iconY - size / 2, size, ink);
  }
  if (g_FileBoxReferences.Size() > (UInt32)shown)
  {
    UString more(L"+");
    more.Add_UInt32(g_FileBoxReferences.Size() - shown);
    const int saved = ::SaveDC(dc);
    if (saved)
    {
      ::SelectObject(dc, StyleFonts().Body);
      ::SetBkMode(dc, TRANSPARENT);
      ::SetTextColor(dc, highContrast ? ink : OnAccent());
      const int right = surface.right - Scale(9);
      RECT badge = {right - Scale(47), surface.bottom - Scale(33), right, surface.bottom - Scale(14)};
      const COLORREF face = highContrast ? paper : Accent();
      RoundedMaterial(dc, badge, Scale(8), face, face, highContrast ? ink : CLR_INVALID);
      ::DrawTextW(dc, more, -1, &badge, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
      ::RestoreDC(dc, saved);
    }
  }
}

static void PaintWorkspaceSplitter(HDC dc, const RECT &bounds, bool highContrast)
{
  using namespace NPawzipStyle;
  if (::IsRectEmpty(&bounds))
    return;
  const bool active = g_SplitterHot || g_SplitterDragging;
  const COLORREF railColor = highContrast ? ::GetSysColor(active ? COLOR_HIGHLIGHT : COLOR_BTNTEXT)
      : active ? AccentInk() : Blend(Line(), MutedInk(), 40);
  const COLORREF background = highContrast ? ::GetSysColor(COLOR_BTNFACE)
      : active ? Blend(Workspace(), Accent(), 8) : Workspace();
  Fill(dc, bounds, background);

  const int x = bounds.left + (bounds.right - bounds.left) / 2;
  const int y = bounds.top + (bounds.bottom - bounds.top) / 2;
  const int endInset = Scale(3);
  const RECT rail = {x, bounds.top + endInset, x + 1, bounds.bottom - endInset};
  Fill(dc, rail, railColor);
  if (bounds.bottom - bounds.top < Scale(44))
    return;

  const int gap = Scale(11);
  const RECT erased = {x, y - gap, x + 1, y + gap + 1};
  Fill(dc, erased, background);
  const int pitch = Scale(6);
  const int extent = MyMax(1, Scale(1));
  const int radius = extent * 4 + 2;
  // Sample on either side of pixel centers to keep each grip dot symmetric at fractional DPI.
  for (int dot = -1; dot <= 1; ++dot)
  {
    const int center = y + dot * pitch;
    for (int py = -extent; py <= extent; ++py)
      for (int px = -extent; px <= extent; ++px)
      {
        int covered = 0;
        for (int sy = -3; sy <= 3; sy += 2)
          for (int sx = -3; sx <= 3; sx += 2)
          {
            const int sampleX = px * 8 + sx;
            const int sampleY = py * 8 + sy;
            if (sampleX * sampleX + sampleY * sampleY <= radius * radius)
              ++covered;
          }
        if (covered)
        {
          const RECT pixel = {x + px, center + py, x + px + 1, center + py + 1};
          Fill(dc, pixel, Blend(background, railColor, covered * 100 / 16));
        }
      }
  }
}

static void PaintTitleIcon(HDC dc, int x, int y, int size)
{
  const HICON icon = (HICON)::LoadImage(g_hInstance, MAKEINTRESOURCE(IDI_ICON),
      IMAGE_ICON, size, size, LR_SHARED);
  if (icon)
    ::DrawIconEx(dc, x, y, icon, size, size, 0, NULL, DI_NORMAL);
}

static void PaintCrateFrame(HWND window, HDC dc)
{
  using namespace NPawzipStyle;
  RECT client;
  ::GetClientRect(window, &client);
  const bool highContrast = IsHighContrast();
  const COLORREF systemFace = ::GetSysColor(COLOR_BTNFACE);
  Fill(dc, client, highContrast ? systemFace : Workspace());
  if (g_CompactMode)
  {
    const int height = MenuHeight();
    const RECT bar = {0, 0, client.right, height + (g_FileBoxMode ? 0 : CommandHeight())};
    if (highContrast)
      Fill(dc, bar, systemFace);
    else
      DrawAtmosphere(window, dc, g_FileBoxMode ? client : bar, kAtmosphereCanvas);
    const RECT divider = {0, height - 1, client.right, height};
    Fill(dc, divider, highContrast ? ::GetSysColor(COLOR_BTNTEXT) : Line());
    if (g_FileBoxMode)
      PaintFileBoxOverview(window, dc, client, highContrast);
    else
    {
      const int toolbarY = height + (CommandHeight() - Scale(kCompactButtonSide)) / 2;
      const int viewX = Scale(14) + Scale(kCompactButtonSide) + Scale(11);
      const RECT views = {viewX, toolbarY, viewX + 4 * Scale(kCompactButtonSide),
          toolbarY + Scale(kCompactButtonSide)};
      if (!highContrast)
        DrawAtmosphere(window, dc, views, kAtmosphereGlass, Scale(24));
      const RECT rule = {Scale(14), bar.bottom - 1, client.right - Scale(14), bar.bottom};
      Fill(dc, rule, highContrast ? ::GetSysColor(COLOR_BTNTEXT) : Line());
    }
    const int resizeBorder = CompactResizeBorder(window);
    if (resizeBorder)
    {
      const int saved = ::SaveDC(dc);
      if (saved)
      {
        ::SelectObject(dc, ::GetStockObject(DC_PEN));
        ::SetDCPenColor(dc, highContrast ? ::GetSysColor(COLOR_BTNTEXT) : MutedInk());
        const int gap = Scale(3);
        for (int i = 1; i <= 3; ++i)
        {
          ::MoveToEx(dc, client.right - gap - i * gap, client.bottom - gap, NULL);
          ::LineTo(dc, client.right - gap, client.bottom - gap - i * gap);
        }
        ::RestoreDC(dc, saved);
      }
    }
    const int size = Scale(19);
    PaintTitleIcon(dc, Scale(12), (height - size) / 2, size);

    UString name;
    NWindows::CWindow(window).GetText(name);
    const int titleInset = (g_FileBoxMode ? 2 : 4) * CaptionButtonWidth() + CaptionRightInset() + Scale(5);
    RECT title = {titleInset, 0, client.right - titleInset, height};
    const int saved = ::SaveDC(dc);
    if (saved)
    {
      ::SetBkMode(dc, TRANSPARENT);
      ::SetTextColor(dc, highContrast ? ::GetSysColor(COLOR_BTNTEXT) : Ink());
      ::SelectObject(dc, StyleFonts().Body);
      ::DrawTextW(dc, name, -1, &title, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
      ::RestoreDC(dc, saved);
    }
    return;
  }
  PaintWorkspaceSplitter(dc, g_WorkspaceSplitterBounds, highContrast);
  if (!::IsRectEmpty(&g_WorkspaceSelectionBounds))
  {
    const RECT &strip = g_WorkspaceSelectionBounds;
    if (!highContrast)
      DrawAtmosphere(window, dc, strip, kAtmosphereCommand);
    const RECT rule = {strip.left, strip.top, strip.right, strip.top + 1};
    Fill(dc, rule, highContrast ? ::GetSysColor(COLOR_BTNTEXT) : Line());
    RECT label = g_WorkspaceSelectionBounds;
    label.left += Scale(12);
    label.right = g_WorkspaceSelectionLabelRight;
    UString text = NumberToString(g_WorkspaceSelectionCount);
    text += FeatureText(L" selected (", L" 项已选定（");
    text += FormatWorkspaceBytes(g_WorkspaceSelectionSize);
    text += FeatureText(L")", L"）");
    const int saved = ::SaveDC(dc);
    ::SelectObject(dc, StyleFonts().Body);
    ::SetBkMode(dc, TRANSPARENT);
    ::SetTextColor(dc, highContrast ? ::GetSysColor(COLOR_BTNTEXT) : Ink());
    ::DrawTextW(dc, text, -1, &label, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    ::RestoreDC(dc, saved);
  }
  const COLORREF line = highContrast ? ::GetSysColor(COLOR_BTNTEXT) : Line();
  const int edges[] = {0, WorkspaceTitleHeight(), WorkspaceCommandTop(), WorkspaceNavigationTop(), WorkspaceHeaderHeight()};
  const EAtmosphericLayer layers[] = {kAtmosphereTitle, kAtmosphereMenu, kAtmosphereCommand, kAtmosphereGlass};
  for (unsigned row = 0; row < Z7_ARRAY_SIZE(layers); ++row)
  {
    const RECT band = {0, edges[row], client.right, edges[row + 1]};
    if (!highContrast)
      DrawAtmosphere(window, dc, band, layers[row]);
    const RECT rule = {0, band.bottom - 1, client.right, band.bottom};
    Fill(dc, rule, line);
  }
  if (!highContrast)
  {
    RECT primary;
    if (::GetWindowRect(::GetDlgItem(window, IDC_WORKSPACE_SMART), &primary))
    {
      ::MapWindowPoints(NULL, window, (POINT *)&primary, 2);
      const int clip = ::SaveDC(dc);
      if (clip)
      {
        ::IntersectClipRect(dc, 0, edges[2], client.right, edges[3] - 1);
        AtmosphericCanvas().DrawCommandShadow(window, dc, primary);
        ::RestoreDC(dc, clip);
      }
    }
  }
  const int center = WorkspaceTitleHeight() / 2;
  const int size = Scale(20);
  PaintTitleIcon(dc, Scale(13), center - size / 2, size);
  const int saved = ::SaveDC(dc);
  if (saved)
  {
    ::SelectObject(dc, StyleFonts().Body);
    ::SetTextColor(dc, highContrast ? ::GetSysColor(COLOR_BTNTEXT) : Ink());
    ::SetBkMode(dc, TRANSPARENT);
    if (!::IsRectEmpty(&g_WorkspaceAddressBounds))
    {
      if (highContrast)
        Fill(dc, g_WorkspaceAddressBounds, ::GetSysColor(COLOR_WINDOW));
      else
        DrawAtmosphere(window, dc, g_WorkspaceAddressBounds,
            ::GetFocus() == ::GetDlgItem(window, IDC_WORKSPACE_ADDRESS) ? kAtmosphereInputFocus : kAtmosphereInput,
            Scale(12));
      DrawPawzipToolbarGlyph(dc, kGlyphDocument, g_WorkspaceAddressBounds.left + Scale(10),
          g_WorkspaceAddressBounds.top + Scale(8), Scale(16), highContrast ? ::GetSysColor(COLOR_WINDOWTEXT) : MutedInk());
    }
    if (!::IsRectEmpty(&g_WorkspaceFooter))
    {
      if (!highContrast)
        DrawAtmosphere(window, dc, g_WorkspaceFooter, kAtmosphereTitle);
      const RECT rule = {0, g_WorkspaceFooter.top, client.right, g_WorkspaceFooter.top + 1};
      Fill(dc, rule, line);
      UString summary;
      const CPanel &panel = g_App.GetFocusedPanel();
      if (panel._listView)
      {
        summary.Add_UInt32((unsigned)MyMax(0, panel._listView.GetItemCount()));
        summary += FeatureText(L" items   ·   7z.dll", L" 个项目   ·   7z.dll");
      }
      RECT label = {Scale(16), g_WorkspaceFooter.top, client.right - Scale(90), g_WorkspaceFooter.bottom};
      ::DrawTextW(dc, summary, -1, &label, DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
      RECT theme = {Scale(250), label.top, client.right - Scale(80), label.bottom};
      ::SetTextColor(dc, highContrast ? ::GetSysColor(COLOR_BTNTEXT) : MutedInk());
      ::DrawTextW(dc, WorkspaceThemeName(CurrentGlassTheme()), -1, &theme,
          DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    ::RestoreDC(dc, saved);
  }
}

using NPawzipStyle::CCaptionMotion;
using NPawzipStyle::CaptionAnimationsEnabled;

static const UINT_PTR kCaptionAnimationTimer = 1;
static const UINT kCaptionInvoke = WM_APP + 30;
static LRESULT CALLBACK CaptionButtonProcedure(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

static CCaptionMotion *GetCaptionMotion(HWND button)
{
  DWORD_PTR data = 0;
  ::GetWindowSubclass(button, CaptionButtonProcedure, 1, &data);
  return (CCaptionMotion *)data;
}

static void AnimateCaptionButton(HWND button, CCaptionMotion &motion, bool pressed)
{
  const int target = pressed ? 100 : 0;
  if (motion.To == target)
    return;

  const DWORD now = ::GetTickCount();
  motion.From = motion.Amount(now);
  motion.To = target;
  motion.Started = now;
  if (motion.From != target &&
      (!CaptionAnimationsEnabled() || !::SetTimer(button, kCaptionAnimationTimer, 15, NULL)))
    motion.From = target;
  ::InvalidateRect(button, NULL, FALSE);
}

static void DrawCaptionButton(HWND window, const DRAWITEMSTRUCT &draw)
{
  using namespace NPawzipStyle;
  const CCaptionMotion *motion = GetCaptionMotion(draw.hwndItem);
  const bool pressed = (draw.itemState & ODS_SELECTED) != 0;
  const int pressure = motion ? motion->Amount(::GetTickCount()) : (pressed ? 100 : 0);
  const bool highContrast = IsHighContrast();
  const ETrafficButton button = (ETrafficButton)(draw.CtlID - IDC_PAWZIP_MINIMIZE);
  if (!g_CompactMode)
  {
    const HDC dc = draw.hDC;
    const RECT area = draw.rcItem;
    const bool hovered = motion && motion->Hovered;
    const bool close = draw.CtlID == IDC_PAWZIP_CLOSE;
    if (highContrast)
      Fill(dc, area, ::GetSysColor(hovered ? COLOR_HIGHLIGHT : COLOR_BTNFACE));
    else if (close && (hovered || pressed))
      Fill(dc, area, RGB(196, 43, 28));
    else
      DrawAtmosphere(draw.hwndItem, dc, area, hovered || pressed ? kAtmosphereTitleHover : kAtmosphereTitle);
    const COLORREF ink = highContrast ? ::GetSysColor(hovered ? COLOR_HIGHLIGHTTEXT : COLOR_BTNTEXT)
        : close && (hovered || pressed) ? RGB(255, 255, 255) : Ink();
    const EPawzipToolbarGlyph glyph = close ? kGlyphClose : draw.CtlID == IDC_PAWZIP_MINIMIZE ? kGlyphMinimize
        : ::IsZoomed(window) ? kGlyphRestore : kGlyphMaximize;
    const int size = Scale(14);
    DrawKubaiButtonGlyph(draw.hwndItem, dc, glyph, (area.right - size) / 2, (area.bottom - size) / 2, size, ink);
    return;
  }
  COLORREF background = ::GetSysColor(COLOR_BTNFACE);
  if (!highContrast)
  {
    DrawAtmosphere(draw.hwndItem, draw.hDC, draw.rcItem, kAtmosphereCanvas);
    background = ::GetPixel(draw.hDC, (draw.rcItem.left + draw.rcItem.right) / 2,
        (draw.rcItem.top + draw.rcItem.bottom) / 2);
    if (background == CLR_INVALID)
      background = Header();
  }
  DrawTrafficButton(draw.hDC, draw.rcItem, button, background, pressure, true,
      ::IsZoomed(window) != FALSE, true, highContrast);
}

static LRESULT CALLBACK CaptionButtonProcedure(HWND button, UINT message, WPARAM wParam,
    LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
  CCaptionMotion &motion = *(CCaptionMotion *)data;
  if (message == WM_NCDESTROY)
  {
    ::KillTimer(button, kCaptionAnimationTimer);
    ::RemoveWindowSubclass(button, CaptionButtonProcedure, id);
    delete &motion;
    return ::DefSubclassProc(button, message, wParam, lParam);
  }
  if (message == WM_MOUSEMOVE)
  {
    RECT area;
    ::GetClientRect(button, &area);
    const POINT point = {(short)LOWORD(lParam), (short)HIWORD(lParam)};
    const bool inside = ::PtInRect(&area, point) != FALSE;
    if (inside != motion.Hovered)
    {
      TRACKMOUSEEVENT track = {sizeof(track), inside ? TME_LEAVE : TME_LEAVE | TME_CANCEL, button, 0};
      ::TrackMouseEvent(&track);
      motion.Hovered = inside;
      ::InvalidateRect(button, NULL, FALSE);
    }
  }
  else if (message == WM_MOUSELEAVE)
  {
    motion.Hovered = false;
    ::InvalidateRect(button, NULL, FALSE);
  }
  else if (message == WM_TIMER && wParam == kCaptionAnimationTimer)
  {
    ::InvalidateRect(button, NULL, FALSE);
    if (motion.From == motion.To || ::GetTickCount() - motion.Started >= motion.Duration())
    {
      ::KillTimer(button, kCaptionAnimationTimer);
      if (motion.Command)
      {
        ::PostMessage(::GetParent(button), WM_SYSCOMMAND, motion.Command, 0);
        motion.Command = 0;
      }
    }
    return 0;
  }
  else if (message == kCaptionInvoke)
  {
    AnimateCaptionButton(button, motion, false);
    if (motion.Amount(::GetTickCount()) > 0)
      motion.Command = (UINT)wParam;
    else
      ::PostMessage(::GetParent(button), WM_SYSCOMMAND, wParam, 0);
    return 0;
  }

  const LRESULT result = ::DefSubclassProc(button, message, wParam, lParam);
  switch (message)
  {
    case BM_SETSTATE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
    case WM_MOUSEMOVE:
    case WM_KEYDOWN:
    case WM_KEYUP:
      AnimateCaptionButton(button, motion, (::SendMessage(button, BM_GETSTATE, 0, 0) & BST_PUSHED) != 0);
      break;
  }
  return result;
}

static void CreateCaptionButtons(HWND window)
{
  const bool chinese = g_LangID.IsPrefixedBy(L"zh-");
  const wchar_t *labels[] = {
      chinese ? L"\x6700\x5C0F\x5316" : L"Minimize",
      chinese ? L"\x6700\x5927\x5316" : L"Maximize",
      chinese ? L"\x5173\x95ED" : L"Close"};
  for (unsigned i = 0; i < ARRAYSIZE(labels); ++i)
  {
    const HWND button = ::CreateWindowExW(0, L"BUTTON", labels[i],
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 0, 0, window,
        (HMENU)(UINT_PTR)(IDC_PAWZIP_MINIMIZE + i), g_hInstance, NULL);
    if (button)
    {
      CCaptionMotion *motion = new CCaptionMotion;
      if (!::SetWindowSubclass(button, CaptionButtonProcedure, 1, (DWORD_PTR)motion))
        delete motion;
      const EPawzipToolbarGlyph glyphs[] = {kGlyphMinimize, kGlyphMaximize, kGlyphClose};
      InstallKubaiButtonMotion(button, glyphs[i]);
    }
  }
}

static void DrawSearchFrame(HWND frame, HDC dc)
{
  using namespace NPawzipStyle;
  RECT area;
  ::GetClientRect(frame, &area);
  const HWND edit = ::GetDlgItem(::GetParent(frame), IDC_CRATE_SEARCH);
  const bool focused = ::GetFocus() == edit;
  const bool highContrast = IsHighContrast();
  const COLORREF border = highContrast ? ::GetSysColor(focused ? COLOR_HIGHLIGHT : COLOR_WINDOWTEXT)
      : (focused ? AccentInk() : Line());
  if (highContrast)
    RoundedMaterial(dc, area, Scale(12), ::GetSysColor(COLOR_WINDOW), ::GetSysColor(COLOR_WINDOW), border);
  else
  {
    DrawAtmosphere(frame, dc, area, kAtmosphereGlass);
    DrawAtmosphere(frame, dc, area, focused ? kAtmosphereInputFocus : kAtmosphereInput, Scale(12));
    const RECT baseline = {Scale(5), area.bottom - 1, area.right - Scale(5), area.bottom};
    Fill(dc, baseline, border);
  }

  const int size = Scale(16);
  DrawPawzipToolbarGlyph(dc, kGlyphSearch, Scale(7), (area.bottom - size) / 2, size,
      highContrast ? ::GetSysColor(COLOR_WINDOWTEXT) : MutedInk());
}

static LRESULT CALLBACK SearchFrameProcedure(HWND frame, UINT message, WPARAM wParam,
    LPARAM lParam, UINT_PTR id, DWORD_PTR)
{
  switch (message)
  {
    case WM_NCDESTROY:
      ::RemoveWindowSubclass(frame, SearchFrameProcedure, id);
      break;
    case WM_LBUTTONDOWN:
      ::SetFocus(::GetDlgItem(::GetParent(frame), IDC_CRATE_SEARCH));
      return 0;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT:
    {
      PAINTSTRUCT paint;
      HDC dc = ::BeginPaint(frame, &paint);
      DrawSearchFrame(frame, dc);
      ::EndPaint(frame, &paint);
      return 0;
    }
    case WM_PRINTCLIENT:
      DrawSearchFrame(frame, (HDC)wParam);
      return 0;
  }
  return ::DefSubclassProc(frame, message, wParam, lParam);
}

static LRESULT CALLBACK SearchEditProcedure(HWND edit, UINT message, WPARAM wParam,
    LPARAM lParam, UINT_PTR id, DWORD_PTR)
{
  using namespace NPawzipStyle;
  if (message == WM_NCDESTROY)
    ::RemoveWindowSubclass(edit, SearchEditProcedure, id);
  if ((message == WM_PAINT || message == WM_PRINTCLIENT || message == WM_PRINT) && ::GetFocus() != edit
      && !IsHighContrast() && ::GetWindowTextLengthW(edit) == 0)
  {
    PAINTSTRUCT paint;
    HDC dc = message == WM_PAINT ? ::BeginPaint(edit, &paint) : (HDC)wParam;
    RECT area;
    ::GetClientRect(edit, &area);
    DrawAtmosphere(edit, dc, area, kAtmosphereInput);
    const int saved = ::SaveDC(dc);
    if (saved)
    {
      const HFONT font = (HFONT)::SendMessage(edit, WM_GETFONT, 0, 0);
      if (font)
        ::SelectObject(dc, font);
      ::SetBkMode(dc, TRANSPARENT);
      ::SetTextColor(dc, MutedInk());
      ::DrawTextW(dc, PawzipSearchPrompt(), -1, &area,
          DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
      ::RestoreDC(dc, saved);
    }
    if (message == WM_PAINT)
      ::EndPaint(edit, &paint);
    return 0;
  }
  return ::DefSubclassProc(edit, message, wParam, lParam);
}

static int SearchTextHeight(HWND edit)
{
  HDC dc = ::GetDC(edit);
  if (!dc)
    return NPawzipStyle::Scale(16);
  const HFONT font = (HFONT)::SendMessage(edit, WM_GETFONT, 0, 0);
  const HGDIOBJ old = font ? ::SelectObject(dc, font) : NULL;
  TEXTMETRIC metrics = {};
  const int height = ::GetTextMetrics(dc, &metrics) ? (int)metrics.tmHeight : NPawzipStyle::Scale(16);
  if (old)
    ::SelectObject(dc, old);
  ::ReleaseDC(edit, dc);
  return height;
}

static void ShowCaptionMenu(HWND window, int x, int y)
{
  const HMENU menu = ::CreatePopupMenu();
  if (!menu)
    return;
  const bool chinese = g_LangID.IsPrefixedBy(L"zh-");
  const bool maximized = ::IsZoomed(window) != FALSE;
  ::AppendMenuW(menu, maximized ? MF_STRING : MF_STRING | MF_GRAYED,
      SC_RESTORE, chinese ? L"\x8FD8\x539F" : L"Restore");
  ::AppendMenuW(menu, maximized ? MF_STRING | MF_GRAYED : MF_STRING,
      SC_MOVE, chinese ? L"\x79FB\x52A8" : L"Move");
  ::AppendMenuW(menu, maximized ? MF_STRING | MF_GRAYED : MF_STRING,
      SC_SIZE, chinese ? L"\x5927\x5C0F" : L"Size");
  ::AppendMenuW(menu, MF_STRING, SC_MINIMIZE, chinese ? L"\x6700\x5C0F\x5316" : L"Minimize");
  ::AppendMenuW(menu, maximized ? MF_STRING | MF_GRAYED : MF_STRING,
      SC_MAXIMIZE, chinese ? L"\x6700\x5927\x5316" : L"Maximize");
  ::AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
  ::AppendMenuW(menu, MF_STRING, SC_CLOSE, chinese ? L"\x5173\x95ED" : L"Close");
  const UINT command = ::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, window, NULL);
  ::DestroyMenu(menu);
  if (command)
    ::PostMessage(window, WM_SYSCOMMAND, command, 0);
}
#endif

LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
  #ifndef UNDER_CE
  LRESULT menuResult;
  if (HandleMenuBarMessage(hWnd, message, wParam, lParam, menuResult))
    return menuResult;
  #endif
  switch (message)
  {
    #ifndef UNDER_CE
    case WM_NCCALCSIZE:
    case WM_NCPAINT:
      return 0;
    case WM_NCACTIVATE:
      return TRUE;
    case WM_NCHITTEST:
    {
      POINT point = {(short)LOWORD(lParam), (short)HIWORD(lParam)};
      ::ScreenToClient(hWnd, &point);
      RECT area;
      ::GetClientRect(hWnd, &area);
      if (!::IsZoomed(hWnd) && ::PtInRect(&area, point))
      {
        const int border = g_CompactMode ? CompactResizeBorder(hWnd) : NPawzipStyle::Scale(6);
        const int corner = g_CompactMode ? NPawzipStyle::Scale(18) : border;
        const bool left = point.x < border;
        const bool right = point.x >= area.right - border;
        if (point.y < border)
          return point.x < corner ? HTTOPLEFT : (point.x >= area.right - corner ? HTTOPRIGHT : HTTOP);
        if (point.y >= area.bottom - border)
          return point.x < corner ? HTBOTTOMLEFT : (point.x >= area.right - corner ? HTBOTTOMRIGHT : HTBOTTOM);
        if (left || right)
        {
          if (point.y < corner)
            return left ? HTTOPLEFT : HTTOPRIGHT;
          if (point.y >= area.bottom - corner)
            return left ? HTBOTTOMLEFT : HTBOTTOMRIGHT;
          return left ? HTLEFT : HTRIGHT;
        }
      }
      if (::PtInRect(&area, point))
      {
        if (point.y < NPawzipStyle::MenuHeight() ||
            (!g_CompactMode && point.x < NPawzipStyle::TitleBarLogoWidth() &&
             point.y < NPawzipStyle::MenuHeight() + NPawzipStyle::CommandHeight()))
        {
          const HWND child = ::ChildWindowFromPointEx(hWnd, point, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED);
          if (!child || child == hWnd)
            return HTCAPTION;
        }
        return HTCLIENT;
      }
      return ::DefWindowProc(hWnd, message, wParam, lParam);
    }
    case WM_SETCURSOR:
      if (g_SplitterDragging)
      {
        ::SetCursor(::LoadCursor(NULL, IDC_SIZEWE));
        return TRUE;
      }
      if ((HWND)wParam == hWnd && LOWORD(lParam) == HTCLIENT)
      {
        POINT point;
        ::GetCursorPos(&point);
        ::ScreenToClient(hWnd, &point);
        ::SetCursor(::LoadCursor(NULL, IsOverWorkspaceSplitter(point) ? IDC_SIZEWE : IDC_ARROW));
        return TRUE;
      }
      break;
    case WM_CAPTURECHANGED:
      if (g_SplitterDragging)
      {
        g_SplitterDragging = false;
        ::InvalidateRect(hWnd, &g_WorkspaceSplitterBounds, TRUE);
      }
      break;
    case WM_MOUSELEAVE:
      SetWorkspaceSplitterHot(hWnd, false);
      break;
    case WM_NCLBUTTONDBLCLK:
      if (wParam == HTCAPTION)
      {
        ::ShowWindow(hWnd, ::IsZoomed(hWnd) ? SW_RESTORE : SW_MAXIMIZE);
        return 0;
      }
      break;
    case WM_SYSKEYDOWN:
      if (wParam == VK_SPACE && (lParam & (1L << 29)))
      {
        POINT anchor = {NPawzipStyle::Scale(12), NPawzipStyle::MenuHeight()};
        ::ClientToScreen(hWnd, &anchor);
        ShowCaptionMenu(hWnd, anchor.x, anchor.y);
        return 0;
      }
      if (wParam == VK_F4 && (lParam & (1L << 29)))
      {
        ::PostMessage(hWnd, WM_CLOSE, 0, 0);
        return 0;
      }
      break;
    case WM_SYSCOMMAND:
      switch (wParam & 0xfff0)
      {
        case SC_MAXIMIZE: ::ShowWindow(hWnd, SW_MAXIMIZE); return 0;
        case SC_RESTORE: ::ShowWindow(hWnd, SW_RESTORE); return 0;
        case SC_MINIMIZE: ::ShowWindow(hWnd, SW_MINIMIZE); return 0;
        case SC_CLOSE: ::PostMessage(hWnd, WM_CLOSE, 0, 0); return 0;
      }
      break;
    case WM_NCRBUTTONUP:
      if (wParam == HTCAPTION)
      {
        ShowCaptionMenu(hWnd, (short)LOWORD(lParam), (short)HIWORD(lParam));
        return 0;
      }
      break;
    case kUpdateCompactActions:
      g_CompactUpdateQueued = false;
      if (UpdateWorkspaceActions(hWnd))
        g_App.MoveSubWindows(false);
      g_App.UpdateCompactActions();
      return 0;
    case WM_DRAWITEM:
      if (wParam >= IDC_PAWZIP_MINIMIZE && wParam <= IDC_PAWZIP_CLOSE)
      {
        DrawCaptionButton(hWnd, *(const DRAWITEMSTRUCT *)lParam);
        return TRUE;
      }
      if (lParam && DrawWorkspaceButton(hWnd, *(const DRAWITEMSTRUCT *)lParam))
        return TRUE;
      break;
    case WM_PAWZIP_PATH_CHANGED:
      UpdateWorkspacePath(hWnd);
      return 0;
    case WM_GETMINMAXINFO:
    {
      MINMAXINFO &limits = *(MINMAXINFO *)lParam;
      MONITORINFO monitor = {};
      monitor.cbSize = sizeof(monitor);
      if (::GetMonitorInfo(::MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST), &monitor))
      {
        limits.ptMaxPosition.x = monitor.rcWork.left - monitor.rcMonitor.left;
        limits.ptMaxPosition.y = monitor.rcWork.top - monitor.rcMonitor.top;
        limits.ptMaxSize.x = RECT_SIZE_X(monitor.rcWork);
        limits.ptMaxSize.y = RECT_SIZE_Y(monitor.rcWork);
      }
      const bool compact = g_CompactMode || g_OpenedCompact;
      limits.ptMinTrackSize.x = NPawzipStyle::Scale(g_FileBoxMode ? kFileBoxMinWidth : compact ? 420 : 720);
      limits.ptMinTrackSize.y = NPawzipStyle::Scale(g_FileBoxMode ? kFileBoxMinHeight : compact ? 250 : 490)
          + FileBoxListHeight();
      return 0;
    }
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT:
    {
      PAINTSTRUCT paint;
      const HDC dc = ::BeginPaint(hWnd, &paint);
      PaintCrateFrame(hWnd, dc);
      ::EndPaint(hWnd, &paint);
      return 0;
    }
    case WM_PRINTCLIENT:
      PaintCrateFrame(hWnd, (HDC)wParam);
      return 0;
    case WM_CTLCOLOREDIT:
      if (((HWND)lParam == ::GetDlgItem(hWnd, IDC_CRATE_SEARCH)
          || (HWND)lParam == ::GetDlgItem(hWnd, IDC_WORKSPACE_ADDRESS)) && !NPawzipStyle::IsHighContrast())
      {
        const HWND edit = (HWND)lParam;
        const COLORREF fill = NPawzipStyle::AtmosphericCanvas().Sample(edit,
            ::GetFocus() == edit ? NPawzipStyle::kAtmosphereInputFocus : NPawzipStyle::kAtmosphereInput);
        ::SetTextColor((HDC)wParam, NPawzipStyle::Ink());
        ::SetBkColor((HDC)wParam, fill);
        ::SetDCBrushColor((HDC)wParam, fill);
        return (LRESULT)::GetStockObject(DC_BRUSH);
      }
      break;
    #endif
    case WM_COMMAND:
    {
      unsigned wmId    = LOWORD(wParam);
      unsigned wmEvent = HIWORD(wParam);
      #ifndef UNDER_CE
      if (wmId == IDC_CRATE_SEARCH && (wmEvent == EN_SETFOCUS || wmEvent == EN_KILLFOCUS))
      {
        const HWND frame = ::GetDlgItem(hWnd, IDC_PAWZIP_SEARCH_FRAME);
        if (frame)
          ::InvalidateRect(frame, NULL, FALSE);
        ::InvalidateRect((HWND)lParam, NULL, FALSE);
      }
      if (wmId == IDC_WORKSPACE_ADDRESS && (wmEvent == EN_SETFOCUS || wmEvent == EN_KILLFOCUS))
        ::InvalidateRect(hWnd, &g_WorkspaceAddressBounds, FALSE);
      #endif
      if ((HWND) lParam != NULL && wmEvent != 0)
        break;
      #ifndef UNDER_CE
      if (wmId >= IDC_PAWZIP_MINIMIZE && wmId <= IDC_PAWZIP_CLOSE)
      {
        const UINT command = wmId == IDC_PAWZIP_MINIMIZE ? SC_MINIMIZE :
            wmId == IDC_PAWZIP_CLOSE ? SC_CLOSE : (::IsZoomed(hWnd) ? SC_RESTORE : SC_MAXIMIZE);
        const HWND button = ::GetDlgItem(hWnd, wmId);
        if (GetCaptionMotion(button))
          ::PostMessage(button, kCaptionInvoke, command, 0);
        else
          ::PostMessage(hWnd, WM_SYSCOMMAND, command, 0);
        return 0;
      }
      #endif
      #ifndef UNDER_CE
      if (HandleNativeWorkspaceCommand(hWnd, wmId, (HWND)lParam))
        return 0;
      if (HandleWorkspaceCommand(hWnd, wmId))
        return 0;
      #endif
      if (wmId >= kMenuCmdID_Toolbar_Start && wmId < kMenuCmdID_Toolbar_End)
      {
        ExecuteCommand(wmId);
        return 0;
      }
      if (OnMenuCommand(hWnd, wmId))
      {
        #ifndef UNDER_CE
        if (g_CompactMode && wmId >= IDM_VIEW_LARGE_ICONS && wmId <= IDM_VIEW_DETAILS)
          for (unsigned i = 0; i < Z7_ARRAY_SIZE(kCompactViewButtons); ++i)
            ::InvalidateRect(::GetDlgItem(hWnd, kCompactViewButtons[i]), NULL, FALSE);
        #endif
        return 0;
      }
      break;
    }
    case WM_INITMENUPOPUP:
      OnMenuActivating(hWnd, HMENU(wParam), LOWORD(lParam));
      break;

    /*
    It doesn't help
    case WM_EXITMENULOOP:
      {
        OnMenuUnActivating(hWnd);
        break;
      }
    case WM_UNINITMENUPOPUP:
      OnMenuUnActivating(hWnd, HMENU(wParam), lParam);
      break;
    */

    case WM_CREATE:
    {
      g_HWND = hWnd;
      #ifndef UNDER_CE
      CreateCaptionButtons(hWnd);
      CreateWorkspaceChrome(hWnd);
      const HWND searchFrame = ::CreateWindowExW(0, L"STATIC", NULL, WS_CHILD | WS_CLIPSIBLINGS,
          0, 0, 0, 0, hWnd, (HMENU)(UINT_PTR)IDC_PAWZIP_SEARCH_FRAME, g_hInstance, NULL);
      if (searchFrame)
        ::SetWindowSubclass(searchFrame, SearchFrameProcedure, 1, 0);
      const HWND search = ::CreateWindowExW(0, L"EDIT", L"",
          WS_CHILD | WS_TABSTOP | WS_CLIPSIBLINGS | ES_AUTOHSCROLL, 0, 0, 0, 0, hWnd,
          (HMENU)(UINT_PTR)IDC_CRATE_SEARCH, g_hInstance, NULL);
      if (search)
      {
        NPawzipStyle::ApplyInputTheme(search);
        ::SetWindowSubclass(search, SearchEditProcedure, 1, 0);
        ::SendMessageW(search, WM_SETFONT, (WPARAM)NPawzipStyle::StyleFonts().Body, FALSE);
        ::SendMessageW(search, EM_SETLIMITTEXT, 255, 0);
        ::SendMessageW(search, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
            0);
        ::SendMessageW(search, EM_SETCUEBANNER, FALSE,
            (LPARAM)PawzipSearchPrompt());
      }
      #endif
      /*
      INITCOMMONCONTROLSEX icex;
      icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
      icex.dwICC  = ICC_BAR_CLASSES;
      InitCommonControlsEx(&icex);
      
      // Toolbar buttons used to create the first 4 buttons.
      TBBUTTON tbb [ ] =
      {
        // {0, 0, TBSTATE_ENABLED, BTNS_SEP, 0L, 0},
        // {VIEW_PARENTFOLDER, kParentFolderID, TBSTATE_ENABLED, BTNS_BUTTON, 0L, 0},
          // {0, 0, TBSTATE_ENABLED, BTNS_SEP, 0L, 0},
        {VIEW_NEWFOLDER, ID_FILE_CREATEFOLDER, TBSTATE_ENABLED, BTNS_BUTTON, 0L, 0},
      };
      
      int baseID = 100;
      NWindows::NControl::CToolBar aToolBar;
      aToolBar.Attach(::CreateToolbarEx (hWnd,
        WS_CHILD | WS_BORDER | WS_VISIBLE | TBSTYLE_TOOLTIPS, //  | TBSTYLE_FLAT
        baseID + 2, 11,
        (HINSTANCE)HINST_COMMCTRL, IDB_VIEW_SMALL_COLOR,
        (LPCTBBUTTON)&tbb, Z7_ARRAY_SIZE(tbb),
        0, 0, 100, 30, sizeof (TBBUTTON)));
      */
      // HCURSOR cursor = ::LoadCursor(0, IDC_SIZEWE);
      // ::SetCursor(cursor);

      if (g_PanelsInfoDefined)
        g_Splitter.SetPos(hWnd, (int)g_SplitterPos);
      else
      {
        g_Splitter.SetRatio(hWnd, kSplitterRateMax / 2);
        g_SplitterPos = (unsigned)g_Splitter.GetPos();
      }

      RECT rect;
      ::GetClientRect(hWnd, &rect);
      const int xSize = rect.right;
      int xSizes[2];
      xSizes[0] = g_Splitter.GetPos();
      xSizes[1] = xSize - WorkspaceSplitterWidth() - xSizes[0];
      if (xSizes[1] < 0)
        xSizes[1] = 0;

      g_App.CreateDragTarget();
      
      COpenResult openRes;
      bool needOpenArc = false;

      UString fullPath = g_MainPath;
      if (!fullPath.IsEmpty() /* && g_OpenArchive */)
      {
        if (!NFile::NName::IsAbsolutePath(fullPath))
        {
          FString fullPathF;
          if (NFile::NName::GetFullPath(us2fs(fullPath), fullPathF))
            fullPath = fs2us(fullPathF);
        }
        if (NFile::NFind::DoesFileExist_FollowLink(us2fs(fullPath)))
          needOpenArc = true;
      }
      
      HRESULT res = g_App.Create(hWnd, fullPath, g_ArcFormat, xSizes,
          needOpenArc,
          openRes);

      if (res == E_ABORT)
        return -1;
      
      if ((needOpenArc && !openRes.ArchiveIsOpened) || res != S_OK)
      {
        UString m ("Error");
        if (res == S_FALSE || res == S_OK)
        {
          m = MyFormatNew(openRes.Encrypted ?
                IDS_CANT_OPEN_ENCRYPTED_ARCHIVE :
                IDS_CANT_OPEN_ARCHIVE,
              fullPath);
        }
        else if (res != S_OK)
          m = HResultToMessage(res);
        if (!openRes.ErrorMessage.IsEmpty())
        {
          m.Add_LF();
          m += openRes.ErrorMessage;
        }
        ErrorMessage(m);
        return -1;
      }

      #ifndef UNDER_CE
      CreateCompactControls(hWnd);
      if (g_FileBoxMode)
        CreateFileBoxList(hWnd);
      #endif

      #ifndef UNDER_CE
      g_App.CreateHoverPreview();
      if (!g_CompactMode)
      {
        UpdateWorkspacePath(hWnd);
        if (!g_App.IsImagePreviewOpen())
          g_App.ToggleImagePreview();
      }
      #endif

      g_WindowWasCreated = true;
      
      // g_SplitterPos = 0;

      // ::DragAcceptFiles(hWnd, TRUE);
      RegisterDragDrop(hWnd, g_App._dropTarget);

      break;
    }

    case WM_CLOSE:
    {
      #ifndef UNDER_CE
      for (unsigned i = 0; i < 2; ++i)
      {
        CPanel &panel = g_App.Panels[i];
        if (!panel.ArchiveEditChanged())
        {
          panel.FinishArchiveEdit(false);
          continue;
        }
        const int action = ::MessageBoxW(hWnd,
            FeatureText(L"Save the changes in the archive working copy?", L"保存压缩包副本中的修改吗？"),
            L"Originium", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (action == IDCANCEL || !panel.FinishArchiveEdit(action == IDYES))
          return 0;
      }
      #endif
      // why do we use WA_INACTIVE here ?
      SendMessage(hWnd, WM_ACTIVATE, MAKEWPARAM(WA_INACTIVE, 0), (LPARAM)hWnd);
      g_ExitEventLauncher.Exit(false);
      // ::DragAcceptFiles(hWnd, FALSE);
      RevokeDragDrop(hWnd);
      g_App._dropTarget.Release();

      if (g_WindowWasCreated
          #ifndef UNDER_CE
          && !g_FileBoxMode
          #endif
          )
        g_App.Save();
    
      g_App.ReleaseApp();
      
      if (g_WindowWasCreated
          #ifndef UNDER_CE
          && !g_FileBoxMode
          #endif
          )
        SaveWindowInfo(hWnd);

      g_ExitEventLauncher.Exit(true);
      // default DefWindowProc will call DestroyWindow / WM_DESTROY
      break;
    }

    case WM_DESTROY:
    {
      PostQuitMessage(0);
      break;
    }
    
    
    case WM_LBUTTONDOWN:
      #ifndef UNDER_CE
      {
        const POINT point = {(short)LOWORD(lParam), (short)HIWORD(lParam)};
        if (!IsOverWorkspaceSplitter(point))
          break;
        g_SplitterDragging = true;
        ::InvalidateRect(hWnd, &g_WorkspaceSplitterBounds, TRUE);
      }
      #endif
      g_StartCaptureMousePos = (short)LOWORD(lParam);
      #ifndef UNDER_CE
      g_StartCaptureSplitterPos = g_WorkspaceSplitterBounds.left - g_WorkspacePaneLeft;
      #else
      g_StartCaptureSplitterPos = g_Splitter.GetPos();
      #endif
      ::SetCapture(hWnd);
      break;
    
    case WM_LBUTTONUP:
    {
      #ifndef UNDER_CE
      if (!g_SplitterDragging)
        break;
      g_SplitterDragging = false;
      ::InvalidateRect(hWnd, &g_WorkspaceSplitterBounds, TRUE);
      #endif
      if (::GetCapture() == hWnd)
        ::ReleaseCapture();
      break;
    }
    
    case WM_MOUSEMOVE:
    {
      #ifndef UNDER_CE
      const POINT point = {(short)LOWORD(lParam), (short)HIWORD(lParam)};
      SetWorkspaceSplitterHot(hWnd, IsOverWorkspaceSplitter(point));
      #endif
      if ((wParam & MK_LBUTTON) != 0 && ::GetCapture() == hWnd
          #ifndef UNDER_CE
          && g_SplitterDragging
          #endif
          )
      {
        const int pos = g_StartCaptureSplitterPos + (short)LOWORD(lParam) - g_StartCaptureMousePos;
        #ifndef UNDER_CE
        MoveWorkspaceSplitter(hWnd, pos);
        #else
        g_Splitter.SetPos(hWnd, pos);
        g_App.MoveSubWindows();
        #endif
      }
      break;
    }

    case WM_SIZE:
    {
      if (g_CanChangeSplitter)
        g_Splitter.SetPosFromRatio(hWnd);
      else
      {
        g_Splitter.SetPos(hWnd, (int)g_SplitterPos );
        g_CanChangeSplitter = true;
      }
      
#ifdef UNDER_CE
      g_Maximized = (wParam == SIZE_MAXIMIZED) || (wParam == SIZE_MAXSHOW);
#endif

      g_App.MoveSubWindows();
      /*
      int xSize = LOWORD(lParam);
      int ySize = HIWORD(lParam);
      // int xSplitter = 2;
      int xWidth = g_SplitPos;
      // int xSplitPos = xWidth;
      g_Panel[0]._listView.MoveWindow(0, 0, xWidth, ySize);
      g_Panel[1]._listView.MoveWindow(xSize - xWidth, 0, xWidth, ySize);
      */
      return 0;
      // break;
    }
    
    #ifndef UNDER_CE
    case kFileBoxReferencesChanged:
      if (g_FileBoxMode)
        RefreshFileBoxWindow(hWnd);
      return 0;
    case WM_ACTIVATE:
      if (g_FileBoxMode && LOWORD(wParam) != WA_INACTIVE)
        RefreshFileBoxWindow(hWnd);
      break;
    #endif

    case WM_SETFOCUS:
      #ifndef UNDER_CE
      if (g_FileBoxMode)
      {
        const HWND focus = ::GetDlgItem(hWnd, g_FileBoxExpanded ? IDC_FILE_BOX_FILES : IDM_FILE_BOX_LIST);
        if (focus)
          ::SetFocus(focus);
        break;
      }
      #endif
      g_App.SetFocusToLastItem();
      break;
    
    /*
    case WM_ACTIVATE:
    {
      int fActive = LOWORD(wParam);
      switch (fActive)
      {
        case WA_INACTIVE:
        {
          // g_FocusIndex = g_App.LastFocusedPanel;
          // g_App.LastFocusedPanel = g_App.GetFocusedPanelIndex();
          // return 0;
        }
      }
      break;
    }
    */
    
    /*
    case kLangWasChangedMessage:
      MyLoadMenu();
      return 0;
    */
      
    #ifndef UNDER_CE
    case WM_SETTINGCHANGE:
    case WM_SYSCOLORCHANGE:
    {
      NPawzipStyle::ApplyFrame(hWnd);
      NPawzipStyle::ApplyInputTheme(::GetDlgItem(hWnd, IDC_CRATE_SEARCH));
      NPawzipStyle::ApplyInputTheme(::GetDlgItem(hWnd, IDC_WORKSPACE_ADDRESS));
      RefreshMenuBarAppearance(hWnd);
      g_App.ReloadToolbars();
      g_App.MoveSubWindows();
      const HWND navigation = ::GetDlgItem(hWnd, IDC_WORKSPACE_NAVIGATION);
      if (navigation)
        ::SendMessage(navigation, message, wParam, lParam);
      for (unsigned i = 0; i < kNumPanelsMax; ++i)
      {
        const HWND panel = g_App.Panels[i];
        if (panel)
          ::SendMessage(panel, message, wParam, lParam);
      }
      break;
    }
    #endif
    
    case WM_NOTIFY:
    {
      #ifndef UNDER_CE
      const NMHDR *notice = (const NMHDR *)lParam;
      if (g_FileBoxMode && notice->idFrom == IDC_FILE_BOX_FILES)
      {
        HandleFileBoxListNotify(hWnd, notice);
        return 0;
      }
      LRESULT drawing;
      if (g_CompactMode && DrawCompactControl((const NMHDR *)lParam, drawing))
        return drawing;
      #endif
      return g_App.OnNotify((int)wParam, (LPNMHDR)lParam);
    }
    
    /*
    case WM_DROPFILES:
    {
      g_App.GetFocusedPanel().CompressDropFiles((HDROP)wParam);
      return 0 ;
    }
    */
  }
  #ifndef _UNICODE
  if (g_IsNT)
    return DefWindowProcW(hWnd, message, wParam, lParam);
  else
  #endif
    return DefWindowProc(hWnd, message, wParam, lParam);

}

#ifdef UNDER_CE
static int Window_GetRealHeight(NWindows::CWindow &w)
{
  RECT rect;
  w.GetWindowRect(&rect);
  int res = RECT_SIZE_Y(rect);
  #ifndef UNDER_CE
  WINDOWPLACEMENT placement;
  if (w.GetPlacement(&placement))
    res += placement.rcNormalPosition.top;
  #endif
  return res;
}
#endif

void CApp::MoveSubWindows(bool updateHeader)
{
  HWND hWnd = _window;
  RECT rect;
  if (!hWnd)
    return;
  ::GetClientRect(hWnd, &rect);
  int xSize = rect.right;
  if (xSize == 0)
    return;
  int headerSize = 0;

  #ifdef UNDER_CE
  UNUSED_VAR(updateHeader)
  _commandBar.AutoSize();
  {
    _commandBar.Show(true); // maybe we need it for
    headerSize += _commandBar.Height();
  }
  #else
  headerSize = NPawzipStyle::MenuHeight();
  const int buttonWidth = g_CompactMode ? NPawzipStyle::CaptionButtonWidth() : WorkspaceCaptionWidth();
  const int resizeBorder = CompactResizeBorder(hWnd);
  const int captionButtons[] = {g_CompactMode ? IDC_PAWZIP_CLOSE : IDC_PAWZIP_MINIMIZE,
      g_CompactMode ? IDC_PAWZIP_MINIMIZE : IDC_PAWZIP_MAXIMIZE, g_CompactMode ? IDC_PAWZIP_MAXIMIZE : IDC_PAWZIP_CLOSE};
  NPawzipStyle::PlacePane(::GetDlgItem(hWnd, IDM_WINDOW_PIN),
      xSize - NPawzipStyle::CaptionRightInset() - (g_FileBoxMode ? 2 : 4) * buttonWidth - NPawzipStyle::Scale(5),
      resizeBorder, buttonWidth, headerSize - resizeBorder * 2, g_CompactMode);
  for (int i = 0; i < 3; ++i)
  {
    const bool visible = !g_FileBoxMode || captionButtons[i] == IDC_PAWZIP_CLOSE;
    NPawzipStyle::PlacePane(::GetDlgItem(hWnd, captionButtons[i]),
        xSize - (g_CompactMode ? NPawzipStyle::CaptionRightInset() : 0) - (g_FileBoxMode ? 1 : 3 - i) * buttonWidth,
        resizeBorder, buttonWidth, headerSize - resizeBorder * 2, visible);
  }
  #endif

  #ifndef UNDER_CE
  const HWND search = ::GetDlgItem(hWnd, IDC_CRATE_SEARCH);
  const int commandHeight = NPawzipStyle::CommandHeight();
  for (unsigned i = 0; i < 2; ++i)
    if (Panels[i].PanelCreated)
    {
      Panels[i].SetCompactLayout(g_CompactMode && i == LastFocusedPanel);
      Panels[i].SetWorkspaceAddressInFrame(!g_CompactMode && NumPanels == 1);
    }
  LayoutCompactControls(hWnd, xSize, headerSize);
  UpdateCompactActions();
  if (_toolBar)
    ::ShowWindow(_toolBar, SW_HIDE);
  LayoutWorkspaceChrome(hWnd, xSize, rect.bottom, !g_CompactMode);
  UpdateWorkspaceActions(hWnd);
  #else
  if (_toolBar)
  {
    _toolBar.AutoSize();
    int h2 = Window_GetRealHeight(_toolBar);
    _toolBar.Move(0, headerSize, xSize, h2);
    headerSize += Window_GetRealHeight(_toolBar);
  }
  #endif
  
  #ifndef UNDER_CE
  headerSize = g_CompactMode ? headerSize + commandHeight : WorkspaceHeaderHeight();
  const HWND searchFrame = ::GetDlgItem(hWnd, IDC_PAWZIP_SEARCH_FRAME);
  if (!g_CompactMode && search && searchFrame)
  {
    const RECT &field = g_WorkspaceSearchBounds;
    const int textLeft = NPawzipStyle::Scale(30);
    const int textRight = NPawzipStyle::Scale(8);
    const int textHeight = SearchTextHeight(search);
    NPawzipStyle::PlacePane(searchFrame, field.left, field.top, RECT_SIZE_X(field), RECT_SIZE_Y(field), true);
    ::SetWindowPos(search, HWND_TOP, field.left + textLeft, (field.top + field.bottom - textHeight) / 2,
        MyMax(0, (int)RECT_SIZE_X(field) - textLeft - textRight), textHeight,
        SWP_NOACTIVATE | SWP_NOREDRAW | SWP_SHOWWINDOW);
  }
  else
  {
    if (search)
      ::ShowWindow(search, SW_HIDE);
    if (searchFrame)
      ::ShowWindow(searchFrame, SW_HIDE);
  }
  #endif
  int ySize = MyMax((int)(rect.bottom - headerSize), 0);
  int left = 0;

  #ifndef UNDER_CE
  xSize = MyMax(0, xSize - resizeBorder * 2);
  ySize = MyMax(0, ySize - resizeBorder - (g_CompactMode ? 0 : WorkspaceFooterHeight()));
  const int previewWidth = g_CompactMode ? 0 : ImagePreviewWidth(xSize);
  xSize -= previewWidth;
  RECT redraw = rect;
  if (!updateHeader)
  {
    redraw.top = headerSize;
    redraw.right = xSize;
  }
  MoveImagePreview(resizeBorder + xSize, headerSize, previewWidth, ySize);
  left = g_CompactMode ? 0 : MyMin(NavigationWidth(xSize + previewWidth), MyMax(0, xSize - NPawzipStyle::Scale(290)));
  MoveNavigation(headerSize, left, ySize);
  xSize -= left;
  ySize -= LayoutWorkspaceSelection(hWnd, left, headerSize + ySize, xSize,
      !g_CompactMode && g_WorkspaceSelectionCount != 0);
  if (g_CompactMode || NumPanels < 2)
  {
    ::SetRectEmpty(&g_WorkspaceSplitterBounds);
    g_SplitterHot = false;
  }
  #endif
  
  #ifndef UNDER_CE
  if (g_CompactMode)
  {
    const int inset = NPawzipStyle::Scale(6);
    for (unsigned i = 0; i < 2; ++i)
      if (Panels[i].PanelCreated)
        NPawzipStyle::PlacePane(Panels[i], resizeBorder + inset, headerSize + inset,
            MyMax(0, xSize - 2 * inset), MyMax(0, ySize - 2 * inset),
            i == LastFocusedPanel && !g_FileBoxMode);
    ::RedrawWindow(hWnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    return;
  }
  if (NumPanels > 1)
    for (unsigned i = 0; i < 2; ++i)
      if (Panels[i].PanelCreated)
        ::ShowWindow(Panels[i], SW_SHOWNA);
  #endif
  if (NumPanels > 1)
  {
    #ifndef UNDER_CE
    LayoutWorkspacePanels(*this, left, headerSize, xSize, ySize);
    #else
    const int splitPos = g_Splitter.GetLayoutPos(xSize);
    const int xWidth1 = splitPos + WorkspaceSplitterWidth();
    Panels[0].Move(left, headerSize, splitPos, ySize);
    Panels[1].Move(left + xWidth1, headerSize, MyMax(0, xSize - xWidth1), ySize);
    #endif
  }
  else
  {
    /*
    int otherPanel = 1 - LastFocusedPanel;
    if (PanelsCreated[otherPanel])
      Panels[otherPanel].Move(0, headerSize, 0, ySize);
    */
    #ifndef UNDER_CE
    NPawzipStyle::PositionChild(Panels[LastFocusedPanel], left, headerSize, xSize, ySize);
    #else
    Panels[LastFocusedPanel].Move(left, headerSize, xSize, ySize);
    #endif
  }
  #ifndef UNDER_CE
  ::RedrawWindow(hWnd, &redraw, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
  #endif
}
