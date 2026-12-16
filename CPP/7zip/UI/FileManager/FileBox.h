// FileBox.h

#ifndef ZIP7_INC_FILE_BOX_H
#define ZIP7_INC_FILE_BOX_H

#ifndef UNDER_CE
#include "../../../Common/MyString.h"
#include "../../../Common/MyWindows.h"

class CPanel;

const UStringVector &GetFileBoxReferences();
UInt32 GetFileBoxRevision();
HRESULT AddFileBoxReferences(HWND owner, const UStringVector &paths);
void StageFileBoxArchiveItems(CPanel &panel, const CRecordVector<UInt32> &items);
void DragFileBoxReferences(const UStringVector &paths);

#endif
#endif
