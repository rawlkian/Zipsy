// FormatUtils.cpp

#include "StdAfx.h"

#include "../../../Common/IntToString.h"

#include "FormatUtils.h"

#include "LangUtils.h"

UString NumberToString(UInt64 number)
{
  wchar_t numberString[32];
  ConvertUInt64ToString(number, numberString);
  return numberString;
}

UString FormatWorkspaceBytes(UInt64 bytes)
{
  static const wchar_t *const units[] = { L"B", L"KB", L"MB", L"GB", L"TB", L"PB", L"EB" };
  unsigned unit = 0;
  double value = (double)bytes;
  while (value >= 1024 && unit + 1 < Z7_ARRAY_SIZE(units))
  {
    value /= 1024;
    ++unit;
  }
  const unsigned rounded = (unsigned)(value * 10 + .5);
  UString text = NumberToString(unit && value < 100 ? rounded / 10 : (unsigned)(value + .5));
  if (unit && value < 100 && rounded % 10)
  {
    text += L'.';
    text += (wchar_t)(L'0' + rounded % 10);
  }
  text += L' ';
  text += units[unit];
  return text;
}

UString MyFormatNew(const UString &format, const UString &argument)
{
  UString result = format;
  result.Replace(L"{0}", argument);
  return result;
}

UString MyFormatNew(UINT resourceID, const UString &argument)
{
  return MyFormatNew(LangString(resourceID), argument);
}
