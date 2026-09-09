#include "stdafx.h"
#include "dxUIShader.h"

namespace xray::render::RENDER_NAMESPACE
{
void dxUIShader::Copy(IUIShader& _in)
{
    const dxUIShader& other = *((dxUIShader*)&_in);
    hShader = other.hShader;
    baseTexture = other.baseTexture;
    m_shader_name = other.m_shader_name;
    m_texture_name = other.m_texture_name;
    // m_registry_index намеренно НЕ копируется: он принадлежит этому объекту.
    // Прежняя запись была `*this = *other`, и почленное присваивание затирало
    // чужим индексом наш слот в реестре.
}

void dxUIShader::create(LPCSTR sh, LPCSTR tex)
{
    m_shader_name = sh;
    m_texture_name = tex;
    hShader.create(sh, tex);
}

void dxUIShader::destroy()
{
    m_shader_name = nullptr;
    m_texture_name = nullptr;
    hShader.destroy();
}

void dxUIShader::renderer_release() { hShader.destroy(); }

void dxUIShader::renderer_rebuild()
{
    if (!m_shader_name.size())
        return; // объект создавали копированием чужого ref_shader - имени нет
    hShader.create(m_shader_name.c_str(), m_texture_name.c_str());
}

bool dxUIShader::operator==(const IUIShader& other) const
{
    return hShader == static_cast<const dxUIShader&>(other).hShader;
}

CTexture* dxUIShader::GetBaseTexture() const
{
    if (!hShader)
        return nullptr;

    const SPass& pass = *hShader->E[0]->passes[0];
    if (!pass.T)
        return nullptr;

    const STextureList& textures = *pass.T;
    if (textures.empty())
        return nullptr;

    const R_constant* sbase = pass.constants->get(baseTexture)._get();

    return textures[sbase ? sbase->samp.index : 0].second._get();
}

xrImTextureData dxUIShader::GetImGuiTextureId()
{
    const auto texture = GetBaseTexture();
    if (!texture)
        return {};

    return
    {
        texture->GetImTextureID(),
        {
            (float)texture->get_Width(),
            (float)texture->get_Height()
        }
    };
}

bool dxUIShader::GetBaseTextureResolution(Fvector2& res)
{
    const auto texture = GetBaseTexture();
    if (!texture)
    {
        res = {};
        return false;
    }

    res = { float(texture->get_Width()), float(texture->get_Height()) };
    return true;
}
} // namespace xray::render::RENDER_NAMESPACE
