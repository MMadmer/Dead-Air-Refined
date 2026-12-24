#pragma once
#include "xrCore/XML/XMLDocument.hpp"

// A layout of the interface. Its file is read, and the patches of the modules are laid over it, once for all the windows
// made of it: the documents of one file read one tree, and the one that changes it (EditTree) gets a copy of its own. A
// tree stays until the interface is reset or the configs are mounted anew, one for every style and form of the screen.
// Only the primary thread, where the windows are made, may load a layout.
class CUIXml : public XMLDocument
{
public:
    using XMLDocument::Load;
    bool Load(pcstr path_alias, pcstr path, pcstr path2, pcstr xml_filename, bool fatal = true);
    // The same for a file nobody asks for twice: nothing of it stays.
    bool LoadOnce(pcstr path_alias, pcstr path, pcstr path2, pcstr xml_filename, bool fatal = true)
    {
        return XMLDocument::Load(path_alias, path, path2, xml_filename, fatal);
    }

    // Every file is read again when it is asked for next; a document that is loaded keeps its tree.
    static void ForgetLayouts();

    shared_str correct_file_name(pcstr path, pcstr fn) override;
};
