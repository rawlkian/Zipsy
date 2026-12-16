// MarkdownPreview.h

#ifndef PAWZIP_MARKDOWN_PREVIEW_H
#define PAWZIP_MARKDOWN_PREVIEW_H

#include "../../../Common/MyString.h"
#include "../../../Common/MyWindows.h"

HWND CreateMarkdownPreview(HWND parent, unsigned id);
bool SetMarkdownPreview(HWND control, const UString &markdown, bool &hasTables,
    unsigned zoom = 100, bool preservePosition = false);

#endif
