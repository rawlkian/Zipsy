// MarkdownPreview.cpp

#include "StdAfx.h"

#ifndef UNDER_CE

#include <richedit.h>
#include <vector>

#include "../../../Common/Defs.h"
#include "../../../Windows/Control/PawzipScrollbars.h"
#include "../../../Windows/Control/PawzipStyle.h"
#include "MarkdownPreview.h"

#define MD4C_USE_UTF16
#include "../../../../C/md4c/md4c.h"
extern "C" {
#include "../../../../C/md4c/entity.h"
}

namespace {

const unsigned kMaxRtfBytes = 8u << 20;

struct CMarkdownList
{
  bool Ordered;
  unsigned Next;
};

class CMarkdownRtf
{
  AString &_rtf;
  const unsigned _tableWidth;
  std::vector<CMarkdownList> _lists;
  unsigned _quoteDepth = 0;
  bool _paragraph = false;
  bool _pendingMarker = false;
  wchar_t _taskMark = 0;
  unsigned _columns = 0;

  void Number(const char *control, unsigned value)
  {
    _rtf += control;
    _rtf.Add_UInt32(value);
  }

  void Character(wchar_t c)
  {
    if (c == L'\n')
      _rtf += "\\line ";
    else if (c == L'\t')
      _rtf += "\\tab ";
    else if (c >= 32 && c < 127)
    {
      if (c == L'\\' || c == L'{' || c == L'}')
        _rtf += '\\';
      _rtf += (char)c;
    }
    else if (c >= 127)
    {
      _rtf += "\\u";
      const unsigned code = (UInt16)c;
      if (code >= 0x8000)
        _rtf += '-';
      _rtf.Add_UInt32(code >= 0x8000 ? 0x10000 - code : code);
      _rtf += '?';
    }
  }

  void CodePoint(unsigned code)
  {
    if (code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff) || code == 0)
      code = 0xfffd;
    if (code <= 0xffff)
      Character((wchar_t)code);
    else
    {
      code -= 0x10000;
      Character((wchar_t)(0xd800 + (code >> 10)));
      Character((wchar_t)(0xdc00 + (code & 0x3ff)));
    }
  }

  void Entity(const wchar_t *text, unsigned size)
  {
    if (size > 3 && text[1] == L'#')
    {
      const bool hex = text[2] == L'x' || text[2] == L'X';
      unsigned value = 0;
      for (unsigned i = hex ? 3 : 2; i + 1 < size; ++i)
      {
        const wchar_t c = text[i];
        const unsigned digit = c <= L'9' ? c - L'0' : (c | 32) - L'a' + 10;
        value = value * (hex ? 16 : 10) + digit;
      }
      CodePoint(value);
      return;
    }
    char name[40];
    if (size <= Z7_ARRAY_SIZE(name))
    {
      for (unsigned i = 0; i < size; ++i)
        name[i] = (char)text[i];
      const ENTITY *entity = entity_lookup(name, size);
      if (entity)
      {
        CodePoint(entity->codepoints[0]);
        if (entity->codepoints[1])
          CodePoint(entity->codepoints[1]);
        return;
      }
    }
    for (unsigned i = 0; i < size; ++i)
      Character(text[i]);
  }

  void EndParagraph()
  {
    if (_paragraph)
    {
      _rtf += "\\par\n";
      _paragraph = false;
    }
  }

  void StartParagraph(const char *style = "")
  {
    EndParagraph();
    _rtf += "\\pard\\plain\\f0\\fs22\\cf1";
    const unsigned indent = 360 * MyMin(6u, (unsigned)_lists.size() + _quoteDepth);
    if (indent != 0)
      Number("\\li", indent);
    if (_quoteDepth)
      _rtf += "\\brdrl\\brdrs\\brdrw16\\brdrcf5\\brsp110\\cf3";
    _rtf += _lists.empty() ? "\\sa125" : "\\sa55";
    if (_pendingMarker)
      _rtf += "\\fi-220";
    _rtf += style;
    _rtf += ' ';
    _paragraph = true;
    if (_pendingMarker)
    {
      CMarkdownList &list = _lists.back();
      if (_taskMark)
        Character(_taskMark == L' ' ? 0x2610 : 0x2611);
      else if (list.Ordered)
      {
        _rtf.Add_UInt32(list.Next);
        _rtf += '.';
      }
      else
        Character(0x2022);
      ++list.Next;
      _rtf += "\\tab ";
      _pendingMarker = false;
    }
  }

  void EnsureParagraph()
  {
    if (!_paragraph)
      StartParagraph();
  }

  void AddColor(COLORREF color)
  {
    Number("\\red", GetRValue(color));
    Number("\\green", GetGValue(color));
    Number("\\blue", GetBValue(color));
    _rtf += ';';
  }

  int EnterBlock(MD_BLOCKTYPE type, void *detail)
  {
    switch (type)
    {
      case MD_BLOCK_H:
      {
        static const char * const headings[] = {
          "\\sb130\\sa125\\b\\fs38", "\\sb120\\sa100\\b\\fs32", "\\sb100\\sa85\\b\\fs27",
          "\\sb100\\sa70\\b\\fs24", "\\sb80\\sa70\\b\\fs22", "\\sb80\\sa65\\b\\cf3"
        };
        StartParagraph(headings[((const MD_BLOCK_H_DETAIL *)detail)->level - 1]);
        break;
      }
      case MD_BLOCK_P:
        StartParagraph();
        break;
      case MD_BLOCK_QUOTE:
        EndParagraph();
        ++_quoteDepth;
        break;
      case MD_BLOCK_OL:
      case MD_BLOCK_UL:
        if (_pendingMarker)
          EnsureParagraph();
        EndParagraph();
        _lists.push_back({type == MD_BLOCK_OL,
            type == MD_BLOCK_OL ? ((const MD_BLOCK_OL_DETAIL *)detail)->start : 1u});
        break;
      case MD_BLOCK_LI:
      {
        EndParagraph();
        const MD_BLOCK_LI_DETAIL &item = *(const MD_BLOCK_LI_DETAIL *)detail;
        _pendingMarker = true;
        _taskMark = item.is_task ? item.task_mark : 0;
        break;
      }
      case MD_BLOCK_CODE:
        StartParagraph("\\f1\\fs19\\highlight4\\sb85\\sa160");
        break;
      case MD_BLOCK_HR:
        StartParagraph("\\brdrb\\brdrs\\brdrw12\\brdrcf5\\sb80\\sa160");
        EndParagraph();
        break;
      case MD_BLOCK_TABLE:
        EndParagraph();
        _columns = ((const MD_BLOCK_TABLE_DETAIL *)detail)->col_count;
        if (_columns > 32)
          return 1;
        break;
      case MD_BLOCK_TR:
        _rtf += "\\trowd\\trgaph110\\trleft0";
        for (unsigned i = 1; i <= _columns; ++i)
        {
          _rtf += "\\clbrdrb\\brdrs\\brdrw12\\brdrcf5";
          Number("\\cellx", _tableWidth * i / _columns);
        }
        _rtf += '\n';
        break;
      case MD_BLOCK_TH:
      case MD_BLOCK_TD:
        _rtf += "\\pard\\intbl\\plain\\f0\\fs21\\cf1";
        switch (((const MD_BLOCK_TD_DETAIL *)detail)->align)
        {
          case MD_ALIGN_CENTER: _rtf += "\\qc"; break;
          case MD_ALIGN_RIGHT: _rtf += "\\qr"; break;
          default: _rtf += "\\ql"; break;
        }
        _rtf += type == MD_BLOCK_TH ? "\\b\\cf2 " : " ";
        _paragraph = true;
        break;
      default:
        break;
    }
    return _rtf.Len() > kMaxRtfBytes ? 1 : 0;
  }

  int LeaveBlock(MD_BLOCKTYPE type)
  {
    switch (type)
    {
      case MD_BLOCK_LI:
        if (_pendingMarker)
          EnsureParagraph();
        EndParagraph();
        break;
      case MD_BLOCK_OL:
      case MD_BLOCK_UL:
        EndParagraph();
        _lists.pop_back();
        break;
      case MD_BLOCK_QUOTE:
        EndParagraph();
        --_quoteDepth;
        break;
      case MD_BLOCK_H:
      case MD_BLOCK_P:
      case MD_BLOCK_CODE:
        EndParagraph();
        break;
      case MD_BLOCK_TH:
      case MD_BLOCK_TD:
        _rtf += "\\cell ";
        _paragraph = false;
        break;
      case MD_BLOCK_TR:
        _rtf += "\\row\n";
        break;
      case MD_BLOCK_TABLE:
        StartParagraph("\\fs5");
        EndParagraph();
        break;
      default:
        break;
    }
    return 0;
  }

  int EnterSpan(MD_SPANTYPE type)
  {
    EnsureParagraph();
    _rtf += '{';
    switch (type)
    {
      case MD_SPAN_EM: _rtf += "\\i "; break;
      case MD_SPAN_STRONG: _rtf += "\\b "; break;
      case MD_SPAN_DEL: _rtf += "\\strike "; break;
      case MD_SPAN_CODE: _rtf += "\\f1\\fs20\\highlight4 "; break;
      case MD_SPAN_A: _rtf += "\\ul\\cf2 "; break;
      case MD_SPAN_IMG: _rtf += "\\i\\cf3 "; break;
      default: break;
    }
    return 0;
  }

  int Text(MD_TEXTTYPE type, const wchar_t *text, unsigned size)
  {
    EnsureParagraph();
    switch (type)
    {
      case MD_TEXT_NULLCHAR: CodePoint(0xfffd); break;
      case MD_TEXT_BR: _rtf += "\\line "; break;
      case MD_TEXT_SOFTBR: _rtf += ' '; break;
      case MD_TEXT_ENTITY: Entity(text, size); break;
      default:
        for (unsigned i = 0; i < size; ++i)
          Character(text[i]);
        break;
    }
    return _rtf.Len() > kMaxRtfBytes ? 1 : 0;
  }

public:
  CMarkdownRtf(AString &rtf, unsigned tableWidth): _rtf(rtf), _tableWidth(tableWidth) {}
  bool HasTables() const { return _columns != 0; }

  bool Render(const UString &markdown, bool highContrast)
  {
    using namespace NPawzipStyle;
    _rtf = "{\\rtf1\\ansi\\uc1\\deff0{\\fonttbl{\\f0\\fnil Segoe UI;}{\\f1\\fmodern Consolas;}}{\\colortbl;";
    AddColor(highContrast ? ::GetSysColor(COLOR_WINDOWTEXT) : Ink());
    AddColor(highContrast ? ::GetSysColor(COLOR_HOTLIGHT) : AccentInk());
    AddColor(highContrast ? ::GetSysColor(COLOR_WINDOWTEXT) : MutedInk());
    AddColor(highContrast ? ::GetSysColor(COLOR_WINDOW) : Input());
    AddColor(highContrast ? ::GetSysColor(COLOR_WINDOWTEXT) : Line());
    _rtf += "}\n";

    MD_PARSER parser = {};
    parser.flags = MD_FLAG_NOHTML | MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS;
    parser.enter_block = [](MD_BLOCKTYPE type, void *detail, void *context)
        { return ((CMarkdownRtf *)context)->EnterBlock(type, detail); };
    parser.leave_block = [](MD_BLOCKTYPE type, void *, void *context)
        { return ((CMarkdownRtf *)context)->LeaveBlock(type); };
    parser.enter_span = [](MD_SPANTYPE type, void *, void *context)
        { return ((CMarkdownRtf *)context)->EnterSpan(type); };
    parser.leave_span = [](MD_SPANTYPE, void *, void *context)
        { ((CMarkdownRtf *)context)->_rtf += '}'; return 0; };
    parser.text = [](MD_TEXTTYPE type, const MD_CHAR *text, MD_SIZE size, void *context)
        { return ((CMarkdownRtf *)context)->Text(type, text, size); };
    if (md_parse(markdown.Ptr(), markdown.Len(), &parser, this) != 0)
      return false;
    EndParagraph();
    _rtf += '}';
    return true;
  }
};

struct CRtfStream
{
  const char *Next;
  unsigned Remaining;
};

DWORD CALLBACK ReadRtf(DWORD_PTR data, LPBYTE dest, LONG capacity, LONG *read)
{
  CRtfStream &source = *(CRtfStream *)data;
  const unsigned size = MyMin(source.Remaining, (unsigned)capacity);
  memcpy(dest, source.Next, size);
  source.Next += size;
  source.Remaining -= size;
  *read = (LONG)size;
  return 0;
}

}

HWND CreateMarkdownPreview(HWND parent, unsigned id)
{
  static const HMODULE richEdit = ::LoadLibraryExW(L"Msftedit.dll", NULL, 0x800 /* LOAD_LIBRARY_SEARCH_SYSTEM32 */);
  if (!richEdit)
    return NULL;
  const HWND control = ::CreateWindowW(L"RICHEDIT50W", L"",
      WS_CHILD | WS_TABSTOP | WS_VSCROLL |
          ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_NOHIDESEL,
      0, 0, 0, 0, parent, (HMENU)(UINT_PTR)id, ::GetModuleHandle(NULL), NULL);
  if (control)
  {
    ::SendMessage(control, EM_SETUNDOLIMIT, 0, 0);
    ::SendMessage(control, EM_EXLIMITTEXT, 0, kMaxRtfBytes);
    NPawzipStyle::InstallScrollbars(control, NPawzipStyle::kScrollRichEdit, NPawzipStyle::kScrollRaised);
  }
  return control;
}

bool SetMarkdownPreview(HWND control, const UString &markdown, bool &hasTables,
    unsigned zoom, bool preservePosition)
{
  using namespace NPawzipStyle;
  const bool highContrast = IsHighContrast();
  RECT bounds = {};
  ::GetClientRect(control, &bounds);
  const int contentWidth = MyMax(1L, bounds.right - Scale(24));
  const unsigned width = MyMax(1, MulDiv(contentWidth, 144000, Scale(96) * (int)zoom));
  AString rtf;
  CMarkdownRtf renderer(rtf, width);
  if (!renderer.Render(markdown, highContrast))
    return false;

  CHARRANGE selection = {};
  POINT scroll = {};
  if (preservePosition)
  {
    ::SendMessage(control, EM_EXGETSEL, 0, (LPARAM)&selection);
    ::SendMessage(control, EM_GETSCROLLPOS, 0, (LPARAM)&scroll);
  }
  CRtfStream source = {rtf.Ptr(), rtf.Len()};
  EDITSTREAM stream = {(DWORD_PTR)&source, 0, ReadRtf};
  ::SendMessage(control, EM_SETBKGNDCOLOR, 0, highContrast ? ::GetSysColor(COLOR_WINDOW) : Raised());
  ::SendMessage(control, EM_SETREADONLY, FALSE, 0);
  ::SendMessage(control, EM_STREAMIN, SF_RTF, (LPARAM)&stream);
  ::SendMessage(control, EM_SETREADONLY, TRUE, 0);
  ::SendMessage(control, EM_SETZOOM, zoom, 100);
  ::SendMessage(control, EM_EXSETSEL, 0, (LPARAM)&selection);
  ::SendMessage(control, EM_SETSCROLLPOS, 0, (LPARAM)&scroll);
  hasTables = renderer.HasTables();
  return stream.dwError == 0;
}

#endif
