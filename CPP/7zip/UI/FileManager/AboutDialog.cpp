// AboutDialog.cpp

#include "StdAfx.h"
#include "../Common/ProductName.h"

#include "../../../../C/CpuArch.h"

#include "../../MyVersion.h"

#include "../Common/LoadCodecs.h"

#include "AboutDialog.h"
#include "PropertyNameRes.h"

#include "HelpUtils.h"
#include "LangUtils.h"

#if defined(PAWZIP_GUI) && !defined(UNDER_CE)
#include "../../../Windows/Control/PawzipStyle.h"
#endif

#ifdef Z7_LANG
static const UInt32 kLangIDs[] =
{
  IDT_ABOUT_INFO
};
#endif

#define kHomePageURL TEXT("https://www.7-zip.org/")
#define kHelpTopic "start.htm"

#define LLL_(quote) L##quote
#define LLL(quote) LLL_(quote)

extern CCodecs *g_CodecsObj;
#if defined(PAWZIP_GUI) && !defined(UNDER_CE)
extern HINSTANCE g_hInstance;
#endif

bool CAboutDialog::OnInit()
{
  #ifdef Z7_EXTERNAL_CODECS
  if (g_CodecsObj)
  {
    UString s;
    g_CodecsObj->GetCodecsErrorMessage(s);
    if (!s.IsEmpty())
      MessageBoxW(GetParent(), s, Z7_UI_PRODUCT_NAME_W, MB_ICONERROR);
  }
  #endif

  #ifdef Z7_LANG
  LangSetWindowText(*this, IDD_ABOUT);
  LangSetDlgItems(*this, kLangIDs, Z7_ARRAY_SIZE(kLangIDs));
  #endif
  #ifdef PAWZIP_GUI
  UString caption;
  GetText(caption);
  caption.Replace(L"7-Zip", L"Originium");
  SetText(caption);
  if (g_LangID.IsPrefixedBy(L"zh-"))
    SetItemText(IDB_ABOUT_HOMEPAGE, L"\x5F15\x64CE\x4E3B\x9875");
  SetItemText(IDT_ABOUT_VERSION, UString("Originium " MY_VERSION_CPU));
  #else
  SetItemText(IDT_ABOUT_VERSION, UString("7-Zip " MY_VERSION_CPU));
  #endif
  SetItemText(IDT_ABOUT_DATE, LLL(MY_DATE));

  NormalizePosition();
  return CModalDialog::OnInit();
}

#if defined(PAWZIP_GUI) && !defined(UNDER_CE)
bool CAboutDialog::OnMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
  if (message == WM_DRAWITEM && wParam == IDC_ABOUT_LOGO)
  {
    using namespace NPawzipStyle;
    const DRAWITEMSTRUCT &draw = *(const DRAWITEMSTRUCT *)lParam;
    const RECT &rect = draw.rcItem;
    Fill(draw.hDC, rect, IsHighContrast() ? ::GetSysColor(COLOR_BTNFACE) : Raised());

    static const HICON logo = (HICON)::LoadImageW(g_hInstance, MAKEINTRESOURCEW(IDI_LOGO),
        IMAGE_ICON, 64, 64, LR_SHARED);
    if (logo)
    {
      const int width = RECT_SIZE_X(rect);
      const int height = RECT_SIZE_Y(rect);
      const int size = width < height ? width : height;
      ::DrawIconEx(draw.hDC, rect.left + (width - size) / 2, rect.top + (height - size) / 2,
          logo, size, size, 0, NULL, DI_NORMAL);
    }
    return true;
  }
  return CModalDialog::OnMessage(message, wParam, lParam);
}
#endif

void CAboutDialog::OnHelp()
{
  ShowHelpWindow(kHelpTopic);
}

bool CAboutDialog::OnButtonClicked(unsigned buttonID, HWND buttonHWND)
{
  LPCTSTR url;
  switch (buttonID)
  {
    case IDB_ABOUT_HOMEPAGE: url = kHomePageURL; break;
    default:
      return CModalDialog::OnButtonClicked(buttonID, buttonHWND);
  }

  #ifdef UNDER_CE
  SHELLEXECUTEINFO s;
  memset(&s, 0, sizeof(s));
  s.cbSize = sizeof(s);
  s.lpFile = url;
  ::ShellExecuteEx(&s);
  #else
  ::ShellExecute(NULL, NULL, url, NULL, NULL, SW_SHOWNORMAL);
  #endif

  return true;
}
