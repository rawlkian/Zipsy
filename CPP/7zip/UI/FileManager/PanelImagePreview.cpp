// PanelImagePreview.cpp

#include "StdAfx.h"

#ifndef UNDER_CE

#include <wincodec.h>
#include <xmllite.h>
#include <asyncinfo.h>
#include <winstring.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <propsys.h>
#include <deque>
#include <map>

#include "../../../Common/StringConvert.h"
#include "../../../Common/StringToInt.h"
#include "../../../Windows/Handle.h"
#include "../../../Common/UTFConvert.h"
#include "../../../Windows/PropVariant.h"
#include "../../../Windows/DLL.h"
#include "../../../Windows/Thread.h"
#include "../../Common/StreamObjects.h"
#include "../../ICoder.h"

#include "../Agent/Agent.h"

#include "App.h"
#include "AtmosphericGlass.h"
#include "../../../Windows/Control/PawzipScrollbars.h"
#include "../../../Windows/Control/PawzipStyle.h"
#include "../../../Windows/Control/PawzipCaption.h"
#include "LangUtils.h"
#include "resource.h"
#include "ViewSettings.h"
#include "FileBox.h"
#include "ToolbarGlyphs.h"
#include "MarkdownPreview.h"
#include "FormatUtils.h"
#include "../Common/PropIDUtils.h"
#include <richedit.h>

extern HINSTANCE g_hInstance;

namespace {

const UInt32 kMaxImageBytes = 32u << 20;
const UInt32 kMaxTextBytes = 256u << 10;
const UInt32 kMaxOfficeBytes = 16u << 20;
const UInt32 kMaxNestedBytes = 32u << 20;
const UInt64 kMaxImagePixels = 64u << 20;
const UINT kPreviewEdge = 960;
const UINT kQuickPreviewEdge = 1500;
const UINT_PTR kPreviewTimer = 1;
const UINT_PTR kHighlightTimer = 2;
enum { kQuickText = 3169, kQuickOfficeHost, kQuickPrevious, kQuickNext, kQuickMarkdown };
enum { kInspectorExtract = 3200, kInspectorTest };
const UINT kPreviewDelay = 140;
const DWORD kHighlightDuration = 240;

enum EPreviewState
{
  kSelectImage,
  kUnsupported,
  kOversized,
  kPasswordRequired,
  kLoading,
  kUnavailable,
  kOfficeHandlerUnavailable,
  kReady
};

struct CPreviewArchive
{
  UString Path;
  UString Password;
  bool PasswordDefined;
};

bool IsPreviewImage(const UString &name)
{
  const int dot = name.ReverseFind_Dot();
  if (dot < 0)
    return false;
  const wchar_t *ext = name.Ptr((unsigned)dot + 1);
  static const char * const kExtensions[] =
      { "jpg", "jpeg", "png", "bmp", "gif", "tif", "tiff", "webp", "ico", "heic", "avif", "psd" };
  for (unsigned i = 0; i < Z7_ARRAY_SIZE(kExtensions); ++i)
    if (StringsAreEqualNoCase_Ascii(ext, kExtensions[i]))
      return true;
  return false;
}

bool IsPreviewPdf(const UString &name)
{
  const int dot = name.ReverseFind_Dot();
  return dot >= 0 && StringsAreEqualNoCase_Ascii(name.Ptr((unsigned)dot + 1), "pdf");
}

bool IsPreviewOffice(const UString &name)
{
  const int dot = name.ReverseFind_Dot();
  if (dot < 0)
    return false;
  const wchar_t *ext = name.Ptr((unsigned)dot + 1);
  static const char * const extensions[] =
      { "doc", "docx", "docm", "dot", "dotx", "dotm", "xls", "xlsx", "xlsm", "xlsb",
        "xlt", "xltx", "xltm", "ppt", "pptx", "pptm", "pps", "ppsx", "ppsm", "pot", "potx", "potm" };
  for (const char *extension : extensions)
    if (StringsAreEqualNoCase_Ascii(ext, extension))
      return true;
  return false;
}

const wchar_t *OfficePreviewPart(const UString &name)
{
  const int dot = name.ReverseFind_Dot();
  if (dot < 0)
    return NULL;
  const wchar_t *ext = name.Ptr((unsigned)dot + 1);
  if (StringsAreEqualNoCase_Ascii(ext, "docx") || StringsAreEqualNoCase_Ascii(ext, "docm")
      || StringsAreEqualNoCase_Ascii(ext, "dotx") || StringsAreEqualNoCase_Ascii(ext, "dotm"))
    return L"word\\document.xml";
  if (StringsAreEqualNoCase_Ascii(ext, "pptx") || StringsAreEqualNoCase_Ascii(ext, "pptm")
      || StringsAreEqualNoCase_Ascii(ext, "ppsx") || StringsAreEqualNoCase_Ascii(ext, "ppsm")
      || StringsAreEqualNoCase_Ascii(ext, "potx") || StringsAreEqualNoCase_Ascii(ext, "potm"))
    return L"ppt\\slides\\slide1.xml";
  if (StringsAreEqualNoCase_Ascii(ext, "xlsx") || StringsAreEqualNoCase_Ascii(ext, "xlsm")
      || StringsAreEqualNoCase_Ascii(ext, "xltx") || StringsAreEqualNoCase_Ascii(ext, "xltm"))
    return L"xl\\worksheets\\sheet1.xml";
  return NULL;
}

bool IsPreviewMarkdown(const UString &name)
{
  const int dot = name.ReverseFind_Dot();
  if (dot < 0)
    return false;
  const wchar_t *ext = name.Ptr((unsigned)dot + 1);
  return StringsAreEqualNoCase_Ascii(ext, "md") || StringsAreEqualNoCase_Ascii(ext, "markdown");
}

bool IsPreviewText(const UString &name)
{
  const int dot = name.ReverseFind_Dot();
  if (dot < 0)
    return false;
  const wchar_t *ext = name.Ptr((unsigned)dot + 1);
  static const char * const extensions[] =
      { "txt", "md", "markdown", "log", "csv", "json", "xml", "ini", "yaml", "yml" };
  for (unsigned i = 0; i < Z7_ARRAY_SIZE(extensions); ++i)
    if (StringsAreEqualNoCase_Ascii(ext, extensions[i]))
      return true;
  return false;
}

void DecodePreviewText(const Byte *data, unsigned size, UString &output)
{
  if (size >= 2 && ((data[0] == 0xff && data[1] == 0xfe)
      || (data[0] == 0xfe && data[1] == 0xff)))
  {
    const bool littleEndian = data[0] == 0xff;
    wchar_t *dest = output.GetBuf((size - 2) / 2);
    unsigned length = 0;
    for (unsigned i = 2; i + 1 < size; i += 2)
    {
      const wchar_t ch = (wchar_t)(littleEndian ? data[i] | (data[i + 1] << 8)
          : data[i + 1] | (data[i] << 8));
      dest[length++] = ch ? ch : L' ';
    }
    output.ReleaseBuf_SetLen(length);
    return;
  }
  if (size >= 3 && data[0] == 0xef && data[1] == 0xbb && data[2] == 0xbf)
  {
    data += 3;
    size -= 3;
  }
  AString input;
  char *buffer = input.GetBuf(size);
  for (unsigned i = 0; i < size; ++i)
    buffer[i] = data[i] ? (char)data[i] : ' ';
  input.ReleaseBuf_SetLen(size);
  if (!ConvertUTF8ToUnicode(input, output))
    MultiByteToUnicodeString2(output, input);
}

const wchar_t *PreviewText(const wchar_t *en, const wchar_t *zh)
{
  return g_LangID.IsPrefixedBy(L"zh-") ? zh : en;
}

const wchar_t *PreviewStatus(EPreviewState state)
{
  switch (state)
  {
    case kSelectImage: return PreviewText(L"Select a file to preview.", L"选择要预览的文件。");
    case kUnsupported: return PreviewText(L"Preview is unavailable for this file type.", L"此文件类型不支持预览。");
    case kOversized: return PreviewText(L"The file exceeds the preview size limit.", L"此文件超过预览大小上限。");
    case kPasswordRequired: return PreviewText(L"The archive password is required to preview this file.", L"需要输入此压缩包的密码才能预览。");
    case kLoading: return PreviewText(L"Loading preview…", L"正在加载预览…");
    case kOfficeHandlerUnavailable: return PreviewText(L"This format needs an installed Office preview handler.", L"此格式需要系统安装相应的 Office 预览组件。");
    case kUnavailable: return PreviewText(L"Could not preview this file.", L"无法预览此文件。");
    default: return L"";
  }
}

struct CPreviewPixels
{
  UINT Width;
  UINT Height;
  CByteBuffer Pixels;
  UString Text;
  bool IsText;

  CPreviewPixels(): Width(0), Height(0), IsText(false) {}
};

HRESULT DecodePreview(IWICImagingFactory *factory, IWICBitmapDecoder *decoder, CPreviewPixels &image, UINT maximumEdge)
{
  CMyComPtr<IWICBitmapFrameDecode> frame;
  RINOK(decoder->GetFrame(0, &frame))
  UINT width = 0, height = 0;
  RINOK(frame->GetSize(&width, &height))
  if (width == 0 || height == 0 || (UInt64)width * height > kMaxImagePixels)
    return E_FAIL;

  const UINT longest = MyMax(width, height);
  const UINT targetEdge = MyMin(longest, maximumEdge);
  const UINT targetWidth = MyMax(1u, (UINT)((UInt64)width * targetEdge / longest));
  const UINT targetHeight = MyMax(1u, (UINT)((UInt64)height * targetEdge / longest));

  CMyComPtr<IWICBitmapSource> source;
  if (targetEdge == longest)
    source = frame;
  else
  {
    CMyComPtr<IWICBitmapScaler> scaler;
    RINOK(factory->CreateBitmapScaler(&scaler))
    RINOK(scaler->Initialize(frame, targetWidth, targetHeight, WICBitmapInterpolationModeFant))
    source = scaler;
  }

  CMyComPtr<IWICBitmapSource> converted;
  RINOK(::WICConvertBitmapSource(GUID_WICPixelFormat32bppPBGRA, source, &converted))
  const UINT stride = targetWidth * 4;
  const UINT bytes = stride * targetHeight;
  image.Pixels.Alloc(bytes);
  Byte *pixels = image.Pixels;
  RINOK(converted->CopyPixels(NULL, stride, bytes, pixels))

  // Composite premultiplied pixels on the white preview card for GDI.
  for (UINT i = 0; i < bytes; i += 4)
  {
    const unsigned background = 255 - pixels[i + 3];
    for (unsigned channel = 0; channel < 3; ++channel)
      pixels[i + channel] = (Byte)(pixels[i + channel] + background);
  }
  image.Width = targetWidth;
  image.Height = targetHeight;
  return S_OK;
}

} // namespace

struct CImagePreviewRequest
{
  const CPanel *Panel;
  UInt32 Revision;
  UInt32 Index;
  EPreviewState State;
  UString Name;
  UString Path;
  UString FolderPath;
  UString RelativePath;
  bool FlatMode;
  bool Quick = false;
  UInt32 Page = 0;
  CObjectVector<CPreviewArchive> Archives;

  CImagePreviewRequest(): Panel(NULL), Revision(0), Index((UInt32)-1),
      State(kSelectImage), FlatMode(false) {}

  bool SameSelection(const CImagePreviewRequest &other) const
  {
    return Panel == other.Panel && Revision == other.Revision && Index == other.Index
        && State == other.State && Name == other.Name && Path == other.Path;
  }
};

namespace {

Z7_CLASS_IMP_COM_1(CPreviewBuffer, ISequentialOutStream)
public:
  CByteBuffer Data;
  size_t Size;
  bool Overflow;

  CPreviewBuffer(size_t capacity): Data(capacity), Size(0), Overflow(false) {}
};

Z7_COM7F_IMF(CPreviewBuffer::Write(const void *data, UInt32 size, UInt32 *processedSize))
{
  if (!Overflow && size <= Data.Size() - Size)
  {
    memcpy((Byte *)Data + Size, data, size);
    Size += size;
  }
  else
    Overflow = true;
  if (processedSize)
    *processedSize = size;
  return S_OK;
}

class CPreviewCallback Z7_final:
    public IFolderArchiveExtractCallback,
    public IFolderExtractToStreamCallback,
    public IArchiveOpenCallback,
    public ICryptoGetTextPassword,
    public CMyUnknownImp
{
  Z7_COM_UNKNOWN_IMP_4(IFolderArchiveExtractCallback, IFolderExtractToStreamCallback,
      IArchiveOpenCallback, ICryptoGetTextPassword)
  Z7_IFACE_COM7_IMP(IProgress)
  Z7_IFACE_COM7_IMP(IFolderArchiveExtractCallback)
  Z7_IFACE_COM7_IMP(IFolderExtractToStreamCallback)
  Z7_IFACE_COM7_IMP(IArchiveOpenCallback)
  Z7_IFACE_COM7_IMP(ICryptoGetTextPassword)

  volatile LONG &_cancelled;
  CMyComPtr<ISequentialOutStream> _stream;
  CPreviewBuffer *_buffer;

public:
  const CPreviewArchive *Archive;
  CByteBuffer Data;
  UInt32 ByteLimit;
  bool PasswordMissing;

  CPreviewCallback(volatile LONG &cancelled):
      _cancelled(cancelled), _buffer(NULL), Archive(NULL), ByteLimit(kMaxImageBytes), PasswordMissing(false) {}

  HRESULT CheckStop() const
    { return ::InterlockedCompareExchange(&_cancelled, 0, 0) ? E_ABORT : S_OK; }
};

Z7_COM7F_IMF(CPreviewCallback::SetTotal(UInt64)) { return CheckStop(); }
Z7_COM7F_IMF(CPreviewCallback::SetCompleted(const UInt64 *)) { return CheckStop(); }
Z7_COM7F_IMF(CPreviewCallback::SetTotal(const UInt64 *, const UInt64 *)) { return CheckStop(); }
Z7_COM7F_IMF(CPreviewCallback::SetCompleted(const UInt64 *, const UInt64 *)) { return CheckStop(); }

Z7_COM7F_IMF(CPreviewCallback::AskOverwrite(const wchar_t *, const FILETIME *, const UInt64 *,
    const wchar_t *, const FILETIME *, const UInt64 *, Int32 *answer))
{
  *answer = NOverwriteAnswer::kNo;
  return E_ABORT;
}

Z7_COM7F_IMF(CPreviewCallback::PrepareOperation(const wchar_t *, Int32, Int32, const UInt64 *))
    { return CheckStop(); }
Z7_COM7F_IMF(CPreviewCallback::MessageError(const wchar_t *)) { return S_OK; }
Z7_COM7F_IMF(CPreviewCallback::SetOperationResult(Int32, Int32)) { return CheckStop(); }

Z7_COM7F_IMF(CPreviewCallback::UseExtractToStream(Int32 *useStream))
{
  *useStream = 1;
  return S_OK;
}

Z7_COM7F_IMF(CPreviewCallback::GetStream7(const wchar_t *, Int32 isDir,
    ISequentialOutStream **outStream, Int32 askMode, IGetProp *getProp))
{
  COM_TRY_BEGIN
  *outStream = NULL;
  _stream.Release();
  _buffer = NULL;
  RINOK(CheckStop())
  if (isDir || askMode != NArchive::NExtract::NAskMode::kExtract)
    return S_OK;

  NWindows::NCOM::CPropVariant size;
  RINOK(getProp->GetProp(kpidSize, &size))
  if (size.vt != VT_UI8 || size.uhVal.QuadPart == 0 || size.uhVal.QuadPart > ByteLimit)
    return S_OK;

  _buffer = new CPreviewBuffer((size_t)size.uhVal.QuadPart);
  _stream = _buffer;
  *outStream = _stream;
  (*outStream)->AddRef();
  return S_OK;
  COM_TRY_END
}

Z7_COM7F_IMF(CPreviewCallback::PrepareOperation7(Int32)) { return CheckStop(); }

Z7_COM7F_IMF(CPreviewCallback::SetOperationResult8(Int32 result, Int32, UInt64))
{
  COM_TRY_BEGIN
  RINOK(CheckStop())
  if (result == NArchive::NExtract::NOperationResult::kOK
      && _buffer && !_buffer->Overflow && _buffer->Size == _buffer->Data.Size())
    Data = _buffer->Data;
  _stream.Release();
  _buffer = NULL;
  return S_OK;
  COM_TRY_END
}

Z7_COM7F_IMF(CPreviewCallback::CryptoGetTextPassword(BSTR *password))
{
  *password = NULL;
  if (!Archive || !Archive->PasswordDefined)
  {
    PasswordMissing = true;
    return E_ACCESSDENIED;
  }
  *password = ::SysAllocString(Archive->Password);
  return *password ? S_OK : E_OUTOFMEMORY;
}

bool ItemPathMatches(IFolderFolder *folder, UInt32 index, const UString &path)
{
  NWindows::NCOM::CPropVariant name, prefix;
  if (folder->GetProperty(index, kpidName, &name) != S_OK || name.vt != VT_BSTR
      || folder->GetProperty(index, kpidPrefix, &prefix) != S_OK)
    return false;

  if (prefix.vt != VT_BSTR || !prefix.bstrVal || !*prefix.bstrVal)
    return path == name.bstrVal;

  UString itemPath(prefix.bstrVal);
  itemPath += name.bstrVal;
  return path == itemPath;
}

HRESULT ExtractPreviewItem(IFolderFolder *root, const UString &folderPath, bool flatMode,
    UInt32 index, const UString &relativePath, CPreviewCallback &callback)
{
  CMyComPtr<IFolderFolder> folder = root;
  unsigned start = 0;
  for (unsigned i = 0; i < folderPath.Len(); ++i)
  {
    if (!IS_PATH_SEPAR(folderPath[i]) && i + 1 != folderPath.Len())
      continue;
    const unsigned end = IS_PATH_SEPAR(folderPath[i]) ? i : i + 1;
    if (end != start)
    {
      UString part;
      part.SetFrom(folderPath.Ptr(start), end - start);
      CMyComPtr<IFolderFolder> child;
      RINOK(folder->BindToFolder(part, &child))
      if (!child)
        return E_FAIL;
      folder = child;
    }
    start = i + 1;
  }

  if (flatMode)
  {
    CMyComPtr<IFolderSetFlatMode> flat;
    RINOK(folder.QueryInterface(IID_IFolderSetFlatMode, &flat))
    RINOK(flat->SetFlatMode(1))
  }
  RINOK(folder->LoadItems())
  UInt32 count = 0;
  RINOK(folder->GetNumberOfItems(&count))
  if (index >= count || !ItemPathMatches(folder, index, relativePath))
  {
    for (index = 0; index < count; ++index)
    {
      if ((index & 255) == 0)
        RINOK(callback.CheckStop())
      if (ItemPathMatches(folder, index, relativePath))
        break;
    }
    if (index == count)
      return E_FAIL;
  }

  CMyComPtr<IArchiveFolder> archive;
  RINOK(folder.QueryInterface(IID_IArchiveFolder, &archive))
  callback.Data.Free();
  RINOK(archive->Extract(&index, 1, 0, 0, NExtract::NPathMode::kCurPaths,
      NExtract::NOverwriteMode::kAsk, NULL, 0, &callback))
  return callback.Data.Size() ? S_OK : E_FAIL;
}

HRESULT CreatePreviewStream(const CByteBuffer &data, CMyComPtr<IStream> &stream)
{
  RINOK(::CreateStreamOnHGlobal(NULL, TRUE, &stream))
  if (data.Size())
    RINOK(stream->Write(data, (ULONG)data.Size(), NULL))
  LARGE_INTEGER start = {};
  return stream->Seek(start, STREAM_SEEK_SET, NULL);
}

// Windows.Data.Pdf ABI declarations used with toolchains without the WinRT PDF headers.
struct IQuickPdfPage;
struct IQuickPdfRenderOptions : IInspectable
{
  struct Rect { float X, Y, Width, Height; };
  STDMETHOD(get_SourceRect)(Rect *) PURE;
  STDMETHOD(put_SourceRect)(Rect) PURE;
  STDMETHOD(get_DestinationWidth)(UINT32 *) PURE;
  STDMETHOD(put_DestinationWidth)(UINT32) PURE;
  STDMETHOD(get_DestinationHeight)(UINT32 *) PURE;
  STDMETHOD(put_DestinationHeight)(UINT32) PURE;
};

struct IQuickPdfPage : IInspectable
{
  struct Size { float Width, Height; };
  STDMETHOD(RenderToStreamAsync)(IInspectable *, IInspectable **) PURE;
  STDMETHOD(RenderWithOptionsToStreamAsync)(IInspectable *, IQuickPdfRenderOptions *, IInspectable **) PURE;
  STDMETHOD(PreparePageAsync)(IInspectable **) PURE;
  STDMETHOD(get_Index)(UINT32 *) PURE;
  STDMETHOD(get_Size)(Size *) PURE;
};

struct IQuickPdfDocument : IInspectable
{
  STDMETHOD(GetPage)(UINT32, IQuickPdfPage **) PURE;
  STDMETHOD(get_PageCount)(UINT32 *) PURE;
};

struct IQuickPdfLoad : IInspectable
{
  STDMETHOD(put_Completed)(IUnknown *) PURE;
  STDMETHOD(get_Completed)(IUnknown **) PURE;
  STDMETHOD(GetResults)(IQuickPdfDocument **) PURE;
};

struct IQuickPdfFactory : IInspectable
{
  STDMETHOD(LoadFromFileAsync)(IInspectable *, IQuickPdfLoad **) PURE;
  STDMETHOD(LoadFromFileWithPasswordAsync)(IInspectable *, HSTRING, IQuickPdfLoad **) PURE;
  STDMETHOD(LoadFromStreamAsync)(IInspectable *, IQuickPdfLoad **) PURE;
};

HRESULT WaitForPdfOperation(IAsyncInfo *info, CPreviewCallback &callback)
{
  const DWORD start = ::GetTickCount();
  for (;;)
  {
    AsyncStatus status;
    RINOK(info->get_Status(&status))
    if (status == AsyncStatus::Completed)
      return S_OK;
    if (status == AsyncStatus::Error)
    {
      HRESULT error;
      RINOK(info->get_ErrorCode(&error))
      return FAILED(error) ? error : E_FAIL;
    }
    if (status == AsyncStatus::Canceled)
      return E_ABORT;
    if (callback.CheckStop() != S_OK || ::GetTickCount() - start >= 15000)
    {
      info->Cancel();
      return E_ABORT;
    }
    ::Sleep(12);
  }
}

struct CWinRtApartment
{
  using EUninitialize = void (WINAPI *)();
  EUninitialize Uninitialize = NULL;
  ~CWinRtApartment() { if (Uninitialize) Uninitialize(); }
};

struct IQuickPdfClosable : IInspectable
{
  STDMETHOD(Close)() PURE;
};

struct CQuickPdfPage
{
  CMyComPtr<IQuickPdfPage> Page;
  ~CQuickPdfPage()
  {
    if (!Page)
      return;
    const GUID closableId = {0x30d5a829, 0x7fa4, 0x4026, {0x83, 0xbb, 0xd7, 0x5b, 0xae, 0x4e, 0xa9, 0x9e}};
    CMyComPtr<IQuickPdfClosable> closable;
    if (SUCCEEDED(Page->QueryInterface(closableId, (void **)&closable)))
      closable->Close();
  }
};

HRESULT DecodePdf(IWICImagingFactory *wic, CPreviewCallback &callback,
    CPreviewPixels &image, UInt32 pageIndex, UInt32 &pageCount, UINT edge)
{
  const HMODULE combase = ::GetModuleHandleW(L"combase.dll");
  NWindows::NDLL::CLibrary shcore;
  if (!combase || !shcore.LoadEx(FTEXT("shcore.dll"), LOAD_LIBRARY_SEARCH_SYSTEM32))
    return E_NOTIMPL;
  const auto initialize = (HRESULT (WINAPI *)(DWORD))::GetProcAddress(combase, "RoInitialize");
  const auto uninitialize = (CWinRtApartment::EUninitialize)::GetProcAddress(combase, "RoUninitialize");
  const auto createString = (HRESULT (WINAPI *)(PCWSTR, UINT32, HSTRING_HEADER *, HSTRING *))
      ::GetProcAddress(combase, "WindowsCreateStringReference");
  const auto getFactory = (HRESULT (WINAPI *)(HSTRING, REFIID, void **))
      ::GetProcAddress(combase, "RoGetActivationFactory");
  const auto activate = (HRESULT (WINAPI *)(HSTRING, IInspectable **))
      ::GetProcAddress(combase, "RoActivateInstance");
  const auto wrapStream = (HRESULT (WINAPI *)(IStream *, DWORD, REFIID, void **))
      ::GetProcAddress(shcore.Get_HMODULE(), "CreateRandomAccessStreamOverStream");
  if (!initialize || !uninitialize || !createString || !getFactory || !activate || !wrapStream)
    return E_NOTIMPL;
  const HRESULT initialized = initialize(1); // RO_INIT_MULTITHREADED
  if (FAILED(initialized))
    return initialized;
  CWinRtApartment apartment;
  apartment.Uninitialize = uninitialize;

  const GUID factoryId = {0x433a0b5f, 0xc007, 0x4788, {0x90, 0xf2, 0x08, 0x14, 0x3d, 0x92, 0x25, 0x99}};
  const GUID streamId = {0x905a0fe1, 0xbc53, 0x11df, {0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda}};
  const GUID optionsId = {0x3c98056f, 0xb7cf, 0x4c29, {0x9a, 0x04, 0x52, 0xd9, 0x02, 0x67, 0xf4, 0x25}};
  static const wchar_t documentClass[] = L"Windows.Data.Pdf.PdfDocument";
  static const wchar_t optionsClass[] = L"Windows.Data.Pdf.PdfPageRenderOptions";
  HSTRING_HEADER documentHeader, optionsHeader;
  HSTRING documentName, optionsName;
  RINOK(createString(documentClass, Z7_ARRAY_SIZE(documentClass) - 1, &documentHeader, &documentName))
  RINOK(createString(optionsClass, Z7_ARRAY_SIZE(optionsClass) - 1, &optionsHeader, &optionsName))
  CMyComPtr<IQuickPdfFactory> factory;
  RINOK(getFactory(documentName, factoryId, (void **)&factory))
  CMyComPtr<IStream> input;
  RINOK(CreatePreviewStream(callback.Data, input))
  CMyComPtr<IInspectable> randomInput;
  RINOK(wrapStream(input, 0, streamId, (void **)&randomInput))
  CMyComPtr<IQuickPdfLoad> load;
  RINOK(factory->LoadFromStreamAsync(randomInput, &load))
  CMyComPtr<IAsyncInfo> loadInfo;
  RINOK(load.QueryInterface(__uuidof(IAsyncInfo), &loadInfo))
  RINOK(WaitForPdfOperation(loadInfo, callback))
  CMyComPtr<IQuickPdfDocument> document;
  const HRESULT loaded = load->GetResults(&document);
  loadInfo->Close();
  RINOK(loaded)
  RINOK(document->get_PageCount(&pageCount))
  CQuickPdfPage current;
  RINOK(document->GetPage(pageIndex, &current.Page))
  IQuickPdfPage *page = current.Page;
  IQuickPdfPage::Size size = {};
  RINOK(page->get_Size(&size))
  if (!(size.Width > 0 && size.Height > 0))
    return E_FAIL;
  CMyComPtr<IInspectable> optionsObject;
  RINOK(activate(optionsName, &optionsObject))
  CMyComPtr<IQuickPdfRenderOptions> options;
  RINOK(optionsObject->QueryInterface(optionsId, (void **)&options))
  if (size.Width > size.Height)
    RINOK(options->put_DestinationWidth(edge))
  else
    RINOK(options->put_DestinationHeight(edge))
  CMyComPtr<IStream> output;
  RINOK(::CreateStreamOnHGlobal(NULL, TRUE, &output))
  CMyComPtr<IInspectable> randomOutput;
  RINOK(wrapStream(output, 0, streamId, (void **)&randomOutput))
  CMyComPtr<IInspectable> render;
  RINOK(page->RenderWithOptionsToStreamAsync(randomOutput, options, &render))
  CMyComPtr<IAsyncInfo> renderInfo;
  RINOK(render.QueryInterface(__uuidof(IAsyncInfo), &renderInfo))
  RINOK(WaitForPdfOperation(renderInfo, callback))
  renderInfo->Close();

  LARGE_INTEGER start = {};
  RINOK(output->Seek(start, STREAM_SEEK_SET, NULL))
  CMyComPtr<IWICBitmapDecoder> decoder;
  RINOK(wic->CreateDecoderFromStream(output, NULL, WICDecodeMetadataCacheOnLoad, &decoder))
  return DecodePreview(wic, decoder, image, edge);
}

struct CPdfPreviewPacket
{
  UInt32 DataSize;
  UInt32 Page;
  UInt32 PageCount;
  UInt32 Width;
  UInt32 Height;
  HRESULT Result;

  Byte *Data() { return (Byte *)(this + 1); }
  Byte *Pixels() { return Data() + DataSize; }
};

const DWORD kPdfPixelBytes = kQuickPreviewEdge * kQuickPreviewEdge * 4;

struct CPdfPreviewMapping
{
  CPdfPreviewPacket *Packet;

  CPdfPreviewMapping(HANDLE mapping, size_t size):
      Packet((CPdfPreviewPacket *)::MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, size)) {}
  ~CPdfPreviewMapping() { if (Packet) ::UnmapViewOfFile(Packet); }
};

struct CPreviewProcessAttributes
{
  LPPROC_THREAD_ATTRIBUTE_LIST List = NULL;
  ~CPreviewProcessAttributes() { if (List) ::DeleteProcThreadAttributeList(List); }
};

HRESULT RenderPdfInWorker(CPreviewCallback &callback, CPreviewPixels &image, UInt32 page, UInt32 &pageCount)
{
  if (!callback.Data.Size() || callback.Data.Size() > kMaxImageBytes)
    return E_FAIL;
  const DWORD total = (DWORD)sizeof(CPdfPreviewPacket) + (DWORD)callback.Data.Size() + kPdfPixelBytes;
  SECURITY_ATTRIBUTES inherit = {sizeof(inherit), NULL, TRUE};
  NWindows::CHandle mapping, ready;
  mapping.Attach(::CreateFileMappingW(INVALID_HANDLE_VALUE, &inherit, PAGE_READWRITE, 0, total, NULL));
  ready.Attach(::CreateEventW(&inherit, TRUE, FALSE, NULL));
  if (!mapping || !ready)
    return E_FAIL;
  CPdfPreviewMapping view(mapping, total);
  if (!view.Packet)
    return E_FAIL;
  CPdfPreviewPacket &packet = *view.Packet;
  packet.DataSize = (UInt32)callback.Data.Size();
  packet.Page = page;
  packet.Result = E_FAIL;
  memcpy(packet.Data(), callback.Data, packet.DataSize);

  FString module;
  if (!NWindows::NDLL::MyGetModuleFileName(module))
    return E_FAIL;
  const UString application = fs2us(module);
  UString command(L"\"");
  command += application;
  command += L"\" --render-preview-pdf ";
  command.Add_UInt64((UInt64)(UINT_PTR)(HANDLE)mapping);
  command.Add_Space();
  command.Add_UInt64((UInt64)(UINT_PTR)(HANDLE)ready);

  HANDLE inherited[] = {mapping, ready};
  SIZE_T attributeSize = 0;
  ::InitializeProcThreadAttributeList(NULL, 1, 0, &attributeSize);
  if (!attributeSize)
    return E_FAIL;
  CByteBuffer attributeStorage(attributeSize);
  CPreviewProcessAttributes attributes;
  LPPROC_THREAD_ATTRIBUTE_LIST list = (LPPROC_THREAD_ATTRIBUTE_LIST)(Byte *)attributeStorage;
  if (!::InitializeProcThreadAttributeList(list, 1, 0, &attributeSize))
    return E_FAIL;
  attributes.List = list;
  if (!::UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
      inherited, sizeof(inherited), NULL, NULL))
    return E_FAIL;
  STARTUPINFOEXW startup = {};
  startup.StartupInfo.cb = sizeof(startup);
  startup.StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
  startup.StartupInfo.wShowWindow = SW_HIDE;
  startup.lpAttributeList = list;
  PROCESS_INFORMATION child = {};
  if (!::CreateProcessW(application, command.GetBuf(), NULL, NULL, TRUE,
      CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, NULL, NULL, &startup.StartupInfo, &child))
    return HRESULT_FROM_WIN32(::GetLastError());
  NWindows::CHandle process;
  process.Attach(child.hProcess);
  ::CloseHandle(child.hThread);

  const DWORD start = ::GetTickCount();
  const HANDLE events[] = {ready, process};
  DWORD status;
  do
  {
    status = ::WaitForMultipleObjects(Z7_ARRAY_SIZE(events), events, FALSE, 30);
  }
  while (status == WAIT_TIMEOUT && callback.CheckStop() == S_OK && ::GetTickCount() - start < 32000);

  // The system PDF runtime can stall during DLL shutdown after delivering the page.
  // Only the renderer process created for this request is stopped here.
  if (::WaitForSingleObject(process, status == WAIT_OBJECT_0 ? 150 : 0) == WAIT_TIMEOUT)
  {
    ::TerminateProcess(process, status == WAIT_OBJECT_0 ? 0 : 1);
    ::WaitForSingleObject(process, 1000);
  }
  if (status != WAIT_OBJECT_0)
    return status == WAIT_TIMEOUT ? E_ABORT : E_FAIL;
  RINOK(packet.Result)
  if (packet.Width == 0 || packet.Width > kQuickPreviewEdge || packet.Height == 0
      || packet.Height > kQuickPreviewEdge || packet.DataSize != callback.Data.Size())
    return E_FAIL;
  image.Width = packet.Width;
  image.Height = packet.Height;
  image.Pixels.CopyFrom(packet.Pixels(), (size_t)packet.Width * packet.Height * 4);
  pageCount = packet.PageCount;
  return S_OK;
}

HRESULT OpenOfficeXml(const CByteBuffer &data, CMyComPtr<IXmlReader> &reader)
{
  CMyComPtr<IStream> stream;
  RINOK(CreatePreviewStream(data, stream))
  RINOK(::CreateXmlReader(__uuidof(IXmlReader), (void **)&reader, NULL))
  RINOK(reader->SetProperty(XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit))
  return reader->SetInput(stream);
}

HRESULT DecodeSheetPreview(IFolderFolder *root, const wchar_t *part, CPreviewCallback &callback, UString &text)
{
  UStringVector strings;
  if (ExtractPreviewItem(root, UString(), true, (UInt32)-1, UString(L"xl\\sharedStrings.xml"), callback) == S_OK)
  {
    CMyComPtr<IXmlReader> reader;
    RINOK(OpenOfficeXml(callback.Data, reader))
    UString value;
    XmlNodeType kind;
    bool inText = false;
    while (reader->Read(&kind) == S_OK && strings.Size() < 16384)
    {
      RINOK(callback.CheckStop())
      if (kind == XmlNodeType_Element || kind == XmlNodeType_EndElement)
      {
        const wchar_t *name;
        RINOK(reader->GetLocalName(&name, NULL))
        if (wcscmp(name, L"t") == 0)
          inText = kind == XmlNodeType_Element && !reader->IsEmptyElement();
        if ((kind == XmlNodeType_EndElement || reader->IsEmptyElement()) && wcscmp(name, L"si") == 0)
        {
          strings.Add(value);
          value.Empty();
        }
      }
      else if (inText && (kind == XmlNodeType_Text || kind == XmlNodeType_CDATA || kind == XmlNodeType_Whitespace))
      {
        const wchar_t *chunk;
        RINOK(reader->GetValue(&chunk, NULL))
        value += chunk;
      }
    }
  }

  RINOK(ExtractPreviewItem(root, UString(), true, (UInt32)-1, UString(part), callback))
  CMyComPtr<IXmlReader> reader;
  RINOK(OpenOfficeXml(callback.Data, reader))
  XmlNodeType kind;
  bool shared = false;
  bool inValue = false;
  bool previousCell = false;
  while (reader->Read(&kind) == S_OK && text.Len() < 32768)
  {
    RINOK(callback.CheckStop())
    if (kind == XmlNodeType_Element || kind == XmlNodeType_EndElement)
    {
      const wchar_t *name;
      RINOK(reader->GetLocalName(&name, NULL))
      if (wcscmp(name, L"c") == 0 && kind == XmlNodeType_Element)
      {
        if (previousCell)
          text += L"    ";
        previousCell = true;
        shared = false;
        if (reader->MoveToAttributeByName(L"t", NULL) == S_OK)
        {
          const wchar_t *type;
          RINOK(reader->GetValue(&type, NULL))
          shared = wcscmp(type, L"s") == 0;
          RINOK(reader->MoveToElement())
        }
      }
      else if (wcscmp(name, L"v") == 0 || wcscmp(name, L"t") == 0)
        inValue = kind == XmlNodeType_Element && !reader->IsEmptyElement();
      else if (kind == XmlNodeType_EndElement && wcscmp(name, L"row") == 0)
      {
        text.Add_LF();
        previousCell = false;
      }
    }
    else if (inValue && (kind == XmlNodeType_Text || kind == XmlNodeType_CDATA || kind == XmlNodeType_Whitespace))
    {
      const wchar_t *value;
      RINOK(reader->GetValue(&value, NULL))
      if (!shared)
        text += value;
      else
      {
        wchar_t *end;
        const unsigned long index = wcstoul(value, &end, 10);
        if (*value && !*end && index < strings.Size())
          text += strings[(unsigned)index];
      }
    }
  }
  return S_OK;
}

HRESULT DecodeOfficePreview(const wchar_t *part, CPreviewCallback &callback, UString &text)
{
  CMyComPtr<ISequentialInStream> contents;
  Create_BufInStream_WithNewBuffer(callback.Data, &contents);
  CMyComPtr<IInStream> source;
  RINOK(contents.QueryInterface(IID_IInStream, &source))
  CMyComPtr<IInFolderArchive> zip = new CAgent;
  callback.Archive = NULL;
  RINOK(zip->Open(source, L"preview.zip", L"zip", NULL, &callback))
  CMyComPtr<IFolderFolder> root;
  RINOK(zip->BindToRootFolder(&root))
  callback.ByteLimit = kMaxTextBytes;
  if (part[0] == L'x')
    return DecodeSheetPreview(root, part, callback, text);
  RINOK(ExtractPreviewItem(root, UString(), true, (UInt32)-1, UString(part), callback))
  CMyComPtr<IXmlReader> reader;
  RINOK(OpenOfficeXml(callback.Data, reader))
  const unsigned limit = 32768;
  bool readText = false;
  XmlNodeType kind;
  HRESULT result;
  while ((result = reader->Read(&kind)) == S_OK && text.Len() < limit)
  {
    RINOK(callback.CheckStop())
    if (kind == XmlNodeType_Element || kind == XmlNodeType_EndElement)
    {
      const wchar_t *name;
      RINOK(reader->GetLocalName(&name, NULL))
      readText = kind == XmlNodeType_Element && wcscmp(name, L"t") == 0 && !reader->IsEmptyElement();
      if (kind == XmlNodeType_EndElement && wcscmp(name, L"p") == 0 && !text.IsEmpty() && text.Back() != L'\n')
        text.Add_LF();
    }
    else if (readText && (kind == XmlNodeType_Text || kind == XmlNodeType_Whitespace || kind == XmlNodeType_CDATA))
    {
      const wchar_t *value;
      UINT length;
      RINOK(reader->GetValue(&value, &length))
      UString chunk;
      chunk.SetFrom(value, MyMin(length, limit - text.Len()));
      text += chunk;
    }
  }
  if (FAILED(result))
    return result;
  return S_OK;
}

class CPreviewJob
{
  volatile LONG _cancelled;

  HRESULT ReadFileBytes(UInt32 limit, CByteBuffer &data)
  {
    WIN32_FILE_ATTRIBUTE_DATA info;
    if (!::GetFileAttributesExW(Request.Path, GetFileExInfoStandard, &info)
        || info.nFileSizeHigh || info.nFileSizeLow > limit)
      return E_FAIL;
    data.Alloc(info.nFileSizeLow);
    HANDLE file = ::CreateFileW(Request.Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
      return E_FAIL;
    DWORD size = 0;
    const BOOL read = info.nFileSizeLow == 0 || ::ReadFile(file, data, info.nFileSizeLow, &size, NULL);
    ::CloseHandle(file);
    return read && size == info.nFileSizeLow ? S_OK : E_FAIL;
  }

  HRESULT Process(CPreviewCallback &callback)
  {
    const wchar_t *officePart = OfficePreviewPart(Request.Name);
    const bool office = officePart || (Request.Quick && IsPreviewOffice(Request.Name));
    const bool pdf = Request.Quick && IsPreviewPdf(Request.Name);
    Image.IsText = officePart || IsPreviewText(Request.Name);
    const bool useWic = !office && !Image.IsText && !pdf;
    const UInt32 byteLimit = office ? kMaxOfficeBytes : (Image.IsText ? kMaxTextBytes : kMaxImageBytes);
    CMyComPtr<IWICImagingFactory> factory;
    if (useWic)
      RINOK(::CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
          IID_IWICImagingFactory, (void **)&factory))
    CMyComPtr<IWICBitmapDecoder> decoder;

    if (Request.Archives.IsEmpty())
    {
      if (!Image.IsText && !office && !pdf)
      {
        WIN32_FILE_ATTRIBUTE_DATA info;
        if (!::GetFileAttributesExW(Request.Path, GetFileExInfoStandard, &info)
            || info.nFileSizeHigh || info.nFileSizeLow > byteLimit)
          return E_FAIL;
        RINOK(factory->CreateDecoderFromFilename(Request.Path, NULL, GENERIC_READ,
            WICDecodeMetadataCacheOnDemand, &decoder))
        return DecodePreview(factory, decoder, Image, ImageEdge);
      }
      RINOK(ReadFileBytes(byteLimit, callback.Data))
    }
    else
    {
      CMyComPtr<IFolderFolder> root;
      CMyComPtr<IInStream> source;
      UInt32 nestedBudget = kMaxNestedBytes;
      FOR_VECTOR (i, Request.Archives)
      {
        RINOK(callback.CheckStop())
        const CPreviewArchive &level = Request.Archives[i];
        if (i != 0)
        {
          callback.ByteLimit = nestedBudget;
          RINOK(ExtractPreviewItem(root, UString(), true, (UInt32)-1, level.Path, callback))
          nestedBudget -= (UInt32)callback.Data.Size();
          CMyComPtr<ISequentialInStream> stream;
          Create_BufInStream_WithNewBuffer(callback.Data, &stream);
          source.Release();
          RINOK(stream.QueryInterface(IID_IInStream, &source))
          callback.Data.Free();
        }
        root.Release();
        callback.Archive = &level;
        CMyComPtr<IInFolderArchive> archive = new CAgent;
        RINOK(archive->Open(source, level.Path, L"", NULL, &callback))
        RINOK(archive->BindToRootFolder(&root))
      }
      callback.ByteLimit = byteLimit;
      RINOK(ExtractPreviewItem(root, Request.FolderPath, Request.FlatMode,
          Request.Index, Request.RelativePath, callback))
    }
    RINOK(callback.CheckStop())
    if (pdf)
      return RenderPdfInWorker(callback, Image, Request.Page, PageCount);
    if (office)
    {
      if (Request.Quick)
        OfficeBytes = callback.Data;
      const HRESULT result = officePart ? DecodeOfficePreview(officePart, callback, Image.Text) : E_NOTIMPL;
      OfficeTextReady = result == S_OK;
      return Request.Quick && OfficeBytes.Size() ? S_OK : result;
    }
    if (Image.IsText)
    {
      DecodePreviewText(callback.Data, (unsigned)callback.Data.Size(), Image.Text);
      return S_OK;
    }
    CMyComPtr<IWICStream> stream;
    RINOK(factory->CreateStream(&stream))
    RINOK(stream->InitializeFromMemory(callback.Data, (DWORD)callback.Data.Size()))
    RINOK(factory->CreateDecoderFromStream(stream, NULL, WICDecodeMetadataCacheOnDemand, &decoder))
    return DecodePreview(factory, decoder, Image, ImageEdge);
  }

  static THREAD_FUNC_DECL Run(void *param)
  {
    CPreviewJob &job = *(CPreviewJob *)param;
    if (SUCCEEDED(::CoInitializeEx(NULL, COINIT_MULTITHREADED)))
    {
      try
      {
        CPreviewCallback *spec = new CPreviewCallback(job._cancelled);
        CMyComPtr<IFolderArchiveExtractCallback> callback = spec;
        if (job.Process(*spec) == S_OK)
          job.State = kReady;
        else if (spec->PasswordMissing)
          job.State = kPasswordRequired;
      }
      catch (...) {}
      ::CoUninitialize();
    }
    return 0;
  }

public:
  CImagePreviewRequest Request;
  CPreviewPixels Image;
  UINT ImageEdge;
  UInt32 PageCount = 0;
  CByteBuffer OfficeBytes;
  bool OfficeTextReady = false;
  EPreviewState State;
  NWindows::CThread Thread;

  CPreviewJob(const CImagePreviewRequest &request, UINT edge = kPreviewEdge):
      _cancelled(0), Request(request), ImageEdge(edge), State(kUnavailable) {}
  bool Start() { return Thread.Create(Run, this) == 0; }
  void Cancel() { ::InterlockedExchange(&_cancelled, 1); }
  bool Finished() { return ::WaitForSingleObject(Thread, 0) == WAIT_OBJECT_0; }
};

} // namespace

int RunQuickPdfPreviewWorker(const wchar_t *arguments)
{
  const wchar_t *end;
  const UInt64 mappingValue = ConvertStringToUInt64(arguments, &end);
  if (end == arguments || *end != L' ' || !mappingValue || mappingValue > (UInt64)(UINT_PTR)-1)
    return 1;
  arguments = end + 1;
  const UInt64 readyValue = ConvertStringToUInt64(arguments, &end);
  if (end == arguments || *end || !readyValue || readyValue > (UInt64)(UINT_PTR)-1)
    return 1;
  NWindows::CHandle mapping, ready;
  mapping.Attach((HANDLE)(UINT_PTR)mappingValue);
  ready.Attach((HANDLE)(UINT_PTR)readyValue);
  CPdfPreviewMapping header(mapping, sizeof(CPdfPreviewPacket));
  if (!header.Packet)
    return 1;
  const UInt32 size = header.Packet->DataSize;
  if (!size || size > kMaxImageBytes)
    return 1;
  CPdfPreviewMapping view(mapping, sizeof(CPdfPreviewPacket) + size + kPdfPixelBytes);
  if (!view.Packet)
    return 1;

  CPdfPreviewPacket &packet = *view.Packet;
  const HRESULT initialized = ::CoInitializeEx(NULL, COINIT_MULTITHREADED);
  if (FAILED(initialized))
    packet.Result = initialized;
  else
  {
    try
    {
      CMyComPtr<IWICImagingFactory> factory;
      packet.Result = ::CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
          IID_IWICImagingFactory, (void **)&factory);
      if (packet.Result == S_OK)
      {
        volatile LONG cancelled = 0;
        CPreviewCallback *spec = new CPreviewCallback(cancelled);
        CMyComPtr<IFolderArchiveExtractCallback> callback = spec;
        spec->Data.CopyFrom(packet.Data(), size);
        CPreviewPixels image;
        packet.Result = DecodePdf(factory, *spec, image, packet.Page, packet.PageCount, kQuickPreviewEdge);
        if (packet.Result == S_OK && image.Pixels.Size() <= kPdfPixelBytes)
        {
          packet.Width = image.Width;
          packet.Height = image.Height;
          memcpy(packet.Data() + size, image.Pixels, image.Pixels.Size());
        }
      }
    }
    catch (...)
    {
      packet.Result = E_FAIL;
    }
    ::CoUninitialize();
  }
  ::SetEvent(ready);
  return packet.Result == S_OK ? 0 : 1;
}

bool CPanel::GetImagePreviewRequest(const CImagePreviewRequest &previous,
    CImagePreviewRequest &request, int hoverRow, bool quick) const
{
  request.Panel = this;
  request.Quick = quick;
  request.Revision = _imagePreviewRevision;
  int selected = -1;
  if (_folder && _listView)
  {
    const int focused = _listView.GetFocusedItem();
    const int firstSelected = _listView.GetNextSelectedItem(-1);
    selected = hoverRow >= 0 ? hoverRow : firstSelected;
    if (quick && hoverRow < 0 && _mySelectMode)
    {
      selected = -1;
      const int count = _listView.GetItemCount();
      for (int row = 0; row < count; ++row)
      {
        const unsigned index = GetRealItemIndex(row);
        if (index >= _selectedStatusVector.Size() || !_selectedStatusVector[index])
          continue;
        if (selected < 0 || row == focused)
          selected = row;
        if (row == focused)
          break;
      }
    }
    else if (hoverRow < 0 && focused >= 0
        && ((!quick && firstSelected < 0) || ListView_GetItemState((HWND)_listView, focused, LVIS_SELECTED)))
      selected = focused;
  }
  if (selected >= 0)
    request.Index = GetRealItemIndex(selected);
  if (request.Panel == previous.Panel && request.Revision == previous.Revision
      && request.Index == previous.Index)
    return false;
  if (!_folder || !_listView)
    return true;
  if (selected < 0)
    return true;

  const UInt32 index = request.Index;
  if (index == kParentIndex || IsItem_Folder(index))
    return true;

  request.Name = GetItemName(index);
  request.Path = IsFSFolder() ? GetItemFullPath(index) : _currentFolderPrefix + GetItemRelPath(index);
  request.State = kUnsupported;
  const wchar_t *officePart = OfficePreviewPart(request.Name);
  const bool office = officePart || (quick && IsPreviewOffice(request.Name));
  const bool isText = IsPreviewText(request.Name);
  const bool pdf = quick && IsPreviewPdf(request.Name);
  if ((!office && !isText && !pdf && !IsPreviewImage(request.Name)) || IsItem_AltStream(index))
    return true;
  const UInt64 size = GetItemSize(index);
  if (size > (office ? kMaxOfficeBytes : (isText ? kMaxTextBytes : kMaxImageBytes)))
  {
    request.State = kOversized;
    return true;
  }
  if (size == 0 && !isText)
  {
    request.State = kUnavailable;
    return true;
  }
  if (IsFSFolder())
  {
    request.State = kLoading;
    return true;
  }
  if (_parentFolders.IsEmpty() || IsHashFolder())
    return true;

  const CFolderLink &current = _parentFolders.Back();
  if (!current.UsePassword && GetItem_BoolProp(index, kpidEncrypted))
  {
    request.State = kPasswordRequired;
    return true;
  }
  unsigned first = _parentFolders.Size() - 1;
  while (first > 0 && _parentFolders[first].IsVirtual)
    --first;
  if (_parentFolders[first].IsVirtual || _parentFolders[first].FilePath.IsEmpty())
  {
    request.State = kUnavailable;
    return true;
  }
  for (unsigned i = first; i < _parentFolders.Size(); ++i)
  {
    const CFolderLink &link = _parentFolders[i];
    CPreviewArchive &archive = request.Archives.AddNew();
    archive.Path = i == first ? fs2us(link.FilePath) : link.ParentFolderPath + link.RelPath;
    archive.Password = link.Password;
    archive.PasswordDefined = link.UsePassword;
  }

  request.FolderPath = GetFolderPath(_folder);
  request.RelativePath = GetItemRelPath(index);
  request.FlatMode = _flatMode;
  request.State = kLoading;
  return true;
}

static CImagePreviewRequest BuildFileBoxPreviewRequest(const UString &path, bool quick)
{
  CImagePreviewRequest request;
  request.Quick = quick;
  request.Revision = GetFileBoxRevision();
  request.Name = path.Ptr((unsigned)(path.ReverseFind_PathSepar() + 1));
  request.Path = path;
  const bool office = quick && IsPreviewOffice(request.Name);
  const bool pdf = quick && IsPreviewPdf(request.Name);
  const bool text = quick && IsPreviewText(request.Name);
  if (!office && !pdf && !text && !IsPreviewImage(request.Name))
  {
    request.State = kUnsupported;
    return request;
  }
  WIN32_FILE_ATTRIBUTE_DATA info;
  if (!::GetFileAttributesExW(path, GetFileExInfoStandard, &info))
  {
    request.State = kUnavailable;
    return request;
  }
  if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
  {
    request.Name.Empty();
    return request;
  }
  request.State = info.nFileSizeHigh || info.nFileSizeLow > (office ? kMaxOfficeBytes : text ? kMaxTextBytes : kMaxImageBytes)
      ? kOversized : kLoading;
  return request;
}

static HICON MakeCompactThumbnailIcon(const CPreviewPixels &pixels, int width, int height)
{
  if (!pixels.Width || !pixels.Height || width <= 0 || height <= 0)
    return NULL;
  const int imageWidth = MyMin(width, MulDiv(height, pixels.Width, pixels.Height));
  const int imageHeight = MulDiv(imageWidth, pixels.Height, pixels.Width);
  if (imageWidth <= 0 || imageHeight <= 0)
    return NULL;

  const unsigned maskStride = ((unsigned)width + 15) / 16 * 2;
  CByteBuffer maskPixels(maskStride * (unsigned)height);
  Byte *mask = maskPixels;
  memset(mask, 0xff, maskPixels.Size());
  BITMAPINFO info = {};
  info.bmiHeader.biSize = sizeof(info.bmiHeader);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = -height;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  void *surface = NULL;
  HBITMAP color = ::CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &surface, NULL, 0);
  if (!color)
    return NULL;

  UInt32 *dest = (UInt32 *)surface;
  memset(dest, 0, (size_t)width * height * sizeof(UInt32));
  const UInt32 *source = (const UInt32 *)(const Byte *)pixels.Pixels;
  const int left = (width - imageWidth) / 2;
  const int top = (height - imageHeight) / 2;
  for (int y = 0; y < imageHeight; ++y)
  {
    for (int x = 0; x < imageWidth; ++x)
    {
      const unsigned ix = (unsigned)(left + x);
      const int iy = top + y;
      dest[iy * width + ix] = 0xff000000 |
          source[((unsigned)y * pixels.Height / imageHeight) * pixels.Width
              + (unsigned)x * pixels.Width / imageWidth];
      mask[iy * maskStride + ix / 8] &= (Byte)~(0x80 >> (ix % 8));
    }
  }
  const HBITMAP maskBitmap = ::CreateBitmap(width, height, 1, 1, mask);
  HICON icon = NULL;
  if (maskBitmap)
  {
    ICONINFO iconInfo = {};
    iconInfo.fIcon = TRUE;
    iconInfo.hbmMask = maskBitmap;
    iconInfo.hbmColor = color;
    icon = ::CreateIconIndirect(&iconInfo);
    ::DeleteObject(maskBitmap);
  }
  ::DeleteObject(color);
  return icon;
}

class CImagePreviewPane Z7_final: public NWindows::NControl::CWindow2
{
  CApp &_app;
  HWND _extractItem = NULL;
  HWND _testItem = NULL;
  HFONT _font;
  HFONT _titleFont;
  const bool _quick;
  HWND _text = NULL;
  HWND _markdown = NULL;
  bool _markdownVisible = false;
  bool _markdownHasTables = false;
  int _markdownWidth = 0;
  HWND _officeHost = NULL;
  HWND _previous = NULL;
  HWND _next = NULL;
  HWND _returnFocus = NULL;
  UInt32 _pageCount = 0;
  int _quickZoom = 100;
  int _zoomWheelDelta = 0;
  int _scrollWheelDelta = 0;
  POINT _imagePan = {};
  HFONT _zoomTextFont = NULL;
  CMyComPtr<IPreviewHandler> _officeHandler;
  CImagePreviewRequest _selection;
  CPreviewJob *_job;
  CPreviewPixels _image;
  EPreviewState _state;
  bool _needsJob;
  DWORD _highlightStart;
  const bool _hover;
  HWND _hoverList;
  int _hoverRow;
  DWORD _hoverStart;
  const CPanel *_thumbnailPanel = NULL;
  UInt32 _thumbnailRevision = 0;
  std::unique_ptr<CPreviewJob> _thumbnailJob;
  std::map<UInt32, int> _thumbnails;
  std::deque<UInt32> _thumbnailOrder;
  HIMAGELIST _thumbnailSlots = NULL;
  CRecordVector<int> _freeThumbnailSlots;
  UInt32 _fileBoxPreviewRevision = (UInt32)-1;
  unsigned _fileBoxNextSlot = 0;
  unsigned _fileBoxJobSlot = 0;
  CPreviewPixels _fileBoxPreviews[CApp::kFileBoxStackLimit];
  std::unique_ptr<CPreviewJob> _fileBoxCoverJob;

  void PollFileBoxCover()
  {
    const UInt32 revision = GetFileBoxRevision();
    if (_fileBoxPreviewRevision != revision)
    {
      _fileBoxPreviewRevision = revision;
      _fileBoxNextSlot = 0;
      for (auto &preview : _fileBoxPreviews)
        preview = CPreviewPixels();
      if (_fileBoxCoverJob)
        _fileBoxCoverJob->Cancel();
      ::InvalidateRect(_app._window, NULL, TRUE);
    }
    if (_fileBoxCoverJob)
    {
      if (!_fileBoxCoverJob->Finished())
        return;
      if (_fileBoxCoverJob->Request.Revision == revision && _fileBoxCoverJob->State == kReady)
      {
        _fileBoxPreviews[_fileBoxJobSlot] = _fileBoxCoverJob->Image;
        ::InvalidateRect(_app._window, NULL, TRUE);
      }
      _fileBoxCoverJob.reset();
    }

    const UStringVector &paths = GetFileBoxReferences();
    while (_fileBoxNextSlot < paths.Size() && _fileBoxNextSlot < CApp::kFileBoxStackLimit)
    {
      const unsigned slot = _fileBoxNextSlot++;
      const CImagePreviewRequest request = BuildFileBoxPreviewRequest(paths[slot], false);
      if (request.State != kLoading)
        continue;
      std::unique_ptr<CPreviewJob> job(new CPreviewJob(request, 480));
      if (job->Start())
      {
        _fileBoxJobSlot = slot;
        _fileBoxCoverJob = std::move(job);
        return;
      }
    }
  }

  void PollThumbnails()
  {
    CPanel &panel = _app.GetFocusedPanel();
    const CPanel *active = panel.IsCompactThumbnailView() && panel._compactThumbnailSlots ? &panel : NULL;
    if (active != _thumbnailPanel || (active && _thumbnailRevision != panel._imagePreviewRevision))
    {
      _thumbnailPanel = active;
      _thumbnailRevision = panel._imagePreviewRevision;
      if (active && _thumbnailSlots != panel._compactThumbnailSlots)
      {
        _thumbnailSlots = panel._compactThumbnailSlots;
        _freeThumbnailSlots.Clear();
      }
      else
        for (const auto &thumbnail : _thumbnails)
          if (thumbnail.second >= 0)
            _freeThumbnailSlots.Add(thumbnail.second);
      _thumbnails.clear();
      _thumbnailOrder.clear();
      if (_thumbnailJob)
        _thumbnailJob->Cancel();
    }
    if (_thumbnailJob && _thumbnailJob->Finished())
    {
      const CPreviewJob &done = *_thumbnailJob;
      if (active && done.Request.Panel == active && done.Request.Revision == _thumbnailRevision)
      {
        const UInt32 index = done.Request.Index;
        int reusable = -1;
        if (_thumbnails.size() >= 256)
        {
          const UInt32 previous = _thumbnailOrder.front();
          reusable = _thumbnails[previous];
          if (reusable >= 0)
            panel.RestoreCompactFallbackIcon(previous);
          _thumbnails.erase(previous);
          _thumbnailOrder.pop_front();
        }
        int slot = -1;
        int width = 0;
        int height = 0;
        if (done.State == kReady && ImageList_GetIconSize(panel._compactThumbnailSlots, &width, &height))
        {
          const HICON image = MakeCompactThumbnailIcon(done.Image, width, height);
          if (image)
          {
            if (reusable < 0 && !_freeThumbnailSlots.IsEmpty())
            {
              reusable = _freeThumbnailSlots.Back();
              _freeThumbnailSlots.DeleteBack();
            }
            slot = panel.SetCompactThumbnailIcon(index, image, reusable);
            ::DestroyIcon(image);
          }
        }
        if (slot < 0 && reusable >= 0)
          _freeThumbnailSlots.Add(reusable);
        _thumbnailOrder.push_back(index);
        _thumbnails[index] = slot;
        ::InvalidateRect(panel._listView, NULL, FALSE);
      }
      _thumbnailJob.reset();
    }
    if (!active || _thumbnailJob || !::IsWindowEnabled(_app._window))
      return;

    const HWND list = panel._listView;
    const UINT flags = LVNI_VISIBLEORDER | LVNI_VISIBLEONLY;
    for (int row = ListView_GetNextItem(list, -1, flags); row >= 0;
        row = ListView_GetNextItem(list, row, flags))
    {
      const UInt32 index = panel.GetRealItemIndex(row);
      if (index == kParentIndex || _thumbnails.find(index) != _thumbnails.end()
          || panel.IsItem_Folder(index) || !IsPreviewImage(panel.GetItemName(index)))
        continue;
      CImagePreviewRequest request;
      if (panel.GetImagePreviewRequest(CImagePreviewRequest(), request, row) && request.State == kLoading)
      {
        std::unique_ptr<CPreviewJob> job(new CPreviewJob(request, 160));
        if (job->Start())
          _thumbnailJob = std::move(job);
        return;
      }
    }
  }

  bool GetHoverRow(int &row)
  {
    POINT point;
    ::GetCursorPos(&point);
    HWND main = _app._window;
    const HWND foreground = ::GetForegroundWindow();
    if (!_app.IsHoverPreviewEnabled() || foreground != main || !::IsWindowEnabled(main)
        || ::GetCapture() || ::GetAsyncKeyState(VK_LBUTTON) < 0 || ::GetAsyncKeyState(VK_RBUTTON) < 0)
    {
      _hoverList = NULL;
      return false;
    }

    const CPanel &panel = _app.GetFocusedPanel();
    const HWND list = panel._listView;
    if (::WindowFromPoint(point) != list)
    {
      _hoverList = NULL;
      return false;
    }
    LVHITTESTINFO hit = {};
    hit.pt = point;
    ::ScreenToClient(list, &hit.pt);
    row = ListView_HitTest(list, &hit);
    if (row < 0 || !(hit.flags & LVHT_ONITEM))
    {
      _hoverList = NULL;
      return false;
    }

    const DWORD now = ::GetTickCount();
    if (_hoverList != list || _hoverRow != row)
    {
      const bool visible = ::IsWindowVisible(*this) != FALSE;
      _hoverList = list;
      _hoverRow = row;
      _hoverStart = visible ? now - 900 : now;
    }
    return now - _hoverStart >= 900;
  }

  void ShowHover()
  {
    POINT point;
    ::GetCursorPos(&point);
    MONITORINFO monitor = {};
    monitor.cbSize = sizeof(monitor);
    if (!::GetMonitorInfo(::MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST), &monitor))
      return;
    const RECT &area = monitor.rcWork;
    const int width = MyMin((int)(area.right - area.left), NPawzipStyle::Scale(330));
    const int height = MyMin((int)(area.bottom - area.top), NPawzipStyle::Scale(290));
    const int gap = NPawzipStyle::Scale(18);
    const int x = point.x + gap + width <= area.right ? point.x + gap : MyMax(area.left, point.x - width - gap);
    const int y = MyMax(area.top, MyMin(point.y + gap, area.bottom - height));
    ::SetWindowPos(*this, HWND_TOP, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
  }

  void StartHighlight()
  {
    const UINT kGetClientAreaAnimation = 0x1042; // SPI_GETCLIENTAREAANIMATION
    BOOL animations = FALSE;
    if (NPawzipStyle::IsHighContrast()
        || !::SystemParametersInfo(kGetClientAreaAnimation, 0, &animations, 0) || !animations)
      return;
    _highlightStart = ::GetTickCount();
    ::SetTimer(*this, kHighlightTimer, 16, NULL);
  }

  void UnloadOfficePreview()
  {
    if (_officeHandler)
    {
      _officeHandler->Unload();
      _officeHandler.Release();
    }
    if (_officeHost)
      ::ShowWindow(_officeHost, SW_HIDE);
  }

  bool ShowOfficePreview(const CByteBuffer &bytes)
  {
    if (!_officeHost || !bytes.Size())
      return false;
    const int dot = _selection.Name.ReverseFind_Dot();
    if (dot < 0)
      return false;

    static const wchar_t category[] = L"{8895b1c6-b41f-4c1c-a562-0d564250836f}";
    wchar_t id[64];
    DWORD length = Z7_ARRAY_SIZE(id);
    NWindows::NDLL::CLibrary shlwapi;
    if (!shlwapi.LoadEx(FTEXT("shlwapi.dll"), LOAD_LIBRARY_SEARCH_SYSTEM32))
      return false;
    const auto queryAssociation = (decltype(&::AssocQueryStringW))
        ::GetProcAddress(shlwapi.Get_HMODULE(), "AssocQueryStringW");
    if (!queryAssociation || queryAssociation(ASSOCF_NONE, ASSOCSTR_SHELLEXTENSION,
        _selection.Name.Ptr(dot), category, id, &length) != S_OK)
      return false;
    CLSID clsid;
    if (FAILED(::CLSIDFromString(id, &clsid)))
      return false;
    CMyComPtr<IPreviewHandler> handler;
    if (FAILED(::CoCreateInstance(clsid, NULL, CLSCTX_LOCAL_SERVER,
        __uuidof(IPreviewHandler), (void **)&handler)))
      return false;
    CMyComPtr<IInitializeWithStream> initializer;
    if (FAILED(handler.QueryInterface(__uuidof(IInitializeWithStream), &initializer)))
      return false;
    CMyComPtr<IStream> stream;
    if (FAILED(CreatePreviewStream(bytes, stream)) || FAILED(initializer->Initialize(stream, STGM_READ)))
      return false;

    RECT bounds;
    ::GetClientRect(_officeHost, &bounds);
    if (FAILED(handler->SetWindow(_officeHost, &bounds)) || FAILED(handler->DoPreview()))
    {
      handler->Unload();
      return false;
    }
    _officeHandler = handler;
    ::ShowWindow(_officeHost, SW_SHOWNA);
    return true;
  }

  RECT QuickCard(const RECT &client) const
  {
    using namespace NPawzipStyle;
    const int margin = Scale(14);
    const RECT card = {margin, Scale(9), client.right - margin,
        client.bottom - Scale(_pageCount > 1 ? 37 : 12)};
    return card;
  }

  RECT QuickImageArea() const
  {
    RECT client = {};
    ::GetClientRect(*this, &client);
    RECT area = QuickCard(client);
    const int margin = NPawzipStyle::Scale(14);
    ::InflateRect(&area, -margin, -margin);
    return area;
  }

  SIZE ImageSize(const RECT &area, int zoom) const
  {
    SIZE size = {};
    if (!_image.Width || !_image.Height || RECT_SIZE_X(area) <= 0 || RECT_SIZE_Y(area) <= 0)
      return size;
    const int width = MyMin((int)RECT_SIZE_X(area), MulDiv(RECT_SIZE_Y(area), _image.Width, _image.Height));
    size.cx = MulDiv(width, zoom, 100);
    size.cy = MulDiv(MulDiv(width, _image.Height, _image.Width), zoom, 100);
    return size;
  }

  void ClampImagePan(const RECT &area, const SIZE &size)
  {
    const LONG maxX = MyMax(0L, (size.cx - RECT_SIZE_X(area)) / 2);
    const LONG maxY = MyMax(0L, (size.cy - RECT_SIZE_Y(area)) / 2);
    _imagePan.x = MyMax(-maxX, MyMin(_imagePan.x, maxX));
    _imagePan.y = MyMax(-maxY, MyMin(_imagePan.y, maxY));
  }

  bool HandleQuickPreviewWheel(const MSG &message)
  {
    if (_state != kReady || _officeHandler)
      return false;
    const bool control = (LOWORD(message.wParam) & MK_CONTROL) != 0;
    if (!control && (_image.IsText || _quickZoom <= 100))
      return false;

    const RECT area = QuickImageArea();
    POINT cursor = {(short)LOWORD(message.lParam), (short)HIWORD(message.lParam)};
    ::ScreenToClient(*this, &cursor);
    if (!::PtInRect(&area, cursor))
      return false;

    int &accumulated = control ? _zoomWheelDelta : _scrollWheelDelta;
    accumulated += (short)HIWORD(message.wParam);
    const int steps = accumulated / WHEEL_DELTA;
    accumulated %= WHEEL_DELTA;
    if (!steps)
      return true;

    if (control)
    {
      const int zoom = MyMax(50, MyMin(350, _quickZoom + 10 * steps));
      if (zoom == _quickZoom)
        return true;
      if (_markdownVisible)
      {
        const bool changed = _markdownHasTables
            ? SetMarkdownPreview(_markdown, _image.Text, _markdownHasTables, zoom, true)
            : ::SendMessage(_markdown, EM_SETZOOM, zoom, 100) != 0;
        if (!changed)
          return true;
      }
      else if (_image.IsText)
      {
        if (!_text)
          return false;
        const HFONT font = NPawzipStyle::CreateUiFont(MulDiv(14, zoom, 100));
        if (!font)
          return true;
        const LRESULT first = ::SendMessage(_text, EM_GETFIRSTVISIBLELINE, 0, 0);
        ::SendMessage(_text, WM_SETFONT, (WPARAM)font, TRUE);
        const LRESULT current = ::SendMessage(_text, EM_GETFIRSTVISIBLELINE, 0, 0);
        ::SendMessage(_text, EM_LINESCROLL, 0, first - current);
        if (_zoomTextFont)
          ::DeleteObject(_zoomTextFont);
        _zoomTextFont = font;
      }
      else
      {
        const LONG x = cursor.x - (area.left + area.right) / 2;
        const LONG y = cursor.y - (area.top + area.bottom) / 2;
        _imagePan.x = x - MulDiv(x - _imagePan.x, zoom, _quickZoom);
        _imagePan.y = y - MulDiv(y - _imagePan.y, zoom, _quickZoom);
      }
      _quickZoom = zoom;
    }
    else
    {
      LONG &offset = (LOWORD(message.wParam) & MK_SHIFT) ? _imagePan.x : _imagePan.y;
      offset += steps * NPawzipStyle::Scale(40);
    }
    if (!_image.IsText)
      ClampImagePan(area, ImageSize(area, _quickZoom));
    ::InvalidateRect(*this, NULL, FALSE);
    return true;
  }

  void LayoutQuickPreview(int width, int height)
  {
    using namespace NPawzipStyle;
    const int margin = Scale(14);
    const RECT client = {0, 0, width, height};
    RECT body = QuickCard(client);
    ::InflateRect(&body, -margin, -margin);
    const int bodyWidth = MyMax(0L, RECT_SIZE_X(body));
    const int bodyHeight = MyMax(0L, RECT_SIZE_Y(body));
    if (_text)
      ::MoveWindow(_text, body.left, body.top, bodyWidth, bodyHeight, TRUE);
    if (_markdown)
      ::MoveWindow(_markdown, body.left, body.top, bodyWidth, bodyHeight, TRUE);
    if (_officeHost)
    {
      ::MoveWindow(_officeHost, body.left, body.top, bodyWidth, bodyHeight, TRUE);
      if (_officeHandler)
      {
        RECT bounds;
        ::GetClientRect(_officeHost, &bounds);
        _officeHandler->SetRect(&bounds);
      }
    }
    const int buttonWidth = Scale(89);
    const int buttonHeight = Scale(26);
    const int x = width - margin - buttonWidth;
    const int y = height - Scale(31);
    PlacePane(_previous, x - Scale(94), y, buttonWidth, buttonHeight, _pageCount > 1);
    PlacePane(_next, x, y, buttonWidth, buttonHeight, _pageCount > 1);
    ::EnableWindow(_previous, _selection.Page > 0 && _state != kLoading);
    ::EnableWindow(_next, _selection.Page + 1 < _pageCount && _state != kLoading);
  }

  void RefreshQuickPreview()
  {
    RECT client;
    GetClientRect(&client);
    LayoutQuickPreview(RECT_SIZE_X(client), RECT_SIZE_Y(client));
    ::InvalidateRect(*this, NULL, FALSE);
  }

  void PollQuickPreview()
  {
    if (_job && _job->Finished())
    {
      std::unique_ptr<CPreviewJob> finished(_job);
      _job = NULL;
      if (!_needsJob && ::IsWindowVisible(*this)
          && _selection.Page == finished->Request.Page && _selection.SameSelection(finished->Request))
      {
        _state = finished->State;
        _image = finished->Image;
        _pageCount = finished->PageCount;
        const bool office = finished->OfficeBytes.Size() != 0;
        if (_state == kReady && office && !ShowOfficePreview(finished->OfficeBytes) && !finished->OfficeTextReady)
          _state = OfficePreviewPart(_selection.Name) ? kUnavailable : kOfficeHandlerUnavailable;
        if (_state == kReady && _image.IsText && !_officeHandler && IsPreviewMarkdown(_selection.Name))
        {
          if (!_markdown)
          {
            _markdown = CreateMarkdownPreview(*this, kQuickMarkdown);
            RefreshQuickPreview();
          }
          if (_markdown && SetMarkdownPreview(_markdown, _image.Text, _markdownHasTables, _quickZoom))
          {
            ::ShowWindow(_markdown, SW_SHOWNA);
            _markdownVisible = true;
            const RECT area = QuickImageArea();
            _markdownWidth = RECT_SIZE_X(area);
          }
        }
        if (_state == kReady && _image.IsText && !_officeHandler && _text && !_markdownVisible)
        {
          UString contents;
          for (unsigned i = 0; i < _image.Text.Len(); ++i)
          {
            const wchar_t c = _image.Text[i];
            if (c == L'\n' && (i == 0 || _image.Text[i - 1] != L'\r'))
              contents += L'\r';
            contents += c;
          }
          ::SetWindowTextW(_text, contents);
          ::SendMessage(_text, EM_SETSEL, 0, 0);
          ::ShowWindow(_text, SW_SHOWNA);
        }
        RefreshQuickPreview();
      }
    }
    if (_needsJob && !_job)
    {
      _needsJob = false;
      _job = new CPreviewJob(_selection, kQuickPreviewEdge);
      if (!_job->Start())
      {
        delete _job;
        _job = NULL;
        _state = kUnavailable;
        RefreshQuickPreview();
      }
    }
  }

  void TurnPage(int step)
  {
    if (!_quick || _state == kLoading || _pageCount < 2)
      return;
    const int page = (int)_selection.Page + step;
    if (page < 0 || (UInt32)page >= _pageCount)
      return;
    _selection.Page = (UInt32)page;
    _state = kLoading;
    _needsJob = true;
    RefreshQuickPreview();
  }

  void Poll()
  {
    if (!_hover && !::IsWindowEnabled(_app._window))
      return;

    int hoverRow = -1;
    if (_hover && !GetHoverRow(hoverRow))
    {
      if (_selection.Panel || ::IsWindowVisible(*this))
        Hide();
      if (_job && _job->Finished())
      {
        delete _job;
        _job = NULL;
      }
      return;
    }

    CImagePreviewRequest request;
    if (_app.GetFocusedPanel().GetImagePreviewRequest(_selection, request, hoverRow))
    {
      _selection = request;
      _state = request.State;
      _needsJob = request.State == kLoading;
      _image = CPreviewPixels();
      if (_extractItem)
      {
        RECT area;
        GetClientRect(&area);
        LayoutInspectorActions(area.right, area.bottom);
      }
      if (_hover)
      {
        if (request.State == kLoading || request.State == kPasswordRequired || request.State == kOversized)
          ShowHover();
        else
          Show(false);
      }
      if (_job)
        _job->Cancel();
      ::InvalidateRect(*this, NULL, FALSE);
    }

    if (_job && _job->Finished())
    {
      if (!_needsJob && _selection.SameSelection(_job->Request))
      {
        _state = _job->State;
        _image = _job->Image;
        if (_state == kReady)
          StartHighlight();
        ::InvalidateRect(*this, NULL, FALSE);
      }
      delete _job;
      _job = NULL;
    }

    if (_needsJob && !_job)
    {
      _needsJob = false;
      _job = new CPreviewJob(_selection);
      if (!_job->Start())
      {
        delete _job;
        _job = NULL;
        _state = kUnavailable;
        ::InvalidateRect(*this, NULL, FALSE);
      }
    }
  }

  bool CanOperateInspectorItem() const
  {
    const CPanel &panel = _app.GetFocusedPanel();
    return _selection.Panel == &panel && _selection.Revision == panel._imagePreviewRevision &&
        !_selection.Name.IsEmpty() && panel.CanExtractCompact();
  }

  void LayoutInspectorActions(int width, int height)
  {
    using namespace NPawzipStyle;
    const bool visible = CanOperateInspectorItem() && height >= Scale(210);
    PlacePane(_extractItem, Scale(12), height - Scale(42), MyMax(0, width - Scale(56)), Scale(30), visible);
    PlacePane(_testItem, width - Scale(47), height - Scale(42), Scale(35), Scale(30), visible);
  }

  void PaintInspectorProperties(HDC dc, RECT card, bool highContrast)
  {
    using namespace NPawzipStyle;
    const CPanel &panel = _app.GetFocusedPanel();
    if (_selection.Panel != &panel || _selection.Revision != panel._imagePreviewRevision || !_selection.Panel->_folder)
      return;
    const wchar_t *const labels[] = {
      PreviewText(L"Original size", L"原始大小"), PreviewText(L"Packed", L"压缩后"),
      PreviewText(L"Method", L"压缩算法"), L"CRC32", PreviewText(L"Modified", L"修改日期")
    };
    const PROPID props[] = {kpidSize, kpidPackSize, kpidMethod, kpidCRC, kpidMTime};
    if (!highContrast)
      DrawAtmosphere(*this, dc, card, kAtmosphereNavigationHover, Scale(8));
    const int saved = ::SaveDC(dc);
    static const HFONT detailsFont = CreateUiFont(11);
    ::SelectObject(dc, detailsFont);
    for (unsigned i = 0; i < Z7_ARRAY_SIZE(props); ++i)
    {
      RECT line = {card.left + Scale(10), card.top + Scale(7 + i * 22),
          card.right - Scale(10), card.top + Scale(29 + i * 22)};
      NWindows::NCOM::CPropVariant prop;
      UString value;
      if (panel._folder->GetProperty(_selection.Index, props[i], &prop) == S_OK)
      {
        UInt64 bytes;
        if (i < 2 && ConvertPropVariantToUInt64(prop, bytes))
          value = FormatWorkspaceBytes(bytes);
        else
          ConvertPropertyToString2(value, prop, props[i], 2);
      }
      if (value.IsEmpty())
        value = L"–";
      RECT label = line;
      label.right = label.left + Scale(72);
      ::SetTextColor(dc, highContrast ? ::GetSysColor(COLOR_BTNTEXT) : MutedInk());
      ::DrawTextW(dc, labels[i], -1, &label, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
      line.left = label.right;
      ::SetTextColor(dc, highContrast ? ::GetSysColor(COLOR_BTNTEXT) : Ink());
      ::DrawTextW(dc, value, -1, &line, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    ::RestoreDC(dc, saved);
  }

  void Paint(HDC print = NULL)
  {
    PAINTSTRUCT paint;
    HDC dc = print ? print : ::BeginPaint(*this, &paint);
    RECT client;
    GetClientRect(&client);
    const int margin = NPawzipStyle::Scale(12);
    const bool inspector = !_quick && !_hover;
    const int headerHeight = NPawzipStyle::Scale(inspector ? (_selection.Name.IsEmpty() ? 43 : 89) : 44);
    const int footerHeight = NPawzipStyle::Scale(37);
    const bool highContrast = NPawzipStyle::IsHighContrast();
    const COLORREF surface = highContrast ? ::GetSysColor(COLOR_BTNFACE) : NPawzipStyle::Workspace();
    const COLORREF textColor = highContrast ? ::GetSysColor(COLOR_BTNTEXT) : NPawzipStyle::Ink();
    const COLORREF line = highContrast ? textColor : NPawzipStyle::Line();
    const COLORREF accent = highContrast ? ::GetSysColor(COLOR_HIGHLIGHT) : NPawzipStyle::Accent();
    if (highContrast)
      NPawzipStyle::Fill(dc, client, surface);
    else if (_quick)
      NPawzipStyle::Surface(dc, client);
    else
      NPawzipStyle::DrawAtmosphere(*this, dc, client, NPawzipStyle::kAtmosphereGlass);

    ::SetBkMode(dc, TRANSPARENT);
    ::SetTextColor(dc, textColor);
    HGDIOBJ oldFont = ::SelectObject(dc, _font ? (HGDIOBJ)_font : ::GetStockObject(DEFAULT_GUI_FONT));
    if (inspector)
    {
      const RECT divider = {0, 0, 1, client.bottom};
      NPawzipStyle::Fill(dc, divider, line);
      const int glyph = NPawzipStyle::Scale(16);
      static const HFONT headingFont = NPawzipStyle::CreateUiFont(12, FW_SEMIBOLD);
      ::SelectObject(dc, headingFont);
      ::SetTextColor(dc, highContrast ? textColor : NPawzipStyle::MutedInk());
      RECT heading = {margin + NPawzipStyle::Scale(20), NPawzipStyle::Scale(12),
          client.right - NPawzipStyle::Scale(90), NPawzipStyle::Scale(34)};
      DrawPawzipToolbarGlyph(dc, kGlyphPreview, margin, NPawzipStyle::Scale(15), NPawzipStyle::Scale(13),
          highContrast ? textColor : NPawzipStyle::MutedInk());
      ::DrawTextW(dc, PreviewText(L"Quick preview", L"内存快速预览"), -1, &heading,
          DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
      if (CanOperateInspectorItem())
      {
        RECT badge = {client.right - NPawzipStyle::Scale(83), NPawzipStyle::Scale(12),
            client.right - margin, NPawzipStyle::Scale(33)};
        const COLORREF badgeInk = highContrast ? textColor : NPawzipStyle::IsLightTheme()
            ? RGB(4, 120, 87) : RGB(110, 231, 183);
        if (!highContrast)
          NPawzipStyle::RoundedMaterial(dc, badge, NPawzipStyle::Scale(4),
              NPawzipStyle::Blend(NPawzipStyle::Sidebar(), badgeInk, 17),
              NPawzipStyle::Blend(NPawzipStyle::Sidebar(), badgeInk, 17),
              NPawzipStyle::Blend(NPawzipStyle::Sidebar(), badgeInk, 35));
        ::SetTextColor(dc, badgeInk);
        ::DrawTextW(dc, PreviewText(L"In memory", L"免解压直读"), -1, &badge,
            DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
      }
      if (!_selection.Name.IsEmpty())
      {
        DrawPawzipToolbarGlyph(dc, kGlyphDocument, margin + NPawzipStyle::Scale(7), NPawzipStyle::Scale(52), glyph, accent);
        ::SelectObject(dc, _titleFont ? (HGDIOBJ)_titleFont : ::GetStockObject(DEFAULT_GUI_FONT));
        ::SetTextColor(dc, textColor);
        RECT title = {margin + NPawzipStyle::Scale(38), NPawzipStyle::Scale(45),
            client.right - margin, NPawzipStyle::Scale(64)};
        ::DrawTextW(dc, _selection.Name, -1, &title,
            DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        UString type;
        const int dot = _selection.Name.ReverseFind_Dot();
        if (dot >= 0 && (unsigned)dot + 1 < _selection.Name.Len())
        {
          type = _selection.Name.Ptr(dot + 1);
          type += PreviewText(L" file", L" 文件");
        }
        else
          type = PreviewText(L"File", L"文件");
        title.top = title.bottom;
        title.bottom += NPawzipStyle::Scale(17);
        ::SelectObject(dc, headingFont);
        ::SetTextColor(dc, highContrast ? textColor : NPawzipStyle::MutedInk());
        ::DrawTextW(dc, type, -1, &title, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
      }
      ::SetTextColor(dc, textColor);
      ::SelectObject(dc, _font ? (HGDIOBJ)_font : ::GetStockObject(DEFAULT_GUI_FONT));
    }
    else if (_hover && !_selection.Name.IsEmpty())
    {
      RECT title = {margin, 0, client.right - margin, headerHeight};
      ::DrawTextW(dc, _selection.Name, -1, &title, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }

    RECT card = _quick ? QuickCard(client)
        : RECT{margin, headerHeight, client.right - margin, client.bottom - footerHeight};
    if (inspector)
      card.bottom = MyMin(card.bottom - NPawzipStyle::Scale(125),
          card.top + (LONG)NPawzipStyle::Scale(_state == kReady && _image.IsText ? 182 : 210));
    else if (_hover)
      card.bottom = MyMin(card.bottom, card.top + (LONG)NPawzipStyle::Scale(_image.IsText ? 168 : 210));
    const LONG cardBottom = card.bottom;
    if (card.right > card.left && card.bottom > card.top)
    {
      if (highContrast)
      {
        NPawzipStyle::Fill(dc, card, ::GetSysColor(COLOR_WINDOW));
        ::SetDCBrushColor(dc, line);
        ::FrameRect(dc, &card, (HBRUSH)::GetStockObject(DC_BRUSH));
      }
      else
      {
        if (_quick)
          NPawzipStyle::RoundedMaterial(dc, card, NPawzipStyle::Scale(12),
              NPawzipStyle::Raised(), NPawzipStyle::Raised(), line);
        else
          NPawzipStyle::DrawAtmosphere(*this, dc, card,
              _state == kReady && _image.IsText ? NPawzipStyle::kAtmospherePreview : NPawzipStyle::kAtmosphereGlass,
              NPawzipStyle::Scale(16));
        const DWORD elapsed = ::GetTickCount() - _highlightStart;
        if (elapsed < kHighlightDuration && _state == kReady)
        {
          RECT glint = card;
          ::InflateRect(&glint, -NPawzipStyle::Scale(12), -1);
          glint.bottom = glint.top + NPawzipStyle::Scale(3);
          glint.right = glint.left + ((glint.right - glint.left) * elapsed / kHighlightDuration);
          const COLORREF light = NPawzipStyle::Blend(NPawzipStyle::AccentHover(),
              NPawzipStyle::Raised(), (int)(100 * elapsed / kHighlightDuration));
          NPawzipStyle::Gradient(dc, glint, light, NPawzipStyle::Raised(), false);
        }
      }
      ::InflateRect(&card, -margin, -margin);
      const int width = RECT_SIZE_X(card);
      const int height = RECT_SIZE_Y(card);

      if (_officeHandler || _markdownVisible || (_quick && _state == kReady && _image.IsText && _text))
      {
        // The hosted preview or read-only text control covers the card.
      }
      else if (width > 0 && height > 0 && _state == kReady && _image.IsText)
      {
        static const HFONT mono = ::CreateFontW(-NPawzipStyle::Scale(11), 0, 0, 0, FW_NORMAL,
            FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
        const HGDIOBJ previous = ::SelectObject(dc, mono);
        ::DrawTextW(dc, _image.Text, -1, &card, DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
        ::SelectObject(dc, previous);
      }
      else if (width > 0 && height > 0 && _state == kReady)
      {
        const SIZE size = ImageSize(card, _quick ? _quickZoom : 100);
        const int imageWidth = size.cx;
        const int imageHeight = size.cy;
        if (imageWidth > 0 && imageHeight > 0)
        {
          const int saved = _quick ? ::SaveDC(dc) : 0;
          if (saved)
            ::IntersectClipRect(dc, card.left, card.top, card.right, card.bottom);
          const int x = card.left + (width - imageWidth) / 2 + (saved ? _imagePan.x : 0);
          const int y = card.top + (height - imageHeight) / 2 + (saved ? _imagePan.y : 0);
          if (!highContrast)
          {
            const RECT photoBorder = {x - 1, y - 1, x + imageWidth + 1, y + imageHeight + 1};
            NPawzipStyle::Fill(dc, photoBorder, NPawzipStyle::Raised());
          }
          BITMAPINFO info = {};
          info.bmiHeader.biSize = sizeof(info.bmiHeader);
          info.bmiHeader.biWidth = (LONG)_image.Width;
          info.bmiHeader.biHeight = -(LONG)_image.Height;
          info.bmiHeader.biPlanes = 1;
          info.bmiHeader.biBitCount = 32;
          ::SetStretchBltMode(dc, HALFTONE);
          ::SetBrushOrgEx(dc, 0, 0, NULL);
          ::StretchDIBits(dc, x, y, imageWidth, imageHeight,
              0, 0, _image.Width, _image.Height, (const Byte *)_image.Pixels,
              &info, DIB_RGB_COLORS, SRCCOPY);
          if (saved)
            ::RestoreDC(dc, saved);
        }
      }
      else if (width > 0 && height > 0)
      {
        RECT textBounds = card;
        const wchar_t *message = PreviewStatus(_state);
        const UINT flags = DT_CENTER | DT_WORDBREAK | DT_NOPREFIX;
        ::DrawTextW(dc, message, -1, &textBounds, flags | DT_CALCRECT);
        card.top += MyMax(0L, (height - RECT_SIZE_Y(textBounds)) / 2);
        ::SetTextColor(dc, highContrast ? ::GetSysColor(COLOR_WINDOWTEXT) : NPawzipStyle::MutedInk());
        ::DrawTextW(dc, message, -1, &card, flags);
      }
    }
    if (inspector && !_selection.Name.IsEmpty() && cardBottom > headerHeight)
    {
      const RECT properties = {margin, cardBottom + NPawzipStyle::Scale(12), client.right - margin,
          cardBottom + NPawzipStyle::Scale(140)};
      PaintInspectorProperties(dc, properties, highContrast);
    }
    if (_quick && _pageCount > 1)
    {
      RECT name = {margin, client.bottom - footerHeight, client.right - margin, client.bottom};
      UString footer = _selection.Name;
      if (_quick)
      {
        footer.Empty();
        footer.Add_UInt32(_selection.Page + 1);
        footer += L" / ";
        footer.Add_UInt32(_pageCount);
        name.right -= NPawzipStyle::Scale(190);
        if (_quickZoom != 100)
        {
          footer += L"   ·   ";
          footer.Add_UInt32(_quickZoom);
          footer += L'%';
        }
      }
      ::SetTextColor(dc, _quick && !highContrast ? NPawzipStyle::MutedInk() : textColor);
      ::DrawTextW(dc, footer, -1, &name, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    ::SelectObject(dc, oldFont);
    if (!print)
      ::EndPaint(*this, &paint);
  }

  bool OnCreate(CREATESTRUCT *) Z7_override
  {
    if (!_hover && !_quick)
    {
      _extractItem = ::CreateWindowExW(0, L"BUTTON", PreviewText(L"Extract file", L"单文件解压"),
          WS_CHILD | WS_TABSTOP, 0, 0, 0, 0, *this, (HMENU)(UINT_PTR)kInspectorExtract, g_hInstance, NULL);
      _testItem = ::CreateWindowExW(0, L"BUTTON", PreviewText(L"Test file", L"校验文件"),
          WS_CHILD | WS_TABSTOP, 0, 0, 0, 0, *this, (HMENU)(UINT_PTR)kInspectorTest, g_hInstance, NULL);
      InstallKubaiButtonMotion(_extractItem, kGlyphDownload);
      InstallKubaiButtonMotion(_testItem, kGlyphTest);
    }
    _font = NPawzipStyle::CreateUiFont(14);
    if (!_quick)
      _titleFont = NPawzipStyle::CreateUiFont(12, FW_SEMIBOLD);
    if (_quick)
    {
      _text = ::CreateWindowW(L"EDIT", L"", WS_CHILD | WS_TABSTOP | WS_VSCROLL |
          ES_LEFT | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_NOHIDESEL,
          0, 0, 0, 0, *this, (HMENU)(UINT_PTR)kQuickText, g_hInstance, NULL);
      NPawzipStyle::InstallScrollbars(_text, NPawzipStyle::kScrollEdit, NPawzipStyle::kScrollRaised);
      _officeHost = ::CreateWindowW(L"STATIC", L"", WS_CHILD | WS_CLIPCHILDREN,
          0, 0, 0, 0, *this, (HMENU)(UINT_PTR)kQuickOfficeHost, g_hInstance, NULL);
      _previous = ::CreateWindowW(L"BUTTON", PreviewText(L"Previous", L"上一页"), WS_CHILD | WS_TABSTOP,
          0, 0, 0, 0, *this, (HMENU)(UINT_PTR)kQuickPrevious, g_hInstance, NULL);
      _next = ::CreateWindowW(L"BUTTON", PreviewText(L"Next", L"下一页"), WS_CHILD | WS_TABSTOP,
          0, 0, 0, 0, *this, (HMENU)(UINT_PTR)kQuickNext, g_hInstance, NULL);
      const HWND controls[] = {_text, _previous, _next};
      for (const HWND control : controls)
        if (control)
          ::SendMessage(control, WM_SETFONT, (WPARAM)_font, FALSE);
    }
    return ::SetTimer(*this, kPreviewTimer, kPreviewDelay, NULL) != 0;
  }

  void OnDestroy() Z7_override
  {
    UnloadOfficePreview();
    ::KillTimer(*this, kPreviewTimer);
    ::KillTimer(*this, kHighlightTimer);
  }

  bool OnSize(WPARAM, int width, int height) Z7_override
  {
    if (_extractItem)
      LayoutInspectorActions(width, height);
    if (_quick)
    {
      LayoutQuickPreview(width, height);
      const RECT area = QuickImageArea();
      ClampImagePan(area, ImageSize(area, _quickZoom));
    }
    ::InvalidateRect(*this, NULL, FALSE);
    return true;
  }

  bool OnNotify(UINT, LPNMHDR header, LRESULT &result) Z7_override
  {
    using namespace NPawzipStyle;
    const HWND button = header->hwndFrom;
    const bool previous = _quick && button == _previous;
    const bool next = _quick && button == _next;
    const bool extract = button == _extractItem;
    const bool test = button == _testItem;
    if ((!previous && !next && !extract && !test) || header->code != (UINT)NM_CUSTOMDRAW || IsHighContrast())
      return false;
    const NMCUSTOMDRAW &draw = *(const NMCUSTOMDRAW *)header;
    if (draw.dwDrawStage != CDDS_PREPAINT)
      return false;
    const HDC dc = draw.hdc;
    const int saved = ::SaveDC(dc);
    if (!saved)
      return false;
    RECT rect = draw.rc;
    if (extract || test)
    {
      DrawAtmosphere(button, dc, rect, kAtmosphereGlass);
      const COLORREF face = extract ? PrimaryAction() : Raised();
      RoundedMaterial(dc, rect, Scale(6), face, face, extract ? CLR_INVALID : Line());
      const COLORREF ink = extract ? OnAccent() : Ink();
      if (test)
        DrawKubaiButtonGlyph(button, dc, kGlyphTest, (rect.right - Scale(14)) / 2,
            (rect.bottom - Scale(14)) / 2, Scale(14), ink);
      else
      {
        ::SetBkMode(dc, TRANSPARENT);
        ::SetTextColor(dc, ink);
        ::SelectObject(dc, StyleFonts().Body);
        DrawKubaiButtonGlyph(button, dc, kGlyphDownload, rect.right / 2 - Scale(42),
            (rect.bottom - Scale(14)) / 2, Scale(14), ink);
        rect.left += Scale(18);
        ::DrawTextW(dc, PreviewText(L"Extract file", L"单文件解压"), -1, &rect, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
      }
      if (::GetFocus() == button)
        FocusRing(dc, rect, Scale(6));
      ::RestoreDC(dc, saved);
      result = CDRF_SKIPDEFAULT;
      return true;
    }
    const bool enabled = (draw.uItemState & CDIS_DISABLED) == 0;
    Fill(dc, rect, Header());
    ::InflateRect(&rect, -1, -Scale(2));
    Button(dc, rect, false, (draw.uItemState & CDIS_SELECTED) != 0,
        (draw.uItemState & CDIS_HOT) != 0, enabled);
    const COLORREF ink = enabled ? Ink() : MutedInk();
    const wchar_t *label = previous ? PreviewText(L"Previous", L"上一页") : PreviewText(L"Next", L"下一页");
    if (_font)
      ::SelectObject(dc, _font);
    RECT text = rect;
    const int size = Scale(15);
    if (_quick)
    {
      const EPawzipToolbarGlyph icon = previous ? kGlyphChevronLeft : kGlyphChevronRight;
      DrawPawzipToolbarGlyph(dc, icon, rect.left + Scale(7), (rect.top + rect.bottom - size) / 2, size, ink);
      text.left += size + Scale(8);
      text.right -= Scale(4);
    }
    ::SetBkMode(dc, TRANSPARENT);
    ::SetTextColor(dc, ink);
    ::DrawTextW(dc, label, -1, &text, DT_CENTER | DT_VCENTER | DT_SINGLELINE |
        DT_NOPREFIX | DT_END_ELLIPSIS);
    if (::GetFocus() == button && !(::SendMessage(button, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS))
      FocusRing(dc, rect);
    ::RestoreDC(dc, saved);
    result = CDRF_SKIPDEFAULT;
    return true;
  }

  LRESULT OnMessage(UINT message, WPARAM wParam, LPARAM lParam) Z7_override
  {
    switch (message)
    {
      case WM_PAINT: Paint(); return 0;
      case WM_PRINTCLIENT: Paint((HDC)wParam); return 0;
      case WM_ERASEBKGND: return 1;
      case WM_CTLCOLORSTATIC:
        if (_quick && (HWND)lParam == _text && !NPawzipStyle::IsHighContrast())
        {
          ::SetTextColor((HDC)wParam, NPawzipStyle::Ink());
          ::SetBkColor((HDC)wParam, NPawzipStyle::Raised());
          ::SetDCBrushColor((HDC)wParam, NPawzipStyle::Raised());
          return (LRESULT)::GetStockObject(DC_BRUSH);
        }
        break;
      case WM_EXITSIZEMOVE:
        if (_markdownVisible && _markdownHasTables)
        {
          const RECT area = QuickImageArea();
          const int width = RECT_SIZE_X(area);
          if (_markdownWidth != width &&
              SetMarkdownPreview(_markdown, _image.Text, _markdownHasTables, _quickZoom, true))
            _markdownWidth = width;
          return 0;
        }
        break;
      case WM_GETMINMAXINFO:
        if (_quick)
        {
          MINMAXINFO &info = *(MINMAXINFO *)lParam;
          info.ptMinTrackSize.x = NPawzipStyle::Scale(310);
          info.ptMinTrackSize.y = NPawzipStyle::Scale(245);
          return 0;
        }
        break;
      case WM_CLOSE:
        if (_quick)
        {
          CloseQuickPreview();
          return 0;
        }
        break;
      case WM_NCHITTEST:
        if (_hover)
          return HTTRANSPARENT;
        break;
      case WM_TIMER:
        if (wParam == kHighlightTimer)
        {
          if (::GetTickCount() - _highlightStart >= kHighlightDuration)
            ::KillTimer(*this, kHighlightTimer);
          RECT bounds;
          GetClientRect(&bounds);
          bounds.top = NPawzipStyle::Scale(44);
          bounds.bottom = bounds.top + NPawzipStyle::Scale(7);
          ::InvalidateRect(*this, &bounds, FALSE);
          return 0;
        }
        if (wParam == kPreviewTimer && _quick)
        {
          try { PollQuickPreview(); }
          catch (...)
          {
            _needsJob = false;
            _state = kUnavailable;
            RefreshQuickPreview();
          }
          return 0;
        }
        if (wParam == kPreviewTimer && _hover && IsPawzipFileBoxMode())
        {
          try { PollFileBoxCover(); }
          catch (...) {}
          return 0;
        }
        if (wParam == kPreviewTimer && (_hover || ::IsWindowVisible(*this)))
        {
          try
          {
            if (_hover)
              PollThumbnails();
            Poll();
          }
          catch (...)
          {
            _state = kUnavailable;
            ::InvalidateRect(*this, NULL, FALSE);
          }
        }
        else if (_job && _job->Finished())
        {
          delete _job;
          _job = NULL;
        }
        return 0;
      case WM_COMMAND:
        if (HIWORD(wParam) == BN_CLICKED && (LOWORD(wParam) == kInspectorExtract || LOWORD(wParam) == kInspectorTest)
            && CanOperateInspectorItem())
        {
          CPanel &panel = _app.GetFocusedPanel();
          HRESULT status;
          if (LOWORD(wParam) == kInspectorExtract)
            status = panel.ExtractCompact(kCompactExtractChoose, _selection.Index);
          else
          {
            CCopyToOptions options;
            options.streamMode = true;
            options.showErrorMessages = true;
            options.testMode = true;
            CRecordVector<UInt32> indices;
            indices.Add(_selection.Index);
            UStringVector messages;
            status = panel.CopyTo(options, indices, &messages);
          }
          if (status != S_OK && status != E_ABORT)
            panel.MessageBox_Error_HRESULT(status);
          return 0;
        }
        if (_quick && (LOWORD(wParam) == kQuickPrevious || LOWORD(wParam) == kQuickNext))
        {
          TurnPage(LOWORD(wParam) == kQuickPrevious ? -1 : 1);
          return 0;
        }
        break;
    }
    return CWindow2::OnMessage(message, wParam, lParam);
  }

public:
  CImagePreviewPane(CApp &app, bool hover = false, bool quick = false):
      _app(app), _font(NULL), _titleFont(NULL), _quick(quick), _job(NULL),
      _state(kSelectImage), _needsJob(false), _highlightStart(0),
      _hover(hover), _hoverList(NULL), _hoverRow(-1), _hoverStart(0) {}

  void OpenQuickPreview(const CImagePreviewRequest &request, HWND returnFocus)
  {
    _returnFocus = returnFocus;
    _quickZoom = 100;
    _zoomWheelDelta = 0;
    _scrollWheelDelta = 0;
    _imagePan = {};
    if (_zoomTextFont)
    {
      ::SendMessage(_text, WM_SETFONT, (WPARAM)_font, FALSE);
      ::DeleteObject(_zoomTextFont);
      _zoomTextFont = NULL;
    }
    _selection = request;
    ::SetWindowTextW(*this, request.Name);
    _state = request.State;
    _needsJob = _state == kLoading;
    RefreshQuickPreview();
    ::ShowWindow(*this, SW_SHOWNORMAL);
    ::SetFocus(*this);
    PollQuickPreview();
  }

  void CloseQuickPreview()
  {
    UnloadOfficePreview();
    if (_text)
    {
      ::ShowWindow(_text, SW_HIDE);
      ::SetWindowTextW(_text, L"");
    }
    if (_markdown)
    {
      ::ShowWindow(_markdown, SW_HIDE);
      ::SetWindowTextW(_markdown, L"");
      _markdownVisible = false;
    }
    _pageCount = 0;
    Hide();
    if (::IsWindow(_returnFocus))
      ::SetFocus(_returnFocus);
  }

  bool HandleQuickPreviewInput(const MSG &message)
  {
    if (message.message != WM_KEYDOWN && message.message != WM_MOUSEWHEEL)
      return false;
    const HWND window = *this;
    if (message.hwnd != window && !::IsChild(window, message.hwnd))
      return false;
    if (message.message == WM_MOUSEWHEEL)
      return HandleQuickPreviewWheel(message);
    if (message.wParam == VK_ESCAPE || (message.wParam == VK_SPACE
        && ::GetKeyState(VK_CONTROL) >= 0 && ::GetKeyState(VK_SHIFT) >= 0))
    {
      if ((message.lParam & (1L << 30)) == 0)
        CloseQuickPreview();
      return true;
    }
    if (_pageCount && (message.wParam == VK_LEFT || message.wParam == VK_PRIOR ||
                       message.wParam == VK_RIGHT || message.wParam == VK_NEXT))
    {
      TurnPage(message.wParam == VK_LEFT || message.wParam == VK_PRIOR ? -1 : 1);
      return true;
    }
    return false;
  }

  bool DrawFileBoxPreview(HDC dc, const RECT &bounds, unsigned slot) const
  {
    const CPreviewPixels &image = _fileBoxPreviews[slot];
    if (!image.Width || !image.Height
        || _fileBoxPreviewRevision != GetFileBoxRevision())
      return false;
    const int width = MyMin((int)RECT_SIZE_X(bounds), MulDiv(RECT_SIZE_Y(bounds), image.Width, image.Height));
    const int height = MulDiv(width, image.Height, image.Width);
    if (width <= 0 || height <= 0)
      return false;
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = (LONG)image.Width;
    info.bmiHeader.biHeight = -(LONG)image.Height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    const int x = (bounds.left + bounds.right - width) / 2;
    const int y = (bounds.top + bounds.bottom - height) / 2;
    const int stretchMode = ::SetStretchBltMode(dc, HALFTONE);
    ::StretchDIBits(dc, x, y, width, height, 0, 0,
        image.Width, image.Height, image.Pixels, &info, DIB_RGB_COLORS, SRCCOPY);
    ::SetStretchBltMode(dc, stretchMode);
    return true;
  }

  void Hide()
  {
    Show(false);
    ::KillTimer(*this, kHighlightTimer);
    if (_job)
      _job->Cancel();
    _selection = CImagePreviewRequest();
    _image = CPreviewPixels();
    _state = kSelectImage;
    _needsJob = false;
  }

  ~CImagePreviewPane()
  {
    if (_fileBoxCoverJob)
    {
      _fileBoxCoverJob->Cancel();
      _fileBoxCoverJob->Thread.Wait_Close();
    }
    if (_thumbnailJob)
    {
      _thumbnailJob->Cancel();
      _thumbnailJob->Thread.Wait_Close();
    }
    if (_job)
    {
      _job->Cancel();
      _job->Thread.Wait_Close();
      delete _job;
    }
    if (_font)
      ::DeleteObject(_font);
    if (_titleFont)
      ::DeleteObject(_titleFont);
    if (_zoomTextFont)
      ::DeleteObject(_zoomTextFont);
  }
};

void CApp::ToggleImagePreview()
{
  if (_imagePreviewOpen)
  {
    _imagePreviewOpen = false;
    _imagePreview->Hide();
    GetFocusedPanel().SetFocusToList();
  }
  else if (!_imagePreview)
  {
    CImagePreviewPane *pane = new CImagePreviewPane(*this);
    if (!pane->CreateEx(0, TEXT("PawzipImagePreview"), PreviewText(L"Image Preview", L"图片预览"),
        WS_CHILD | WS_CLIPCHILDREN, 0, 0, 0, 0, _window,
        (HMENU)(UINT_PTR)IDC_IMAGE_PREVIEW_PANE, g_hInstance))
    {
      delete pane;
      return;
    }
    _imagePreview = pane;
    _imagePreviewOpen = true;
  }
  else
    _imagePreviewOpen = true;
  if (_toolBar)
    ::SendMessage(_toolBar, TB_CHECKBUTTON, IDM_VIEW_IMAGE_PREVIEW, MAKELPARAM(_imagePreviewOpen, 0));
  MoveSubWindows();
}

bool CApp::HandleQuickPreviewInput(const MSG &message)
{
  return _quickPreview && _quickPreview->HandleQuickPreviewInput(message);
}

bool CApp::ToggleQuickPreview(CPanel &panel, HWND returnFocus)
{
  if (_quickPreview && ::IsWindowVisible(*_quickPreview))
  {
    _quickPreview->CloseQuickPreview();
    return true;
  }
  CImagePreviewRequest request;
  if (!panel.GetImagePreviewRequest(CImagePreviewRequest(), request, -1, true) || request.Name.IsEmpty())
    return false;

  return ShowQuickPreview(request, returnFocus);
}

bool CApp::ToggleFileBoxQuickPreview(const UString &path, HWND returnFocus)
{
  if (_quickPreview && ::IsWindowVisible(*_quickPreview))
  {
    _quickPreview->CloseQuickPreview();
    return true;
  }
  const CImagePreviewRequest request = BuildFileBoxPreviewRequest(path, true);
  return !request.Name.IsEmpty() && ShowQuickPreview(request, returnFocus);
}

bool CApp::ShowQuickPreview(const CImagePreviewRequest &request, HWND returnFocus)
{
  if (!_quickPreview)
  {
    RECT owner;
    ::GetWindowRect(_window, &owner);
    MONITORINFO screen = {};
    screen.cbSize = sizeof(screen);
    if (!::GetMonitorInfo(::MonitorFromWindow(_window, MONITOR_DEFAULTTONEAREST), &screen))
      screen.rcWork = owner;
    const RECT &work = screen.rcWork;
    const int width = MyMin((int)RECT_SIZE_X(work), NPawzipStyle::Scale(780));
    const int height = MyMin((int)RECT_SIZE_Y(work), NPawzipStyle::Scale(590));
    const int x = MyMax(work.left, MyMin((owner.left + owner.right - width) / 2, work.right - width));
    const int y = MyMax(work.top, MyMin((owner.top + owner.bottom - height) / 2, work.bottom - height));
    CImagePreviewPane *pane = new CImagePreviewPane(*this, false, true);
    if (!pane->CreateEx(WS_EX_TOOLWINDOW, TEXT("Pawzip::QuickPreview"),
        PreviewText(L"Quick Preview", L"快速预览"),
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_CLIPCHILDREN,
        x, y, width, height, _window, NULL, g_hInstance))
    {
      delete pane;
      return false;
    }
    _quickPreview = pane;
    #ifdef PAWZIP_GUI
    NPawzipStyle::InstallDialogCaption(*pane);
    #endif
  }
  _quickPreview->OpenQuickPreview(request, returnFocus);
  return true;
}

void CApp::ToggleHoverPreview()
{
  _hoverPreviewEnabled = !_hoverPreviewEnabled;
  if (!_hoverPreviewEnabled && _hoverPreview)
    _hoverPreview->Hide();
}

void CApp::CreateHoverPreview()
{
  CImagePreviewPane *pane = new CImagePreviewPane(*this, true);
  if (pane->CreateEx(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
      TEXT("PawzipImagePreview"), L"", WS_POPUP | WS_BORDER | WS_DISABLED,
      0, 0, 0, 0, _window, NULL, g_hInstance))
    _hoverPreview = pane;
  else
    delete pane;
}

bool CApp::DrawFileBoxPreview(HDC dc, const RECT &bounds, unsigned slot) const
{
  return _hoverPreview && _hoverPreview->DrawFileBoxPreview(dc, bounds, slot);
}

void CApp::CloseImagePreview()
{
  if (_quickPreview)
  {
    _quickPreview->Destroy();
    delete _quickPreview;
    _quickPreview = NULL;
  }
  if (_hoverPreview)
  {
    _hoverPreview->Destroy();
    delete _hoverPreview;
    _hoverPreview = NULL;
  }
  if (_imagePreview)
  {
    _imagePreview->Destroy();
    delete _imagePreview;
    _imagePreview = NULL;
    _imagePreviewOpen = false;
  }
}

int CApp::ImagePreviewWidth(int windowWidth) const
{
  if (!_imagePreviewOpen)
    return 0;
  if (windowWidth < NPawzipStyle::Scale(768))
    return 0;
  const int minFileWidth = NPawzipStyle::Scale(NumPanels > 1 ? 280 : 200);
  const int maxWidth = MyMin(NPawzipStyle::Scale(490), windowWidth - minFileWidth);
  if (maxWidth <= 0)
    return 0;
  return MyMin(maxWidth, NPawzipStyle::Scale(windowWidth >= NPawzipStyle::Scale(1280) ? 320 : 288));
}

void CApp::MoveImagePreview(int x, int y, int width, int height)
{
  if (_imagePreview)
    NPawzipStyle::PlacePane(*_imagePreview, x, y, width, height,
        _imagePreviewOpen && width > 0 && height > 0);
}

#endif
