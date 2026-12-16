// PawzipScrollbars.h

#ifndef PAWZIP_SCROLLBARS_H
#define PAWZIP_SCROLLBARS_H

#include "../../Common/MyWindows.h"

#ifndef UNDER_CE
namespace NPawzipStyle {

enum EScrollView { kScrollList, kScrollTree, kScrollEdit, kScrollRichEdit, kScrollListBox };
enum EScrollSurface { kScrollWorkspace, kScrollSidebar, kScrollRaised };

void InstallScrollbars(HWND window, EScrollView view, EScrollSurface surface);

}
#endif
#endif
