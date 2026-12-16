// PanelOperations.cpp

#include "StdAfx.h"
#include "../Common/ProductName.h"

#include "../../../Common/DynamicBuffer.h"
#include "../../../Common/StringConvert.h"
#include "../../../Common/Wildcard.h"

#include "../../../Windows/COM.h"
#include "../../../Windows/FileName.h"
#include "../../../Windows/PropVariant.h"

#include "ComboDialog.h"

#include "FSFolder.h"
#include "FormatUtils.h"
#include "LangUtils.h"
#include "Panel.h"
#include "UpdateCallback100.h"

#include "resource.h"

using namespace NWindows;
using namespace NFile;
using namespace NName;

#ifndef _UNICODE
extern bool g_IsNT;
#endif

#ifndef UNDER_CE
static bool SameArchiveVersion(const BY_HANDLE_FILE_INFORMATION &a, const BY_HANDLE_FILE_INFORMATION &b)
{
  return a.dwVolumeSerialNumber == b.dwVolumeSerialNumber
      && a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow
      && a.nFileSizeHigh == b.nFileSizeHigh && a.nFileSizeLow == b.nFileSizeLow
      && ::CompareFileTime(&a.ftLastWriteTime, &b.ftLastWriteTime) == 0;
}

CArchiveUndoCapture::CArchiveUndoCapture(CPanel &panel, bool enabled): _panel(panel)
{
  if (!enabled || !panel.IsArcFolder() || panel._parentFolders.Size() != 1)
    return;
  const UString path = fs2us(panel._parentFolders[0].FilePath);
  if (path.IsEmpty())
    return;
  const HANDLE sourceHandle = ::CreateFileW(path, GENERIC_READ, FILE_SHARE_READ,
      NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
  if (sourceHandle == INVALID_HANDLE_VALUE)
    return;
  CHandle source;
  source.Attach(sourceHandle);
  const UInt32 maxUndoBytes = 128u << 20;
  if (!::GetFileInformationByHandle(source, &_before) || _before.nFileSizeHigh || _before.nFileSizeLow > maxUndoBytes
      || (_before.dwFileAttributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_REPARSE_POINT)))
    return;

  std::unique_ptr<CArchiveUndo> candidate(new CArchiveUndo);
  NIO::COutFile reservation;
  if (!candidate->Snapshot.CreateRandomInTempFolder(FTEXT("PawzipUndo"), &reservation) || !reservation.Close()
      || !::CopyFileW(path, fs2us(candidate->Snapshot.GetPath()), FALSE))
    return;
  candidate->Path = path;
  _backup.reset(candidate.release());
}

void CArchiveUndoCapture::Commit(HRESULT result)
{
  if (result != S_OK || !_backup.get()
      || !NIO::CFileBase::GetFileInformation(us2fs(_backup->Path), &_backup->Version)
      || SameArchiveVersion(_before, _backup->Version))
    return;
  _panel.ArchiveUndo.reset(_backup.release());
}

void CPanel::UndoArchiveEdit()
{
  CDisableTimerProcessing disableTimerProcessing(*this);
  const CArchiveUndo *undo = ArchiveUndo.get();
  const bool chinese = g_LangID.IsPrefixedBy(L"zh-");
  if (!undo || _parentFolders.Size() != 1
      || !undo->Path.IsEqualTo_NoCase(fs2us(_parentFolders[0].FilePath)))
  {
    MessageBox_Error(chinese ? L"当前压缩包没有可撤销的编辑。" : L"No edit can be undone in this archive.");
    return;
  }
  const HANDLE archiveHandle = ::CreateFileW(undo->Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
      NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
  CHandle guard;
  if (archiveHandle != INVALID_HANDLE_VALUE)
    guard.Attach(archiveHandle);
  BY_HANDLE_FILE_INFORMATION version;
  if (!guard.IsCreated() || !::GetFileInformationByHandle(guard, &version)
      || !SameArchiveVersion(version, undo->Version))
  {
    MessageBox_Error(chinese ? L"压缩包已被其他操作修改，无法撤销。" :
        L"The archive has changed since the edit. Undo is unavailable.");
    return;
  }

  const UString root = undo->Path;
  const FString prefix = us2fs(root.Left((unsigned)(root.ReverseFind_PathSepar() + 1)) + L".pawzip-undo-");
  NDir::CTempFile staging;
  NIO::COutFile reservation;
  if (!staging.Create(prefix, &reservation) || !reservation.Close()
      || !::CopyFileW(fs2us(undo->Snapshot.GetPath()), fs2us(staging.GetPath()), FALSE))
  {
    MessageBox_Error_HRESULT(HRESULT_FROM_WIN32(::GetLastError()));
    return;
  }
  const UString previousFolder = _currentFolderPrefix;
  CloseOpenFolders();
  const bool replaced = ::ReplaceFileW(root, fs2us(staging.GetPath()), NULL, 0, NULL, NULL) != FALSE;
  const DWORD error = replaced ? 0 : ::GetLastError();
  guard.Close();

  if (replaced)
    ArchiveUndo.reset();
  if (BindToPathAndRefresh(previousFolder) != S_OK)
    BindToPathAndRefresh(root);
  if (error)
    MessageBox_Error_HRESULT(HRESULT_FROM_WIN32(error));
}

static UString ArchiveFolderAt(const UString &archive, const UString &other, const UString &folder)
{
  if (folder.Len() >= archive.Len()
      && ::CompareStringOrdinal(folder, (int)archive.Len(), archive, (int)archive.Len(), TRUE) == CSTR_EQUAL)
    return other + UString(folder.Ptr(archive.Len()));
  return other;
}

void CPanel::StartArchiveEdit()
{
  const bool chinese = g_LangID.IsPrefixedBy(L"zh-");
  if (ArchiveEdit)
  {
    const HRESULT result = BindToPathAndRefresh(ArchiveEdit->Working);
    if (result != S_OK && result != E_ABORT)
      MessageBox_Error_HRESULT(result);
    return;
  }

  if (!IsArcFolder() || _parentFolders.Size() != 1 || !DoesItSupportOperations()
      || IsThereReadOnlyFolder() || _parentFolders[0].FilePath.IsEmpty())
  {
    MessageBox_Error(chinese ? L"请先打开可编辑的顶层压缩包。" : L"Open a writable top-level archive first.");
    return;
  }

  CDisableTimerProcessing disableTimerProcessing(*this);
  std::unique_ptr<CArchiveEditSession> session(new CArchiveEditSession);
  session->Original = fs2us(_parentFolders[0].FilePath);
  const HANDLE source = ::CreateFileW(session->Original, GENERIC_READ, FILE_SHARE_READ,
      NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
  CHandle guard;
  if (source != INVALID_HANDLE_VALUE)
    guard.Attach(source);
  if (!guard.IsCreated() || !::GetFileInformationByHandle(guard, &session->OriginalVersion)
      || (session->OriginalVersion.dwFileAttributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_REPARSE_POINT)))
  {
    MessageBox_Error(chinese ? L"无法读取可编辑的原压缩包。" : L"The original archive could not be opened for editing.");
    return;
  }

  if (!session->Directory.Create(FTEXT("PawzipEdit")))
  {
    MessageBox_Error_HRESULT(HRESULT_FROM_WIN32(::GetLastError()));
    return;
  }
  session->Working = fs2us(session->Directory.GetPath());
  session->Working.Add_PathSepar();
  session->Working += session->Original.Ptr((unsigned)(session->Original.ReverseFind_PathSepar() + 1));
  if (!::CopyFileW(session->Original, session->Working, TRUE)
      || !NIO::CFileBase::GetFileInformation(us2fs(session->Working), &session->WorkingVersion))
  {
    MessageBox_Error_HRESULT(HRESULT_FROM_WIN32(::GetLastError()));
    return;
  }
  guard.Close();

  const UString previous = _currentFolderPrefix;
  const UString workingFolder = ArchiveFolderAt(session->Original, session->Working, previous);
  const HRESULT result = BindToPathAndRefresh(workingFolder);
  if (result != S_OK || _parentFolders.IsEmpty()
      || !session->Working.IsEqualTo_NoCase(fs2us(_parentFolders[0].FilePath)))
  {
    BindToPathAndRefresh(previous);
    if (result != E_ABORT)
      MessageBox_Error(chinese ? L"无法打开用于编辑的副本。" : L"The working copy could not be opened.");
    return;
  }
  ArchiveEdit.reset(session.release());
}

bool CPanel::ArchiveEditChanged() const
{
  if (!ArchiveEdit)
    return false;
  if (!_parentFolders.IsEmpty() && ArchiveEdit->Working.IsEqualTo_NoCase(fs2us(_parentFolders[0].FilePath)))
  {
    for (unsigned i = 1; i < _parentFolders.Size(); ++i)
    {
      const CFolderLink &nested = _parentFolders[i];
      NFind::CFileInfo info;
      if (!nested.FilePath.IsEmpty() && info.Find(nested.FilePath) && nested.WasChanged_from_FolderLink(info))
        return true;
    }
  }
  BY_HANDLE_FILE_INFORMATION version;
  return !NIO::CFileBase::GetFileInformation(us2fs(ArchiveEdit->Working), &version)
      || !SameArchiveVersion(version, ArchiveEdit->WorkingVersion);
}

bool CPanel::FinishArchiveEdit(bool save)
{
  if (!ArchiveEdit)
    return true;

  CDisableTimerProcessing disableTimerProcessing(*this);
  const CArchiveEditSession &session = *ArchiveEdit;
  const bool workingOpen = !_parentFolders.IsEmpty()
      && session.Working.IsEqualTo_NoCase(fs2us(_parentFolders[0].FilePath));
  const UString previousFolder = _currentFolderPrefix;
  if (save && workingOpen && _parentFolders.Size() > 1)
  {
    while (_parentFolders.Size() > 1)
      CloseOneLevel();
    RefreshListCtrl();
  }
  if (save && ArchiveEditChanged())
  {
    CHandle original;
    const HANDLE source = ::CreateFileW(session.Original, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
        NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (source != INVALID_HANDLE_VALUE)
      original.Attach(source);
    BY_HANDLE_FILE_INFORMATION version;
    if (!original.IsCreated() || !::GetFileInformationByHandle(original, &version)
        || !SameArchiveVersion(version, session.OriginalVersion))
    {
      MessageBox_Error(g_LangID.IsPrefixedBy(L"zh-") ? L"原压缩包已更改，无法保存编辑副本。"
          : L"The original archive has changed. The working copy could not be saved.");
      return false;
    }
    CHandle working;
    const HANDLE snapshot = ::CreateFileW(session.Working, GENERIC_READ, FILE_SHARE_READ,
        NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (snapshot == INVALID_HANDLE_VALUE)
    {
      MessageBox_Error_HRESULT(HRESULT_FROM_WIN32(::GetLastError()));
      return false;
    }
    working.Attach(snapshot);
    const FString prefix = us2fs(session.Original.Left((unsigned)(session.Original.ReverseFind_PathSepar() + 1))
        + L".pawzip-save-");
    NDir::CTempFile staging;
    NIO::COutFile reservation;
    if (!staging.Create(prefix, &reservation) || !reservation.Close()
        || !::CopyFileW(session.Working, fs2us(staging.GetPath()), FALSE)
        || !::ReplaceFileW(session.Original, fs2us(staging.GetPath()), NULL, 0, NULL, NULL))
    {
      MessageBox_Error_HRESULT(HRESULT_FROM_WIN32(::GetLastError()));
      return false;
    }
  }
  if (workingOpen)
  {
    const UString root = session.Original;
    const UString target = ArchiveFolderAt(session.Working, root, previousFolder);
    CloseOpenFolders(false);
    if (BindToPathAndRefresh(target) != S_OK)
      BindToPathAndRefresh(root);
  }
  else if (IsFSFolder())
  {
    UString workingDirectory = fs2us(session.Directory.GetPath());
    NormalizeDirPathPrefix(workingDirectory);
    const UString path = GetFsPath();
    if (path.Len() >= workingDirectory.Len()
        && ::CompareStringOrdinal(path, (int)workingDirectory.Len(), workingDirectory,
            (int)workingDirectory.Len(), TRUE) == CSTR_EQUAL)
      BindToPathAndRefresh(session.Original);
  }
  if (ArchiveUndo && ArchiveUndo->Path.IsEqualTo_NoCase(session.Working))
    ArchiveUndo.reset();
  ArchiveEdit.reset();
  return true;
}
#endif

enum EFolderOpType
{
  FOLDER_TYPE_CREATE_FOLDER = 0,
  FOLDER_TYPE_DELETE = 1,
  FOLDER_TYPE_RENAME = 2
};

class CThreadFolderOperations: public CProgressThreadVirt
{
  HRESULT ProcessVirt() Z7_override;
public:
  EFolderOpType OpType;
  UString Name;
  UInt32 Index;
  CRecordVector<UInt32> Indices;

  CMyComPtr<IFolderOperations> FolderOperations;
  CMyComPtr<IProgress> UpdateCallback;
  CUpdateCallback100Imp *UpdateCallbackSpec;
  
  CThreadFolderOperations(EFolderOpType opType): OpType(opType) {}
  HRESULT DoOperation(CPanel &panel, const UString &progressTitle, const UString &titleError);
};
  
HRESULT CThreadFolderOperations::ProcessVirt()
{
  NCOM::CComInitializer comInitializer;
  switch ((int)OpType)
  {
    case FOLDER_TYPE_CREATE_FOLDER:
      return FolderOperations->CreateFolder(Name, UpdateCallback);
    case FOLDER_TYPE_DELETE:
      return FolderOperations->Delete(Indices.ConstData(), Indices.Size(), UpdateCallback);
    case FOLDER_TYPE_RENAME:
      return FolderOperations->Rename(Index, Name, UpdateCallback);
    default:
      return E_FAIL;
  }
}


HRESULT CThreadFolderOperations::DoOperation(CPanel &panel, const UString &progressTitle, const UString &titleError)
{
  UpdateCallbackSpec = new CUpdateCallback100Imp;
  UpdateCallback = UpdateCallbackSpec;
  UpdateCallbackSpec->ProgressDialog = this;

  WaitMode = true;
  Sync.FinalMessage.ErrorMessage.Title = titleError;

  UpdateCallbackSpec->Init();

  if (!panel._parentFolders.IsEmpty())
  {
    const CFolderLink &fl = panel._parentFolders.Back();
    UpdateCallbackSpec->PasswordIsDefined = fl.UsePassword;
    UpdateCallbackSpec->Password = fl.Password;
  }

  MainWindow = panel._mainWindow; // panel.GetParent()
  MainTitle = Z7_UI_PRODUCT_NAME; // LangString(IDS_APP_TITLE);
  MainAddTitle = progressTitle + L' ';

  #ifndef UNDER_CE
  CArchiveUndoCapture undo(panel);
  #endif
  RINOK(Create(progressTitle, MainWindow))
  #ifndef UNDER_CE
  undo.Commit(Result);
  #endif
  return Result;
}

#ifndef _UNICODE
typedef int (WINAPI * Func_SHFileOperationW)(LPSHFILEOPSTRUCTW lpFileOp);
#endif

/*
void CPanel::MessageBoxErrorForUpdate(HRESULT errorCode, UINT resourceID)
{
  if (errorCode == E_NOINTERFACE)
    MessageBox_Error_UnsupportOperation();
  else
    MessageBox_Error_HRESULT_Caption(errorCode, LangString(resourceID));
}
*/

void CPanel::DeleteItems(bool NON_CE_VAR(toRecycleBin))
{
  CDisableTimerProcessing disableTimerProcessing(*this);
  CRecordVector<UInt32> indices;
  Get_ItemIndices_Operated(indices);
  if (indices.IsEmpty())
    return;
  CSelectedState state;
  SaveSelectedState(state);

  #ifndef UNDER_CE
  // WM6 / SHFileOperationW doesn't ask user! So we use internal delete
  if (IsFSFolder() && toRecycleBin)
  {
    bool useInternalDelete = false;
    #ifndef _UNICODE
    if (!g_IsNT)
    {
      CDynamicBuffer<CHAR> buffer;
      FOR_VECTOR (i, indices)
      {
        const AString path (GetSystemString(GetItemFullPath(indices[i])));
        buffer.AddData(path, path.Len() + 1);
      }
      *buffer.GetCurPtrAndGrow(1) = 0;
      SHFILEOPSTRUCTA fo;
      fo.hwnd = GetParent();
      fo.wFunc = FO_DELETE;
      fo.pFrom = (const CHAR *)buffer;
      fo.pTo = NULL;
      fo.fFlags = 0;
      if (toRecycleBin)
        fo.fFlags |= FOF_ALLOWUNDO;
      // fo.fFlags |= FOF_NOCONFIRMATION;
      // fo.fFlags |= FOF_NOERRORUI;
      // fo.fFlags |= FOF_SILENT;
      // fo.fFlags |= FOF_WANTNUKEWARNING;
      fo.fAnyOperationsAborted = FALSE;
      fo.hNameMappings = NULL;
      fo.lpszProgressTitle = NULL;
      /* int res = */ ::SHFileOperationA(&fo);
    }
    else
    #endif
    {
      CDynamicBuffer<WCHAR> buffer;
      unsigned maxLen = 0;
      const UString prefix = GetFsPath();
      FOR_VECTOR (i, indices)
      {
        // L"\\\\?\\") doesn't work here.
        const UString path = prefix + GetItemRelPath2(indices[i]);
        if (path.Len() > maxLen)
          maxLen = path.Len();
        buffer.AddData(path, path.Len() + 1);
      }
      *buffer.GetCurPtrAndGrow(1) = 0;
      if (maxLen >= MAX_PATH)
      {
        if (toRecycleBin)
        {
          MessageBox_Error_LangID(IDS_ERROR_LONG_PATH_TO_RECYCLE);
          return;
        }
        useInternalDelete = true;
      }
      else
      {
        SHFILEOPSTRUCTW fo;
        fo.hwnd = GetParent();
        fo.wFunc = FO_DELETE;
        fo.pFrom = (const WCHAR *)buffer;
        fo.pTo = NULL;
        fo.fFlags = 0;
        if (toRecycleBin)
          fo.fFlags |= FOF_ALLOWUNDO;
        fo.fAnyOperationsAborted = FALSE;
        fo.hNameMappings = NULL;
        fo.lpszProgressTitle = NULL;
        // int res;
        #ifdef _UNICODE
        /* res = */ ::SHFileOperationW(&fo);
        #else
Z7_DIAGNOSTIC_IGNORE_CAST_FUNCTION
        const
        Func_SHFileOperationW
           f_SHFileOperationW = Z7_GET_PROC_ADDRESS(
        Func_SHFileOperationW, ::GetModuleHandleW(L"shell32.dll"),
            "SHFileOperationW");
        if (!f_SHFileOperationW)
          return;
        /* res = */ f_SHFileOperationW(&fo);
        #endif
      }
    }
    /*
    if (fo.fAnyOperationsAborted)
      MessageBox_Error_HRESULT_Caption(result, LangString(IDS_ERROR_DELETING));
    */
    if (!useInternalDelete)
    {
      RefreshListCtrl(state);
      return;
    }
  }
  #endif
 
  // DeleteItemsInternal

  if (!CheckBeforeUpdate(IDS_ERROR_DELETING))
    return;

  UInt32 titleID, messageID;
  UString messageParam;
  if (indices.Size() == 1)
  {
    const unsigned index = indices[0];
    messageParam = GetItemRelPath2(index);
    if (IsItem_Folder(index))
    {
      titleID = IDS_CONFIRM_FOLDER_DELETE;
      messageID = IDS_WANT_TO_DELETE_FOLDER;
    }
    else
    {
      titleID = IDS_CONFIRM_FILE_DELETE;
      messageID = IDS_WANT_TO_DELETE_FILE;
    }
  }
  else
  {
    titleID = IDS_CONFIRM_ITEMS_DELETE;
    messageID = IDS_WANT_TO_DELETE_ITEMS;
    messageParam = NumberToString(indices.Size());
  }
  if (::MessageBoxW(GetParent(), MyFormatNew(messageID, messageParam), LangString(titleID),
      MB_YESNOCANCEL | MB_ICONQUESTION) != IDYES)
    return;

  CDisableNotify disableNotify(*this);
  {
    CThreadFolderOperations op(FOLDER_TYPE_DELETE);
    op.FolderOperations = _folderOperations;
    op.Indices = indices;
    op.DoOperation(*this,
        LangString(IDS_DELETING),
        LangString(IDS_ERROR_DELETING));
  }
  RefreshTitleAlways();
  RefreshListCtrl(state);
}

BOOL CPanel::OnBeginLabelEdit(LV_DISPINFOW * lpnmh)
{
  const unsigned realIndex = GetRealIndex(lpnmh->item);
  if (realIndex == kParentIndex)
    return TRUE;
  if (IsThereReadOnlyFolder())
    return TRUE;
  return FALSE;
}

static bool IsCorrectFsName(const UString &name)
{
  const UString lastPart = name.Ptr((unsigned)(name.ReverseFind_PathSepar() + 1));
  return
      !lastPart.IsEqualTo(".") &&
      !lastPart.IsEqualTo("..");
}

bool CorrectFsPath(const UString &relBase, const UString &path, UString &result);

bool CPanel::CorrectFsPath(const UString &path2, UString &result)
{
  return ::CorrectFsPath(GetFsPath(), path2, result);
}

BOOL CPanel::OnEndLabelEdit(LV_DISPINFOW * lpnmh)
{
  if (lpnmh->item.pszText == NULL)
    return FALSE;
  CDisableTimerProcessing disableTimerProcessing2(*this);

  if (!CheckBeforeUpdate(IDS_ERROR_RENAMING))
    return FALSE;

  UString newName = lpnmh->item.pszText;
  if (!IsCorrectFsName(newName))
  {
    MessageBox_Error_HRESULT(E_INVALIDARG);
    return FALSE;
  }

  if (IsFSFolder())
  {
    UString correctName;
    if (!CorrectFsPath(newName, correctName))
    {
      MessageBox_Error_HRESULT(E_INVALIDARG);
      return FALSE;
    }
    newName = correctName;
  }

  SaveSelectedState(_selectedState);

  const unsigned realIndex = GetRealIndex(lpnmh->item);
  if (realIndex == kParentIndex)
    return FALSE;
  const UString prefix = GetItemPrefix(realIndex);
  const UString oldName = GetItemName(realIndex);

  CDisableNotify disableNotify(*this);
  {
    CThreadFolderOperations op(FOLDER_TYPE_RENAME);
    op.FolderOperations = _folderOperations;
    op.Index = realIndex;
    op.Name = newName;
    const HRESULT res = op.DoOperation(*this,
        LangString(IDS_RENAMING),
        LangString(IDS_ERROR_RENAMING));
    // fixed in 9.26: we refresh list even after errors
    // (it's more safe, since error can be at different stages, so list can be incorrect).
    if (res == S_OK)
      _selectedState.FocusedName = prefix + newName;
    else
    {
      _selectedState.FocusedName = prefix + oldName;
      // return FALSE;
    }
  }

  // Can't use RefreshListCtrl here.
  // RefreshListCtrlSaveFocused();
  _selectedState.FocusedName_Defined = true;
  _selectedState.SelectFocused = true;

  // We need clear all items to disable GetText before Reload:
  // number of items can change.
  // DeleteListItems();
  // But seems it can still call GetText (maybe for current item)
  // so we can't delete items.

  _dontShowMode = true;

  PostMsg(kReLoadMessage);
  return TRUE;
}

bool Dlg_CreateFolder(HWND wnd, UString &destName);

void CPanel::CreateFolder()
{
  if (IsHashFolder())
    return;

  if (!CheckBeforeUpdate(IDS_CREATE_FOLDER_ERROR))
    return;

  CDisableTimerProcessing disableTimerProcessing2(*this);
  CSelectedState state;
  SaveSelectedState(state);

  UString newName;
  if (!Dlg_CreateFolder(GetParent(), newName))
    return;
  
  if (!IsCorrectFsName(newName))
  {
    MessageBox_Error_HRESULT(E_INVALIDARG);
    return;
  }

  if (IsFSFolder())
  {
    UString correctName;
    if (!CorrectFsPath(newName, correctName))
    {
      MessageBox_Error_HRESULT(E_INVALIDARG);
      return;
    }
    newName = correctName;
  }
  
  HRESULT res;
  CDisableNotify disableNotify(*this);
  {
    CThreadFolderOperations op(FOLDER_TYPE_CREATE_FOLDER);
    op.FolderOperations = _folderOperations;
    op.Name = newName;
    res = op.DoOperation(*this,
        LangString(IDS_CREATE_FOLDER),
        LangString(IDS_CREATE_FOLDER_ERROR));
    /*
    // fixed for 9.26: we must refresh always
    if (res != S_OK)
      return;
    */
  }
  if (res == S_OK)
  {
    int pos = newName.Find(WCHAR_PATH_SEPARATOR);
    if (pos >= 0)
      newName.DeleteFrom((unsigned)(pos));
    if (!_mySelectMode)
      state.SelectedNames.Clear();
    state.FocusedName = newName;
    state.FocusedName_Defined = true;
    state.SelectFocused = true;
  }
  RefreshTitleAlways();
  RefreshListCtrl(state);
}

void CPanel::CreateFile()
{
  if (IsHashFolder())
    return;

  if (!CheckBeforeUpdate(IDS_CREATE_FILE_ERROR))
    return;

  CDisableTimerProcessing disableTimerProcessing2(*this);
  CSelectedState state;
  SaveSelectedState(state);
  CComboDialog dlg;
  LangString(IDS_CREATE_FILE, dlg.Title);
  LangString(IDS_CREATE_FILE_NAME, dlg.Static);
  LangString(IDS_CREATE_FILE_DEFAULT_NAME, dlg.Value);

  if (dlg.Create(GetParent()) != IDOK)
    return;

  CDisableNotify disableNotify(*this);
  
  UString newName = dlg.Value;

  if (IsFSFolder())
  {
    UString correctName;
    if (!CorrectFsPath(newName, correctName))
    {
      MessageBox_Error_HRESULT(E_INVALIDARG);
      return;
    }
    newName = correctName;
  }

  const HRESULT result = _folderOperations->CreateFile(newName, NULL);
  if (result != S_OK)
  {
    MessageBox_Error_HRESULT_Caption(result, LangString(IDS_CREATE_FILE_ERROR));
    // MessageBoxErrorForUpdate(result, IDS_CREATE_FILE_ERROR);
    return;
  }
  const int pos = newName.Find(WCHAR_PATH_SEPARATOR);
  if (pos >= 0)
    newName.DeleteFrom((unsigned)pos);
  if (!_mySelectMode)
    state.SelectedNames.Clear();
  state.FocusedName = newName;
  state.FocusedName_Defined = true;
  state.SelectFocused = true;
  RefreshListCtrl(state);
}

void CPanel::RenameFile()
{
  if (!CheckBeforeUpdate(IDS_ERROR_RENAMING))
    return;
  int index = _listView.GetFocusedItem();
  if (index >= 0)
    _listView.EditLabel(index);
}

void CPanel::ChangeComment()
{
  if (IsHashFolder())
    return;
  if (!CheckBeforeUpdate(IDS_COMMENT))
    return;
  CDisableTimerProcessing disableTimerProcessing2(*this);
  const int index = _listView.GetFocusedItem();
  if (index < 0)
    return;
  const unsigned realIndex = GetRealItemIndex(index);
  if (realIndex == kParentIndex)
    return;
  CSelectedState state;
  SaveSelectedState(state);
  UString comment;
  {
    NCOM::CPropVariant propVariant;
    if (_folder->GetProperty(realIndex, kpidComment, &propVariant) != S_OK)
      return;
    if (propVariant.vt == VT_BSTR)
      comment = propVariant.bstrVal;
    else if (propVariant.vt != VT_EMPTY)
      return;
  }
  const UString name = GetItemRelPath2(realIndex);
  CComboDialog dlg;
  dlg.Title = name;
  dlg.Title += " : ";
  AddLangString(dlg.Title, IDS_COMMENT);
  dlg.Value = comment;
  LangString(IDS_COMMENT2, dlg.Static);
  if (dlg.Create(GetParent()) != IDOK)
    return;
  NCOM::CPropVariant propVariant (dlg.Value);

  CDisableNotify disableNotify(*this);
  const HRESULT result = _folderOperations->SetProperty(realIndex, kpidComment, &propVariant, NULL);
  if (result != S_OK)
  {
    if (result == E_NOINTERFACE)
      MessageBox_Error_UnsupportOperation();
    else
      MessageBox_Error_HRESULT_Caption(result, L"Set Comment Error");
  }
  RefreshListCtrl(state);
}
