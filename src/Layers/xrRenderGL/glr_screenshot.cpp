#include "stdafx.h"

//#include "xr_effgamma.h"
#include "xrCore/Media/Image.hpp"
#include "Layers/xrRender/xrImage_Resampler.h"

namespace xray::render::RENDER_NAMESPACE
{
using namespace XRay::Media;

#define GAMESAVE_SIZE 128

#define SM_FOR_SEND_WIDTH 640
#define SM_FOR_SEND_HEIGHT 480

// XXX: Provide full implementation
void CRender::Screenshot(ScreenshotMode mode /*= SM_NORMAL*/, pcstr name /*= nullptr*/)
{
    switch (mode)
    {
    case SM_NORMAL:
    {
        pcstr extension = "jpg";

        string64 time;
        string_path buf;
        xr_sprintf(buf, sizeof(buf), "ss_%s_%s_(%s).%s", Core.UserName, timestamp(time),
            RHost().HasLevel() ? RHost().LevelName().c_str() : "mainmenu", extension);

        IWriter* fs = FS.w_open("$screenshots$", buf);
        R_ASSERT(fs);

        xr_vector<u8> pixels;
        pixels.resize(RHost().Frame().dwWidth * RHost().Frame().dwHeight * 3);

        glReadPixels(0, 0, RHost().Frame().dwWidth, RHost().Frame().dwHeight, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());

        Image img{ RHost().Frame().dwWidth, RHost().Frame().dwHeight, pixels.data(), ImageDataFormat::RGB8 };
        if (!img.SaveJPEG(*fs, 100, true))
            Log("! Failed to make a screenshot.");

        FS.w_close(fs);
        break;
    }

    case SM_FOR_GAMESAVE:
        // XXX: Implement
        break;

    default:
        VERIFY(!"CRender::Screenshot. This screenshot type is not supported for OGL.");
    }
}

// net355 (r__step): цель - в RGBA16F, строки сверху вниз (в GL строки снизу вверх -
// переворачиваем, чтобы файлы совпадали с DX11). Контекст GL 4.1 - glGetTexImage с привязкой.
bool CRender::step_read_rt(CRT& rt, xr_vector<u16>& rgba16f, u32& width, u32& height)
{
    if (!rt.pRT || rt.target != GL_TEXTURE_2D)
    {
        Msg("! r__step: GL target %u is not a plain 2D texture (MSAA?)", u32(rt.target));
        return false;
    }
    width = rt.dwWidth;
    height = rt.dwHeight;
    rgba16f.resize(size_t(width) * height * 4);

    GLint prev_texture = 0, prev_pack = 4, prev_pbo = 0;
    CHK_GL(glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_texture));
    CHK_GL(glGetIntegerv(GL_PACK_ALIGNMENT, &prev_pack));
    CHK_GL(glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &prev_pbo));
    CHK_GL(glBindBuffer(GL_PIXEL_PACK_BUFFER, 0));
    CHK_GL(glPixelStorei(GL_PACK_ALIGNMENT, 1));
    CHK_GL(glBindTexture(GL_TEXTURE_2D, rt.pRT));
    CHK_GL(glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_HALF_FLOAT, rgba16f.data()));
    CHK_GL(glBindTexture(GL_TEXTURE_2D, GLuint(prev_texture)));
    CHK_GL(glPixelStorei(GL_PACK_ALIGNMENT, prev_pack));
    CHK_GL(glBindBuffer(GL_PIXEL_PACK_BUFFER, GLuint(prev_pbo)));

    const size_t row = size_t(width) * 4;
    xr_vector<u16> line(row);
    for (u32 y = 0; y < height / 2; ++y)
    {
        u16* a = rgba16f.data() + y * row;
        u16* b = rgba16f.data() + (height - 1 - y) * row;
        std::copy(a, a + row, line.data());
        std::copy(b, b + row, a);
        std::copy(line.data(), line.data() + row, b);
    }
    return true;
}
} // namespace xray::render::RENDER_NAMESPACE
