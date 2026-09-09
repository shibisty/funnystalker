#include "stdafx.h"
#include "dxWallMarkArray.h"

#include "dxUIShader.h"

namespace xray::render::RENDER_NAMESPACE
{
void dxWallMarkArray::Copy(IWallMarkArray& _in)
{
    const dxWallMarkArray& other = *(dxWallMarkArray*)&_in;
    m_CollideMarks = other.m_CollideMarks;
    m_MarkNames = other.m_MarkNames;
    // слот в реестре не копируется - см. renderer_rebuildable
}
dxWallMarkArray::~dxWallMarkArray()
{
    for (auto it = m_CollideMarks.begin(); it != m_CollideMarks.end(); ++it)
        it->destroy();
}

void dxWallMarkArray::AppendMark(LPCSTR s_textures)
{
    m_MarkNames.push_back(s_textures);

    ref_shader s;
    s.create("effects" DELIMITER "wallmark", s_textures);
    m_CollideMarks.push_back(s);
}

void dxWallMarkArray::clear()
{
    m_MarkNames.clear();
    m_CollideMarks.clear();
}

void dxWallMarkArray::renderer_release() { m_CollideMarks.clear(); }

void dxWallMarkArray::renderer_rebuild()
{
    m_CollideMarks.clear();
    m_CollideMarks.reserve(m_MarkNames.size());
    for (const shared_str& name : m_MarkNames)
    {
        ref_shader s;
        s.create("effects" DELIMITER "wallmark", name.c_str());
        m_CollideMarks.push_back(s);
    }
}
bool dxWallMarkArray::empty() { return m_CollideMarks.empty(); }
wm_shader dxWallMarkArray::GenerateWallmark()
{
    wm_shader res;
    if (!m_CollideMarks.empty())
        ((dxUIShader*)&*res)->hShader = m_CollideMarks[::Random.randI(0, m_CollideMarks.size())];
    return res;
}

ref_shader* dxWallMarkArray::dxGenerateWallmark()
{
    return m_CollideMarks.empty() ? NULL : &m_CollideMarks[::Random.randI(0, m_CollideMarks.size())];
}
} // namespace xray::render::RENDER_NAMESPACE
