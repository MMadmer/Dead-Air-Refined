#include "stdafx.h"
#include "WallMarkArray.h"

namespace xray::render
{
void CWallMarkArray::Copy(IWallMarkArray& _in) { *this = *(CWallMarkArray*)&_in; }
CWallMarkArray::~CWallMarkArray()
{
    for (auto it = m_CollideMarks.begin(); it != m_CollideMarks.end(); ++it)
        it->destroy();
}

void CWallMarkArray::AppendMark(LPCSTR s_textures)
{
    ref_shader s;
    s.create("effects" DELIMITER "wallmark", s_textures);
    m_CollideMarks.push_back(s);
}

void CWallMarkArray::clear() { return m_CollideMarks.clear(); }
bool CWallMarkArray::empty() { return m_CollideMarks.empty(); }

ref_shader* CWallMarkArray::GenerateWallmark()
{
    return m_CollideMarks.empty() ? nullptr : &::Random.pick(m_CollideMarks);
}
} // namespace xray::render
