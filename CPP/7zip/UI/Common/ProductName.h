#ifndef Z7_UI_PRODUCT_NAME_H
#define Z7_UI_PRODUCT_NAME_H

#ifdef PAWZIP_GUI
#define Z7_UI_PRODUCT_NAME "Originium"
#define Z7_UI_PRODUCT_NAME_W L"Originium"
#define Z7_UI_BROWSE_CAPTION "Originium: Browse"
#define Z7_UI_BROWSE_TEMP_CAPTION "Originium: Browse Temp Files"
#define Z7_UI_DIAGNOSTICS_CAPTION "Originium: Diagnostic messages"
#define Z7_UI_SHELL_INTEGRATION_LABEL "Integrate Originium to shell context menu"
#define Z7_UI_ASSOCIATION_LABEL "Associate Originium with:"
#define Z7_UI_MEM_BLOCKED_MESSAGE "The operation was blocked by Originium."
#define Z7_FM_STEM "Originium"
#define Z7_GUI_STEM "Originium.GUI"
#define Z7_CLI_STEM "Originium.CLI"
#define Z7_SHELL_STEM "Originium.Shell"
#define Z7_SHELL32_DLL "Originium.Shell32.dll"
#define Z7_SHELL64_DLL "Originium.Shell64.dll"
#else
#define Z7_UI_PRODUCT_NAME "7-Zip"
#define Z7_UI_PRODUCT_NAME_W L"7-Zip"
#define Z7_UI_BROWSE_CAPTION "7-Zip: Browse"
#define Z7_UI_BROWSE_TEMP_CAPTION "7-Zip: Browse Temp Files"
#define Z7_UI_DIAGNOSTICS_CAPTION "7-Zip: Diagnostic messages"
#define Z7_UI_SHELL_INTEGRATION_LABEL "Integrate 7-Zip to shell context menu"
#define Z7_UI_ASSOCIATION_LABEL "Associate 7-Zip with:"
#define Z7_UI_MEM_BLOCKED_MESSAGE "The operation was blocked by 7-Zip."
#define Z7_FM_STEM "7zFM"
#define Z7_GUI_STEM "7zG"
#define Z7_CLI_STEM "7z"
#define Z7_SHELL_STEM "7-zip"
#define Z7_SHELL32_DLL "7-zip32.dll"
#define Z7_SHELL64_DLL "7-zip64.dll"
#endif

#define Z7_FM_EXE Z7_FM_STEM ".exe"
#define Z7_GUI_EXE Z7_GUI_STEM ".exe"
#define Z7_SHELL_DLL Z7_SHELL_STEM ".dll"

#endif
