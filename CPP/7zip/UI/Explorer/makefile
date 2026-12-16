!IFDEF UNDER_CE
PROG = 7-zip.dll
!ELSE
PROG = Originium.Shell.dll
!ENDIF
DEF_FILE = Explorer.def
CFLAGS = $(CFLAGS) \
  -DZ7_LANG \

!IFDEF UNDER_CE
LIBS = $(LIBS) Commctrl.lib
!ELSE
LIBS = $(LIBS) comctl32.lib htmlhelp.lib comdlg32.lib Mpr.lib Gdi32.lib
!ENDIF

!IFNDEF UNDER_CE
CFLAGS = $(CFLAGS) -DPAWZIP_GUI -DZ7_DEVICE_FILE
RFLAGS = $(RFLAGS) -dPAWZIP_GUI
!ENDIF

EXPLORER_OBJS = \
  $O\DllExportsExplorer.obj \
  $O\ContextMenu.obj \
  $O\MyMessages.obj \

!IFNDEF UNDER_CE
EXPLORER_OBJS = $(EXPLORER_OBJS) $O\RegistryContextMenu.obj
!ENDIF

COMMON_OBJS = \
  $O\IntToString.obj \
  $O\Lang.obj \
  $O\MyString.obj \
  $O\MyVector.obj \
  $O\NewHandler.obj \
  $O\Random.obj \
  $O\StringConvert.obj \
  $O\StringToInt.obj \
  $O\UTFConvert.obj \
  $O\Wildcard.obj \

WIN_OBJS = \
  $O\DLL.obj \
  $O\ErrorMsg.obj \
  $O\FileDir.obj \
  $O\FileFind.obj \
  $O\FileIO.obj \
  $O\FileName.obj \
  $O\MemoryLock.obj \
  $O\Menu.obj \
  $O\ProcessUtils.obj \
  $O\Registry.obj \
  $O\ResourceString.obj \
  $O\Shell.obj \
  $O\Synchronization.obj \
  $O\TimeUtils.obj \
  $O\Window.obj \

!IFDEF UNDER_CE

WIN_OBJS = $(WIN_OBJS) \
  $O\CommonDialog.obj \

!ENDIF

WIN_CTRL_OBJS = \
  $O\Dialog.obj \
  $O\ListView.obj \

!IFNDEF UNDER_CE
WIN_CTRL_OBJS = $(WIN_CTRL_OBJS) $O\PawzipScrollbars.obj
!ENDIF

UI_COMMON_OBJS = \
  $O\ArchiveName.obj \
  $O\CompressCall.obj \
  $O\ExtractingFilePath.obj \
  $O\ZipRegistry.obj \

FM_OBJS = \
  $O\FormatUtils.obj \
  $O\HelpUtils.obj \
  $O\LangUtils.obj \
  $O\ProgramLocation.obj \
  $O\PropertyName.obj \
  $O\RegistryUtils.obj \

C_OBJS = \
  $O\CpuArch.obj \
  $O\Threads.obj \

!IFNDEF UNDER_CE
WIN_OBJS = $(WIN_OBJS) $O\FileSystem.obj
C_OBJS = $(C_OBJS) $O\Alloc.obj
!ENDIF

!include "../../Sort.mak"
!include "../../7zip.mak"
