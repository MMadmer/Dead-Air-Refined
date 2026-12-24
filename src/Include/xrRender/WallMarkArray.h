#ifndef WallMarkArray_included
#define WallMarkArray_included
#pragma once

#include "FactoryPtr.h"

class IWallMarkArray
{
public:
    virtual ~IWallMarkArray() { ; }
    virtual void Copy(IWallMarkArray& _in) = 0;

    virtual void AppendMark(pcstr s_textures) = 0;
    virtual void clear() = 0;
    virtual bool empty() = 0;
};

#endif //	WallMarkArray_included
