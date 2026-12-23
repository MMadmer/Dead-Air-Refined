////////////////////////////////////////////////////////////////////////////
// Module : os_clipboard.h
// Created : 21.02.2008
// Modified : 04.03.2008
// Author : Evgeniy Sokolov
// Description : os clipboard class
////////////////////////////////////////////////////////////////////////////

#ifndef OS_CLIPBOARD_H_INCLUDED
#define OS_CLIPBOARD_H_INCLUDED

namespace os_clipboard
{
void copy_to_clipboard(pcstr buf, bool alreadyUTF8 = false);
void paste_from_clipboard(pstr buf, size_t buf_size);
void update_clipboard(pcstr str);
} // namespace os_clipboard

#endif // OS_CLIPBOARD_H_INCLUDED
