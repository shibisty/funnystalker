#include "stdafx.h"

#include "dxFontRender.h"

#include "Engine/xrEngine/api/engine/GameFontData.h"
#include "Core/xrCore/Text/StringConversion.hpp"


namespace xray::render::RENDER_NAMESPACE
{
dxFontRender::~dxFontRender()
{
    pShader.destroy();
    pGeom.destroy();
}

void dxFontRender::Initialize(cpcstr cShader, cpcstr cTexture)
{
    m_shader_name = cShader;
    m_texture_name = cTexture;
    pShader.create(cShader, cTexture);
    pGeom.create(FVF::F_TL, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
}

void dxFontRender::renderer_release()
{
    pShader.destroy();
    pGeom.destroy();
}

void dxFontRender::renderer_rebuild()
{
    if (!m_shader_name.size())
        return;
    pShader.create(m_shader_name.c_str(), m_texture_name.c_str());
    pGeom.create(FVF::F_TL, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
}

void dxFontRender::OnRender(IGameFont& font, GameFontData& data)
{
    VERIFY(RHost().IsRendering());
    if (pShader)
        RCache.set_Shader(pShader);

    if (!(data.uFlags & IGameFont::fsValid))
    {
        R_ASSERT(pShader);
        R_constant* C = RCache.get_c(c_sbase)._get(); // get sampler
        CTexture* T = RCache.get_ActiveTexture(C ? C->samp.index : 0);
        R_ASSERT(T);
        data.vTS.set((int)T->get_Width(), (int)T->get_Height());
        data.fTCHeight = data.fHeight / float(data.vTS.y);
        data.uFlags |= IGameFont::fsValid;
    }

    for (u32 i = 0; i < data.strings.size();)
    {
        // calculate first-fit
        int count = 1;

        u32 length = font.smart_strlen(data.strings[i].string);
        auto [actionsCount, actionsLength] = font.get_actions_text_length(data.strings[i].string);
        length += actionsLength - actionsCount * 2;

        while ((i + count) < data.strings.size())
        {
            u32 L = font.smart_strlen(data.strings[i + count].string);
            auto [aC, aL] = font.get_actions_text_length(data.strings[i + count].string); // net1440: было [i] - длина не той строки
            L += aL - aC * 2;

            if ((L + length) < MAX_MB_CHARS)
            {
                count++;
                length += L;
            }
            else
                break;
        }

        // lock AGP memory
        u32 vOffset;
        FVF::TL* v = (FVF::TL*)RImplementation.Vertex.Lock(length * 4, pGeom.stride(), vOffset);
        FVF::TL* start = v;

        // fill vertices
        u32 last = i + count;
        for (; i < last; i++)
        {
            GameFontData::String& PS = data.strings[i];
            xr_wide_char wsStr[MAX_MB_CHARS];

            const u16 len = data.IsMultibyte() ? mbhMulti2Wide(wsStr, nullptr, MAX_MB_CHARS, PS.string) : xr_strlen(PS.string);

            if (len)
            {
                float X = float(iFloor(PS.x));
                float Y = float(iFloor(PS.y));
                float S = PS.height * RHost().FontScale().y;
                float Y2 = Y + S;
                float fSize = 0;

                if (PS.align)
                    fSize = data.IsMultibyte() ? font.SizeOf_(wsStr) : font.SizeOf_(PS.string);

                switch (PS.align)
                {
                case IGameFont::alCenter: X -= (iFloor(fSize * 0.5f)) * RHost().FontScale().x; break;
                case IGameFont::alRight: X -= iFloor(fSize); break;
                }

                const u32 clr = PS.c;
                u32 clr2 = PS.c;

                if (data.uFlags & IGameFont::fsGradient)
                {
                    const u32 r = color_get_R(clr) / 2;
                    const u32 g = color_get_G(clr) / 2;
                    const u32 b = color_get_B(clr) / 2;
                    const u32 a = color_get_A(clr);
                    clr2 = color_rgba(r, g, b, a);
                }

#ifndef USE_DX9 // Vertex shader will cancel a DX9 correction, so make fake offset
                X -= 0.5f;
                Y -= 0.5f;
                Y2 -= 0.5f;
#endif // !USE_DX9

                for (u16 j = 0; j < len; j++)
                {
                    if (data.IsMultibyte())
                    {
                        if (wsStr[1 + j] == GAME_ACTION_MARK)
                        {
                            ++j;
                            cpcstr binding = RHost().ActionBinding(static_cast<u8>(wsStr[1 + j]));

                            xr_wide_char wideBinding[MAX_MB_CHARS];
                            const auto bindingLen = mbhMulti2Wide(wideBinding, nullptr, MAX_MB_CHARS, binding);

                            for (size_t k = 0; k < bindingLen; ++k)
                            {
                                const Fvector l = data.GetCharTC(wideBinding[1 + k]);
                                ImprintChar(l, data, v, X, Y2, clr2, Y, clr, wsStr, j);
                            }
                        }
                        else
                        {
                            const Fvector l = data.GetCharTC(wsStr[1 + j]);
                            ImprintChar(l, data, v, X, Y2, clr2, Y, clr, wsStr, j);
                        }
                    }
                    else
                    {
                        if (PS.string[j] == GAME_ACTION_MARK)
                        {
                            ++j;
                            pcstr binding = RHost().ActionBinding(static_cast<u8>(PS.string[j]));

                            while (binding[0])
                            {
                                const Fvector l = data.GetCharTC((u16)(u8)binding[0]);
                                ImprintChar(l, data, v, X, Y2, clr2, Y, clr, wsStr, j);
                                ++binding;
                            }
                        }
                        else
                        {
                            const Fvector l = data.GetCharTC((u16)(u8)PS.string[j]);
                            ImprintChar(l, data, v, X, Y2, clr2, Y, clr, wsStr, j);
                        }
                    }
                }
            }
        }

        // Unlock and draw
        u32 vCount = (u32)(v - start);
        RImplementation.Vertex.Unlock(vCount, pGeom.stride());
        if (vCount)
        {
            RCache.set_Geometry(pGeom);
            RCache.Render(D3DPT_TRIANGLELIST, vOffset, 0, vCount, 0, vCount / 2);
        }
    }
}

inline void dxFontRender::ImprintChar(Fvector l, const GameFontData& data, FVF::TL*& v, float& X, float Y2, u32 clr2, float Y, u32 clr, xr_wide_char* wsStr, int j)
{
    float scw = l.z * RHost().FontScale().x;

    float fTCWidth = l.z / data.vTS.x;

    if (!fis_zero(l.z))
    {
        //float tu = (l.x / data.vTS.x) + (0.5f / data.vTS.x);
        //float tv = (l.y / data.vTS.y) + (0.5f / data.vTS.y);
        float tu = (l.x / data.vTS.x);
        float tv = (l.y / data.vTS.y);

        v->set(X, Y2, clr2, tu, tv + data.fTCHeight);
        v++;
        v->set(X, Y, clr, tu, tv);
        v++;
        v->set(X + scw, Y2, clr2, tu + fTCWidth, tv + data.fTCHeight);
        v++;
        v->set(X + scw, Y, clr, tu + fTCWidth, tv);
        v++;
    }
    X += scw * data.vInterval.x;
    if (data.IsMultibyte())
    {
        X -= 2;
        if (IsNeedSpaceCharacter(wsStr[1 + j]))
            X += data.fXStep;
    }
}
} // namespace xray::render::RENDER_NAMESPACE
