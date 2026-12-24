#include "stdafx.h"
#include "dxWallMarkArray.h"

namespace xray::render
{
void dxWallMarkArray::Copy(IWallMarkArray& _in) { *this = *(dxWallMarkArray*)&_in; }
dxWallMarkArray::~dxWallMarkArray()
{
    for (auto it = m_CollideMarks.begin(); it != m_CollideMarks.end(); ++it)
        it->destroy();
}

void dxWallMarkArray::AppendMark(LPCSTR s_textures)
{
    ref_shader s;
    s.create("effects" DELIMITER "wallmark", s_textures);
    m_CollideMarks.push_back(s);
}

void dxWallMarkArray::clear() { return m_CollideMarks.clear(); }
bool dxWallMarkArray::empty() { return m_CollideMarks.empty(); }

ref_shader* dxWallMarkArray::dxGenerateWallmark()
{
    return m_CollideMarks.empty() ? nullptr : &m_CollideMarks[::Random.randI(0, m_CollideMarks.size())];
}
} // namespace xray::render
