// ToolbarGlyphs.h

#ifndef PAWZIP_TOOLBAR_GLYPHS_H
#define PAWZIP_TOOLBAR_GLYPHS_H

enum EPawzipToolbarGlyph
{
  kGlyphAdd,
  kGlyphExtract,
  kGlyphTest,
  kGlyphCopy,
  kGlyphMove,
  kGlyphDelete,
  kGlyphInfo,
  kGlyphPreview,
  kGlyphParent,
  kGlyphThumbnails,
  kGlyphSmallIcons,
  kGlyphList,
  kGlyphDetails,
  kGlyphExpand,
  kGlyphChevronDown,
  kGlyphChevronUp,
  kGlyphPin,
  kGlyphPinFilled,
  kGlyphSearch,
  kGlyphPlus,
  kGlyphDocument,
  kGlyphChevronLeft,
  kGlyphChevronRight,
  kGlyphClose,
  kGlyphComputer,
  kGlyphDesktop,
  kGlyphDownload,
  kGlyphDrive,
  kGlyphBookmark,
  kGlyphRefresh,
  kGlyphFolder,
  kGlyphMinimize,
  kGlyphMaximize,
  kGlyphRestore,
  kGlyphCount
};

#ifndef UNDER_CE
#include "../../../Common/MyWindows.h"
#include <commctrl.h>

void DrawPawzipToolbarGlyph(HDC dc, EPawzipToolbarGlyph glyph, int x, int y, int size, COLORREF color);
void DrawKubaiButtonGlyph(HWND button, HDC dc, EPawzipToolbarGlyph glyph, int x, int y, int size, COLORREF color);
void InstallKubaiButtonMotion(HWND button, EPawzipToolbarGlyph glyph);
int AddPawzipToolbarGlyph(HIMAGELIST images, EPawzipToolbarGlyph glyph, int glyphSize);
#endif

#endif
