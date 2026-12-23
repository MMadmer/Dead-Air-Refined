#pragma once
#include "xrCore/XML/XMLDocument.hpp"

class CUIXml : public XMLDocument
{
    int m_dbg_id;

public:
    CUIXml();
    ~CUIXml() override;

    shared_str correct_file_name(pcstr path, pcstr fn) override;
};
