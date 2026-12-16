// PasswordDialog.cpp

#include "StdAfx.h"

#include "PasswordDialog.h"

#ifdef Z7_LANG
#include "LangUtils.h"
#endif

#if defined(PAWZIP_GUI) && !defined(UNDER_CE)
#include <wincred.h>

#include "ComboDialog.h"
#include "ProgressDialog2.h"

namespace {

const wchar_t kPasswordBookPrefix[] = L"Pawzip/PasswordBook/";
const wchar_t kLegacyPasswordBookPrefix[] = L"Originium/PasswordBook/";

const wchar_t *BookText(const wchar_t *english, const wchar_t *chinese)
{
  return g_LangID.IsPrefixedBy(L"zh-") ? chinese : english;
}

void BookMessage(HWND owner, const wchar_t *message, UINT flags)
{
  ::MessageBoxW(owner, message, BookText(L"Password Book", L"密码本"), flags);
}

UString CredentialTarget(const UString &label, const wchar_t *prefix = kPasswordBookPrefix)
{
  UString target(prefix);
  target += label;
  return target;
}

void ListPasswordLabelsWithPrefix(UStringVector &labels, const wchar_t *prefix)
{
  UString pattern(prefix);
  const unsigned prefixLength = pattern.Len();
  pattern += L'*';
  DWORD count = 0;
  PCREDENTIALW *entries = NULL;
  if (!::CredEnumerateW(pattern, 0, &count, &entries))
    return;
  for (DWORD i = 0; i < count; ++i)
  {
    const UString label(entries[i]->TargetName + prefixLength);
    unsigned index = 0;
    for (; index < labels.Size(); ++index)
      if (labels[index].IsEqualTo_NoCase(label))
        break;
    if (index == labels.Size())
      labels.Add(label);
  }
  ::CredFree(entries);
}

void ListPasswordLabels(UStringVector &labels)
{
  ListPasswordLabelsWithPrefix(labels, kPasswordBookPrefix);
  ListPasswordLabelsWithPrefix(labels, kLegacyPasswordBookPrefix);
}

bool ReadCredential(const UString &label, PCREDENTIALW &credential)
{
  if (::CredReadW(CredentialTarget(label), CRED_TYPE_GENERIC, 0, &credential))
    return true;
  return ::GetLastError() == ERROR_NOT_FOUND
      && ::CredReadW(CredentialTarget(label, kLegacyPasswordBookPrefix), CRED_TYPE_GENERIC, 0, &credential);
}

bool ChoosePasswordLabel(HWND owner, UString &label, bool canCreate)
{
  CComboDialog dialog;
  dialog.Title = BookText(L"Password Book", L"密码本");
  dialog.Static = canCreate
      ? BookText(L"Select an entry or enter a new name.", L"选择条目或输入新名称。")
      : BookText(L"Select a saved entry.", L"选择已保存的条目。");
  ListPasswordLabels(dialog.Strings);
  if (!dialog.Strings.IsEmpty())
    dialog.Value = dialog.Strings[0];
  else if (!canCreate)
  {
    BookMessage(owner, BookText(L"The password book is empty.", L"密码本还没有条目。"), MB_OK | MB_ICONINFORMATION);
    return false;
  }
  if (dialog.Create(owner) != IDOK)
    return false;
  dialog.Value.Trim();
  if (dialog.Value.IsEmpty() || dialog.Value.Len() > 200)
  {
    BookMessage(owner, BookText(L"Enter a name of 1–200 characters.", L"请输入 1–200 个字符的名称。"),
        MB_OK | MB_ICONINFORMATION);
    return false;
  }
  label = dialog.Value;
  return true;
}

bool ReadBookPassword(const UString &label, UString &password)
{
  PCREDENTIALW credential = NULL;
  if (!ReadCredential(label, credential))
    return false;
  const unsigned size = credential->CredentialBlobSize;
  const bool valid = size != 0 && size % sizeof(wchar_t) == 0;
  if (valid)
    password.SetFrom((const wchar_t *)credential->CredentialBlob, size / sizeof(wchar_t));
  if (size != 0)
    ::SecureZeroMemory(credential->CredentialBlob, size);
  ::CredFree(credential);
  return valid;
}

bool WriteBookPassword(HWND window, const UString &label, const UString &password)
{
  UString target = CredentialTarget(label);
  const unsigned size = password.Len() * sizeof(wchar_t);
  if (size == 0 || size > CRED_MAX_CREDENTIAL_BLOB_SIZE)
  {
    BookMessage(window, BookText(L"Enter a non-empty password within the Windows credential size limit.",
        L"请输入非空密码，长度需符合 Windows 凭据限制。"), MB_OK | MB_ICONINFORMATION);
    return false;
  }
  PCREDENTIALW existing = NULL;
  if (ReadCredential(label, existing))
  {
    target = existing->TargetName;
    if (existing->CredentialBlobSize)
      ::SecureZeroMemory(existing->CredentialBlob, existing->CredentialBlobSize);
    ::CredFree(existing);
  }
  CREDENTIALW credential = {};
  credential.Type = CRED_TYPE_GENERIC;
  credential.TargetName = const_cast<wchar_t *>(target.Ptr());
  credential.CredentialBlobSize = size;
  credential.CredentialBlob = (BYTE *)password.Ptr();
  credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
  if (::CredWriteW(&credential, 0))
    return true;
  BookMessage(window, HResultToMessage(HRESULT_FROM_WIN32(::GetLastError())), MB_OK | MB_ICONERROR);
  return false;
}

UINT ChooseBookAction(HWND window, HWND button)
{
  HMENU menu = ::CreatePopupMenu();
  if (!menu)
    return 0;
  ::AppendMenuW(menu, MF_STRING, 1, BookText(L"Use a saved password…", L"使用已保存的密码…"));
  ::AppendMenuW(menu, MF_STRING, 2, BookText(L"Save the entered password…", L"保存已输入的密码…"));
  RECT bounds;
  ::GetWindowRect(button, &bounds);
  const UINT action = (UINT)::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY,
      bounds.left, bounds.bottom, 0, window, NULL);
  ::DestroyMenu(menu);
  return action;
}

class CPasswordBookDialog Z7_final: public NWindows::NControl::CModalDialog
{
  UString SelectedLabel()
  {
    const HWND list = GetItem(IDL_PASSWORD_BOOK);
    const LRESULT row = ::SendMessageW(list, LB_GETCURSEL, 0, 0);
    const LRESULT length = row == LB_ERR ? LB_ERR : ::SendMessageW(list, LB_GETTEXTLEN, row, 0);
    UString label;
    if (length > 0)
    {
      const LRESULT read = ::SendMessageW(list, LB_GETTEXT, row, (LPARAM)label.GetBuf((unsigned)length));
      label.ReleaseBuf_SetLen(read == LB_ERR ? 0 : (unsigned)read);
    }
    return label;
  }

  void UpdateActions()
  {
    const bool selected = ::SendMessageW(GetItem(IDL_PASSWORD_BOOK), LB_GETCURSEL, 0, 0) != LB_ERR;
    EnableItem(IDB_PASSWORD_BOOK_EDIT, selected);
    EnableItem(IDB_PASSWORD_BOOK_REMOVE, selected);
  }

  void RefreshEntries(const UString &selected)
  {
    const HWND list = GetItem(IDL_PASSWORD_BOOK);
    UStringVector labels;
    ListPasswordLabels(labels);
    ::SendMessageW(list, LB_RESETCONTENT, 0, 0);
    for (unsigned i = 0; i < labels.Size(); ++i)
      ::SendMessageW(list, LB_ADDSTRING, 0, (LPARAM)labels[i].Ptr());
    if (!labels.IsEmpty())
    {
      const LRESULT row = selected.IsEmpty() ? 0 :
          ::SendMessageW(list, LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)selected.Ptr());
      ::SendMessageW(list, LB_SETCURSEL, row == LB_ERR ? 0 : row, 0);
    }
    ShowItem_Bool(IDL_PASSWORD_BOOK, !labels.IsEmpty());
    ShowItem_Bool(IDT_PASSWORD_BOOK_EMPTY, labels.IsEmpty());
    UpdateActions();
  }

  void EditEntry(bool add)
  {
    UString label = SelectedLabel();
    if (add)
    {
      CComboDialog name;
      name.Title = BookText(L"Add password", L"添加密码");
      name.Static = BookText(L"Entry name", L"条目名称");
      if (name.Create(*this) != IDOK)
        return;
      label = name.Value;
      label.Trim();
      if (label.IsEmpty() || label.Len() > 200)
      {
        BookMessage(*this, BookText(L"Enter a name of 1–200 characters.", L"请输入 1–200 个字符的名称。"),
            MB_OK | MB_ICONINFORMATION);
        return;
      }
      if (::SendMessageW(GetItem(IDL_PASSWORD_BOOK), LB_FINDSTRINGEXACT,
          (WPARAM)-1, (LPARAM)label.Ptr()) != LB_ERR)
      {
        BookMessage(*this, BookText(L"That name already exists. Select it and choose Edit.",
            L"该名称已存在。请选择该条目并点击「编辑」。"), MB_OK | MB_ICONINFORMATION);
        return;
      }
    }
    else if (label.IsEmpty())
      return;

    CPasswordDialog password;
    password.OfferPasswordBook = false;
    if (!add && !ReadBookPassword(label, password.Password))
    {
      BookMessage(*this, BookText(L"The saved password is unavailable.", L"无法读取已保存的密码。"),
          MB_OK | MB_ICONERROR);
      RefreshEntries(label);
      return;
    }
    const bool saved = password.Create(*this) == IDOK && WriteBookPassword(*this, label, password.Password);
    password.Password.Wipe_and_Empty();
    if (saved)
    {
      RefreshEntries(label);
      SendMsg_NextDlgCtl_CtlId(IDL_PASSWORD_BOOK);
    }
  }

  void RemoveEntry()
  {
    const UString label = SelectedLabel();
    if (label.IsEmpty())
      return;
    UString question = BookText(L"Remove this saved password?", L"删除这条已保存的密码？");
    question += L"\n\n";
    question += label;
    if (::MessageBoxW(*this, question, BookText(L"Password Book", L"密码本"),
        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
      return;
    if (!::CredDeleteW(CredentialTarget(label), CRED_TYPE_GENERIC, 0)
        && (::GetLastError() != ERROR_NOT_FOUND
            || !::CredDeleteW(CredentialTarget(label, kLegacyPasswordBookPrefix), CRED_TYPE_GENERIC, 0)))
      BookMessage(*this, HResultToMessage(HRESULT_FROM_WIN32(::GetLastError())), MB_OK | MB_ICONERROR);
    RefreshEntries(UString());
    SendMsg_NextDlgCtl_CtlId(::IsWindowVisible(GetItem(IDL_PASSWORD_BOOK)) ? IDL_PASSWORD_BOOK : IDB_PASSWORD_BOOK_ADD);
  }

  bool OnInit() Z7_override
  {
    SetText(BookText(L"Password Book", L"密码本"));
    SetItemText(IDT_PASSWORD_BOOK_EMPTY, BookText(L"No saved passwords", L"还没有保存的密码"));
    SetItemText(IDB_PASSWORD_BOOK_ADD, BookText(L"&Add…", L"添加(&A)…"));
    SetItemText(IDB_PASSWORD_BOOK_EDIT, BookText(L"&Edit…", L"编辑(&E)…"));
    SetItemText(IDB_PASSWORD_BOOK_REMOVE, BookText(L"&Remove…", L"删除(&R)…"));
    SetItemText(IDCANCEL, BookText(L"Close", L"关闭"));
    ::SetPropW(GetItem(IDB_PASSWORD_BOOK_ADD), L"PawzipPrimaryAction", (HANDLE)1);
    ::SetPropW(GetItem(IDB_PASSWORD_BOOK_REMOVE), L"PawzipDangerText", (HANDLE)1);
    RefreshEntries(UString());
    return CModalDialog::OnInit();
  }

  bool OnCommand(unsigned code, unsigned id, LPARAM param) Z7_override
  {
    if (id == IDL_PASSWORD_BOOK)
    {
      if (code == LBN_DBLCLK)
        EditEntry(false);
      else if (code == LBN_SELCHANGE)
        UpdateActions();
      return true;
    }
    return CModalDialog::OnCommand(code, id, param);
  }

  bool OnButtonClicked(unsigned id, HWND button) Z7_override
  {
    switch (id)
    {
      case IDB_PASSWORD_BOOK_ADD: EditEntry(true); return true;
      case IDB_PASSWORD_BOOK_EDIT: EditEntry(false); return true;
      case IDB_PASSWORD_BOOK_REMOVE: RemoveEntry(); return true;
    }
    return CModalDialog::OnButtonClicked(id, button);
  }
};
} // namespace

void ManagePasswordBook(HWND window)
{
  CPasswordBookDialog dialog;
  dialog.Create(IDD_PASSWORD_BOOK, window);
}
#endif

#ifdef Z7_LANG
static const UInt32 kLangIDs[] =
{
  IDT_PASSWORD_ENTER,
  IDX_PASSWORD_SHOW
};
#endif

void CPasswordDialog::ReadControls()
{
  _passwordEdit.GetText(Password);
  ShowPassword = IsButtonCheckedBool(IDX_PASSWORD_SHOW);
}

void CPasswordDialog::SetTextSpec()
{
  _passwordEdit.SetPasswordChar(ShowPassword ? 0: TEXT('*'));
  _passwordEdit.SetText(Password);
}

bool CPasswordDialog::OnInit()
{
  #ifdef Z7_LANG
  LangSetWindowText(*this, IDD_PASSWORD);
  LangSetDlgItems(*this, kLangIDs, Z7_ARRAY_SIZE(kLangIDs));
  #endif
  _passwordEdit.Attach(GetItem(IDE_PASSWORD_PASSWORD));
  #if defined(PAWZIP_GUI) && !defined(UNDER_CE)
  const HWND bookButton = GetItem(IDB_PASSWORD_BOOK);
  ::SetWindowTextW(bookButton, BookText(L"Password Book…", L"密码本…"));
  ::ShowWindow(bookButton, OfferPasswordBook ? SW_SHOW : SW_HIDE);
  #endif
  CheckButton(IDX_PASSWORD_SHOW, ShowPassword);
  SetTextSpec();
  return CModalDialog::OnInit();
}

bool CPasswordDialog::OnButtonClicked(unsigned buttonID, HWND buttonHWND)
{
  #if defined(PAWZIP_GUI) && !defined(UNDER_CE)
  if (buttonID == IDB_PASSWORD_BOOK && OfferPasswordBook)
  {
    const UINT action = ChooseBookAction(*this, buttonHWND);
    if (!action)
      return true;
    UString label;
    if (action == 2)
    {
      ReadControls();
      if (Password.IsEmpty())
      {
        BookMessage(*this, BookText(L"Enter the password to save first.", L"请先输入要保存的密码。"),
            MB_OK | MB_ICONINFORMATION);
        return true;
      }
      if (ChoosePasswordLabel(*this, label, true))
      {
        const UString target = CredentialTarget(label);
        PCREDENTIALW existing = NULL;
        const bool exists = ::CredReadW(target, CRED_TYPE_GENERIC, 0, &existing) != FALSE;
        if (existing)
        {
          if (existing->CredentialBlobSize)
            ::SecureZeroMemory(existing->CredentialBlob, existing->CredentialBlobSize);
          ::CredFree(existing);
        }
        if (!exists || ::MessageBoxW(*this,
            BookText(L"Replace the saved password for this entry?", L"确定替换此条目已保存的密码吗？"),
            BookText(L"Password Book", L"密码本"), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
          WriteBookPassword(*this, label, Password);
      }
      return true;
    }
    if (ChoosePasswordLabel(*this, label, false))
    {
      if (ReadBookPassword(label, Password))
      {
        ShowPassword = false;
        CheckButton(IDX_PASSWORD_SHOW, false);
        SetTextSpec();
        ::SetFocus(_passwordEdit);
      }
      else
        BookMessage(*this, BookText(L"Could not read the selected entry.", L"无法读取所选条目。"), MB_OK | MB_ICONERROR);
    }
    return true;
  }
  #endif
  if (buttonID == IDX_PASSWORD_SHOW)
  {
    ReadControls();
    SetTextSpec();
    return true;
  }
  return CDialog::OnButtonClicked(buttonID, buttonHWND);
}

void CPasswordDialog::OnOK()
{
  ReadControls();
  CModalDialog::OnOK();
}
