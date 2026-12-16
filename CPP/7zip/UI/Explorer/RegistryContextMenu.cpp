// RegistryContextMenu.cpp

#include "StdAfx.h"

#include "../../../Common/StringConvert.h"

#include "../../../Windows/Registry.h"

#include "RegistryContextMenu.h"
#include "ShellIdentity.h"

using namespace NWindows;
using namespace NRegistry;

#ifndef UNDER_CE

// does extension can work, if Approved is removed ?
// CLISID (and Approved ?) items are separated for 32-bit and 64-bit code.
// shellex items shared by 32-bit and 64-bit code?

#define k_Clsid_A Z7_SHELL_CLSID

static LPCTSTR const k_Clsid = TEXT(k_Clsid_A);
static LPCTSTR const k_ShellExtName = TEXT(Z7_UI_PRODUCT_NAME) TEXT(" Shell Extension");

static LPCTSTR const k_Approved = TEXT("Software\\Microsoft\\Windows\\CurrentVersion\\Shell Extensions\\Approved");
static LPCTSTR const k_Inproc = TEXT("InprocServer32");

static LPCSTR const k_KeyPostfix_ContextMenu = "\\shellex\\ContextMenuHandlers\\" Z7_UI_PRODUCT_NAME;
static LPCSTR const k_KeyPostfix_DragDrop    = "\\shellex\\DragDropHandlers\\" Z7_UI_PRODUCT_NAME;

static LPCSTR const k_KeyName_File      = "*";
static LPCSTR const k_KeyName_Folder    = "Folder";
static LPCSTR const k_KeyName_Directory = "Directory";
static LPCSTR const k_KeyName_Drive     = "Drive";

static LPCSTR const k_shellex_Prefixes[] =
{
  k_KeyName_File,
  k_KeyName_Folder,
  k_KeyName_Directory,
  k_KeyName_Drive
};

static const bool k_shellex_Statuses[2][4] =
{
  { true, true, true, false },
  { false, false, true, true }
};


// RegDeleteKeyExW is supported starting from win2003sp1/xp-pro-x64
// Z7_WIN32_WINNT_MIN < 0x0600  // Vista
#if !defined(Z7_WIN32_WINNT_MIN) \
    || Z7_WIN32_WINNT_MIN  < 0x0502  /* < win2003 */ \
    || Z7_WIN32_WINNT_MIN == 0x0502 && !defined(_M_AMD64)
#define Z7_USE_DYN_RegDeleteKeyExW
#endif

#ifdef Z7_USE_DYN_RegDeleteKeyExW
Z7_DIAGNOSTIC_IGNORE_CAST_FUNCTION
typedef
// WINADVAPI
LONG (APIENTRY *Func_RegDeleteKeyExW)(HKEY hKey, LPCWSTR lpSubKey, REGSAM samDesired, DWORD Reserved);
static Func_RegDeleteKeyExW func_RegDeleteKeyExW;

static void Init_RegDeleteKeyExW()
{
  if (!func_RegDeleteKeyExW)
    func_RegDeleteKeyExW = Z7_GET_PROC_ADDRESS(
    Func_RegDeleteKeyExW, GetModuleHandleW(L"advapi32.dll"),
        "RegDeleteKeyExW");
}
#define INIT_REG_WOW if (wow != 0) Init_RegDeleteKeyExW();
#else
#define INIT_REG_WOW
#endif


static LONG MyRegistry_DeleteKey(HKEY parentKey, LPCTSTR name, UInt32 wow)
{
  if (wow == 0)
    return RegDeleteKey(parentKey, name);

#ifdef Z7_USE_DYN_RegDeleteKeyExW
  if (!func_RegDeleteKeyExW)
    return E_NOTIMPL;
  return func_RegDeleteKeyExW
#else
  return RegDeleteKeyExW
#endif
      (parentKey, GetUnicodeString(name), wow, 0);
}

static LONG MyRegistry_DeleteKey_HKCR(LPCTSTR name, UInt32 wow)
{
  return MyRegistry_DeleteKey(HKEY_CLASSES_ROOT, name, wow);
}

// static NSynchronization::CCriticalSection g_CS;

static AString GetHandlerKeyName(unsigned type, unsigned item)
{
  return AString(k_shellex_Prefixes[item]) +
      (type == 0 ? k_KeyPostfix_ContextMenu : k_KeyPostfix_DragDrop);
}

static bool CheckHandlerCommon(const AString &keyName, UInt32 wow)
{
  CKey key;
  if (key.Open(HKEY_CLASSES_ROOT, (CSysString)keyName, KEY_READ | wow) != ERROR_SUCCESS)
    return false;
  CSysString value;
  if (key.QueryValue(NULL, value) != ERROR_SUCCESS)
    return false;
  return StringsAreEqualNoCase_Ascii(value, k_Clsid_A);
}

static LONG ReadServerPath(UString &path, UInt32 wow)
{
  const CSysString name = CSysString("CLSID\\") + k_Clsid + TEXT("\\InprocServer32");
  CKey key;
  const LONG res = key.Open(HKEY_CLASSES_ROOT, name, KEY_READ | wow);
  return res == ERROR_SUCCESS ? key.QueryValue(NULL, path) : res;
}

bool CheckContextMenuHandler(const UString &path, UInt32 wow)
{
  UString registeredPath;
  if (ReadServerPath(registeredPath, wow) != ERROR_SUCCESS || !path.IsEqualTo_NoCase(registeredPath))
    return false;

  for (unsigned type = 0; type < 2; ++type)
    for (unsigned item = 0; item < Z7_ARRAY_SIZE(k_shellex_Prefixes); ++item)
      if (k_shellex_Statuses[type][item] && !CheckHandlerCommon(GetHandlerKeyName(type, item), wow))
        return false;
  return true;
}

static LONG MyCreateKey(CKey &key, HKEY parentKey, LPCTSTR keyName, UInt32 wow)
{
  return key.Create(parentKey, keyName, REG_NONE,
      REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS | wow);
}

LONG SetContextMenuHandler(bool setMode, const UString &path, UInt32 wow)
{
  INIT_REG_WOW

  const CSysString clsid = CSysString("CLSID\\") + k_Clsid;
  if (setMode)
  {
    CKey clsidKey, serverKey;
    LONG res = MyCreateKey(clsidKey, HKEY_CLASSES_ROOT, clsid, wow);
    if (res == ERROR_SUCCESS)
      res = clsidKey.SetValue(NULL, k_ShellExtName);
    if (res == ERROR_SUCCESS)
      res = MyCreateKey(serverKey, clsidKey, k_Inproc, wow);
    if (res == ERROR_SUCCESS)
      res = serverKey.SetValue(TEXT("ThreadingModel"), TEXT("Apartment"));
    if (res == ERROR_SUCCESS)
      res = serverKey.SetValue(NULL, path);
    if (res != ERROR_SUCCESS)
      return res;

    // The Approved list is optional unless Explorer policy requires it.
    CKey approved;
    if (MyCreateKey(approved, HKEY_LOCAL_MACHINE, k_Approved, wow) == ERROR_SUCCESS)
      approved.SetValue(k_Clsid, k_ShellExtName);
  }
  else
  {
    UString registeredPath;
    LONG res = ReadServerPath(registeredPath, wow);
    if (res != ERROR_SUCCESS && res != ERROR_FILE_NOT_FOUND && res != ERROR_PATH_NOT_FOUND)
      return res;
    if (res == ERROR_SUCCESS)
    {
      if (!path.IsEqualTo_NoCase(registeredPath))
        return ERROR_FILE_NOT_FOUND;
      res = MyRegistry_DeleteKey_HKCR(clsid + TEXT("\\InprocServer32"), wow);
      if (res != ERROR_SUCCESS)
        return res;
    }
    MyRegistry_DeleteKey_HKCR(clsid, wow);

    // Handler keys can be shared between registry views.
    if (ReadServerPath(registeredPath, KEY_WOW64_32KEY) == ERROR_SUCCESS ||
        ReadServerPath(registeredPath, KEY_WOW64_64KEY) == ERROR_SUCCESS)
      return ERROR_SUCCESS;

    CKey approved;
    if (approved.Open(HKEY_LOCAL_MACHINE, k_Approved, KEY_SET_VALUE | wow) == ERROR_SUCCESS)
      approved.DeleteValue(k_Clsid);
  }

  for (unsigned type = 0; type < 2; ++type)
    for (unsigned item = 0; item < Z7_ARRAY_SIZE(k_shellex_Prefixes); ++item)
    {
      if (!k_shellex_Statuses[type][item])
        continue;
      const CSysString name (GetHandlerKeyName(type, item));
      LONG res;
      if (setMode)
      {
        CKey key;
        res = MyCreateKey(key, HKEY_CLASSES_ROOT, name, wow);
        if (res == ERROR_SUCCESS)
          res = key.SetValue(NULL, k_Clsid);
      }
      else
      {
        if (!CheckHandlerCommon(GetHandlerKeyName(type, item), wow))
          continue;
        res = MyRegistry_DeleteKey_HKCR(name, wow);
      }
      if (res != ERROR_SUCCESS)
        return res;
    }

  return ERROR_SUCCESS;
}

#endif
