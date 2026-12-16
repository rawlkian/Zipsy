// RegistryAssociations.cpp

#include "StdAfx.h"
#include "../Common/ProductName.h"

#include "../../../Common/IntToString.h"
#include "../../../Common/StringConvert.h"
#include "../../../Common/StringToInt.h"

#include "../../../Windows/Registry.h"

#include "RegistryAssociations.h"

using namespace NWindows;
using namespace NRegistry;

namespace NRegistryAssoc {
  
// static NSynchronization::CCriticalSection g_CriticalSection;

static const TCHAR * const kClasses = TEXT("Software\\Classes\\");
// static const TCHAR * const kShellNewKeyName = TEXT("ShellNew");
// static const TCHAR * const kShellNewDataValueName = TEXT("Data");
static const TCHAR * const kDefaultIconKeyName = TEXT("DefaultIcon");
static const char * const kProductProgIdPrefix = Z7_UI_PRODUCT_NAME ".";

static CSysString GetExtProgramKeyName(const CSysString &ext)
{
  return CSysString(kProductProgIdPrefix) + ext;
}

static CSysString GetFullKeyPath(HKEY hkey, const CSysString &name)
{
  CSysString s;
  if (hkey != HKEY_CLASSES_ROOT)
    s = kClasses;
  return s + name;
}

static CSysString GetExtKeyPath(HKEY hkey, const CSysString &ext)
{
  return GetFullKeyPath(hkey, (TEXT(".")) + ext);
}

bool CShellExtInfo::ReadFromRegistry(HKEY hkey, const CSysString &ext)
{
  ProgramKey.Empty();
  IconPath.Empty();
  IconIndex = -1;
  // NSynchronization::CCriticalSectionLock lock(g_CriticalSection);
  {
    CKey extKey;
    if (extKey.Open(hkey, GetExtKeyPath(hkey, ext), KEY_READ) != ERROR_SUCCESS)
      return false;
    if (extKey.QueryValue(NULL, ProgramKey) != ERROR_SUCCESS)
      return false;
  }
  {
    CKey iconKey;
 
    if (iconKey.Open(hkey, GetFullKeyPath(hkey, ProgramKey + CSysString(CHAR_PATH_SEPARATOR) + kDefaultIconKeyName), KEY_READ) == ERROR_SUCCESS)
    {
      UString value;
      if (iconKey.QueryValue(NULL, value) == ERROR_SUCCESS)
      {
        const int pos = value.ReverseFind(L',');
        IconPath = value;
        if (pos >= 0)
        {
          const wchar_t *end;
          const Int32 index = ConvertStringToInt32((const wchar_t *)value + pos + 1, &end);
          if (*end == 0)
          {
            // 9.31: if there is no icon index, we use -1. Is it OK?
            if (pos != (int)value.Len() - 1)
              IconIndex = (int)index;
            IconPath.SetFrom(value, (unsigned)pos);
          }
        }
      }
    }
  }
  return true;
}

bool CShellExtInfo::HasProductProgId() const
{
  return ProgramKey.IsPrefixedBy_Ascii_NoCase(kProductProgIdPrefix);
}

static const TCHAR * const kPreviousProgId = TEXT("PreviousProgId");
static const TCHAR * const kOpenWithProgIds = TEXT("OpenWithProgids");

LONG DeleteShellExtensionInfo(HKEY hkey, const CSysString &ext)
{
  const CSysString programKeyName = GetExtProgramKeyName(ext);
  CKey extKey;
  LONG res = extKey.Open(hkey, GetExtKeyPath(hkey, ext), KEY_READ | KEY_SET_VALUE);
  if (res == ERROR_FILE_NOT_FOUND || res == ERROR_PATH_NOT_FOUND)
    return ERROR_SUCCESS;
  if (res != ERROR_SUCCESS)
    return res;

  CSysString active, previous;
  if (extKey.QueryValue(NULL, active) == ERROR_SUCCESS && !lstrcmpi(active, programKeyName))
  {
    CKey programKey;
    if (programKey.Open(hkey, GetFullKeyPath(hkey, programKeyName), KEY_READ) == ERROR_SUCCESS)
      programKey.QueryValue(kPreviousProgId, previous);
    res = previous.IsEmpty() ? extKey.DeleteValue(NULL) : extKey.SetValue(NULL, previous);
    if (res != ERROR_SUCCESS)
      return res;
  }

  CKey openWith;
  res = openWith.Open(extKey, kOpenWithProgIds, KEY_SET_VALUE);
  if (res == ERROR_SUCCESS)
    res = openWith.DeleteValue(programKeyName);
  // Keep the ProgID valid for users who selected it in Windows Default Apps.
  return res == ERROR_FILE_NOT_FOUND || res == ERROR_PATH_NOT_FOUND ? ERROR_SUCCESS : res;
}


LONG AddShellExtensionInfo(HKEY hkey,
    const CSysString &ext,
    const UString &programTitle,
    const UString &programOpenCommand,
    const UString &iconPath, int iconIndex)
{
  const CSysString programKeyName = GetExtProgramKeyName(ext);
  CKey programKey, extKey, iconKey, commandKey, openWith;
  LONG res = programKey.Create(hkey, GetFullKeyPath(hkey, programKeyName));
  if (res == ERROR_SUCCESS)
    res = programKey.SetValue(NULL, programTitle);
  if (res == ERROR_SUCCESS)
    res = iconKey.Create(programKey, kDefaultIconKeyName);
  if (res == ERROR_SUCCESS)
  {
    UString icon = iconPath;
    icon.Add_Char(',');
    icon.Add_UInt32(iconIndex < 0 ? 0 : (UInt32)iconIndex);
    res = iconKey.SetValue(NULL, icon);
  }
  if (res == ERROR_SUCCESS)
    res = commandKey.Create(programKey, TEXT("shell\\open\\command"));
  if (res == ERROR_SUCCESS)
    res = commandKey.SetValue(NULL, programOpenCommand);
  if (res == ERROR_SUCCESS)
    res = extKey.Create(hkey, GetExtKeyPath(hkey, ext));
  if (res != ERROR_SUCCESS)
    return res;

  CSysString previous;
  res = extKey.QueryValue(NULL, previous);
  if (res != ERROR_SUCCESS && res != ERROR_FILE_NOT_FOUND)
    return res;
  if (lstrcmpi(previous, programKeyName) != 0)
  {
    res = programKey.SetValue(kPreviousProgId, previous);
    if (res != ERROR_SUCCESS)
      return res;
  }

  res = openWith.Create(extKey, kOpenWithProgIds);
  if (res == ERROR_SUCCESS)
    res = openWith.SetValue(programKeyName, TEXT(""));
  if (res == ERROR_SUCCESS)
    res = extKey.SetValue(NULL, programKeyName);
  return res;
}

}
