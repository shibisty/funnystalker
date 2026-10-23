#include "stdafx.h"
#include "Layers/xrRenderDX11/dx11ResourceCreate.h" // net795
#include "Layers/xrRender/DeviceObjectCounters.h"
#pragma hdrstop
#include "Layers/xrRenderDX11/dx11RhiOps.h" // net835
#include "Layers/xrRenderDX11/dx11BindTable.h" // net836

#include "Layers/xrRender/ResourceManager.h"

#include "Layers/xrRender/tntQAVI.h"

#ifdef XR_RENDER_DG
#include "Layers/xrRenderPC_DG/dg_diligent.h" // net425 (B4, DG фаза 2.2 (в)): текстуры и цели в обёртках Diligent
#endif
#include "Layers/xrRender/xrTheora_Surface.h"
#include "StateManager/dx11ShaderResourceStateCache.h"
#include "xrResources/Resources.h" // net919 (RS2): асинхронные текстуры
#include "xrCore/frame_census.h"
#include <atomic>
#include <chrono>
#include <thread>

#define PRIORITY_HIGH 12
#define PRIORITY_NORMAL 8
#define PRIORITY_LOW 4

namespace xray::render::RENDER_NAMESPACE
{
void resptrcode_texture::create(LPCSTR _name) { _set(RImplementation.Resources->_CreateTexture(_name)); }
//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
CTexture::CTexture()
{
    pSurface = NULL;
    m_pSRView = NULL;
    pAVI = NULL;
    pTheora = NULL;
    desc_cache = 0;
    seqMSPF = 0;
    flags.MemoryUsage = 0;
    flags.bLoaded = false;
    flags.bUser = false;
    flags.seqCycles = FALSE;
    m_material = 1.0f;
    bind = fastdelegate::FastDelegate2<CBackend&,u32>(this, &CTexture::apply_load);
}

CTexture::~CTexture()
{
    Unload();

    // release external reference
    RImplementation.Resources->_DeleteTexture(this);
}

void CTexture::surface_set(rhi::Texture* surf)
{
#if 0//def DEBUG
    string_path msg_buff;
    xr_sprintf(msg_buff, sizeof(msg_buff), "* Changing texture [%s] current pSurface RefCount =", cName.c_str());
    _SHOW_REF(msg_buff, pSurface);
#endif // DEBUG

    // net804: небо, карты окружения и цветокоррекция ставят поверхность каждый кадр (dxEnvironmentRender,
    // ColorMapManager) - чаще ту же самую. Виды пересоздавались каждый раз: прогон 13.10 - 1,38 млн видов
    // через Diligent и 0,58 млн напрямую за 14753 кадра (~130 на кадр). Тот же ресурс с готовым видом - вид
    // тот же; только срез сбрасывается, как и раньше
    if (surf && surf == pSurface && m_pSRView)
    {
        if (srv_all)
            set_slice(-1);
        return;
    }

    if (surf)
        surf->AddRef();
    _RELEASE(pSurface);

    pSurface = surf;

    if (pSurface)
    {
        desc_update();

        rhi::TexInfo surf_info; // net835: rhi, не GetType
        rhi::tex_info(pSurface, surf_info);
        if (surf_info.dim == 2)
        {
            D3D_SHADER_RESOURCE_VIEW_DESC ViewDesc{};

            if (desc.MiscFlags & D3D_RESOURCE_MISC_TEXTURECUBE)
            {
                ViewDesc.ViewDimension = D3D_SRV_DIMENSION_TEXTURECUBE;
                ViewDesc.TextureCube.MostDetailedMip = 0;
                ViewDesc.TextureCube.MipLevels = desc.MipLevels;
            }
            else
            {
                const bool isArray = desc.ArraySize > 1;
                if (desc.SampleDesc.Count <= 1)
                {
                    ViewDesc.ViewDimension = isArray ? D3D_SRV_DIMENSION_TEXTURE2DARRAY : D3D_SRV_DIMENSION_TEXTURE2D;
                    if (isArray)
                    {
                        ViewDesc.Texture2DArray.MipLevels = desc.MipLevels;
                        ViewDesc.Texture2DArray.ArraySize = desc.ArraySize;
                    }
                    else
                    {
                        ViewDesc.Texture2D.MipLevels = desc.MipLevels;
                    }
                }
                else
                {
                    ViewDesc.ViewDimension = isArray ? D3D_SRV_DIMENSION_TEXTURE2DMSARRAY : D3D_SRV_DIMENSION_TEXTURE2DMS;
                    if (isArray)
                    {
                        ViewDesc.Texture2DMSArray.ArraySize = desc.ArraySize;
                    }
                }
            }

            switch (desc.Format)
            {
            case DXGI_FORMAT_R32G8X24_TYPELESS:
                ViewDesc.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
                break;

            case DXGI_FORMAT_R24G8_TYPELESS:
                ViewDesc.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
                break;

            case DXGI_FORMAT_R32_TYPELESS:
                ViewDesc.Format = DXGI_FORMAT_R32_FLOAT;
                break;

            case DXGI_FORMAT_R16_TYPELESS:
                ViewDesc.Format = DXGI_FORMAT_R16_FLOAT;
                break;
            }

            _RELEASE(srv_all);
            xray::render::note_device_object(xray::render::dok_view);
            CHK_DX(CreateShaderResourceView(pSurface, &ViewDesc, &srv_all));

            srv_per_slice.resize(desc.ArraySize);
            for (u32 id = 0; id < desc.ArraySize; ++id)
            {
                _RELEASE(srv_per_slice[id]);

                if (desc.SampleDesc.Count <= 1)
                {
                    ViewDesc.Texture2DArray.ArraySize = 1;
                    ViewDesc.Texture2DArray.FirstArraySlice = id;
                }
                else
                {
                    ViewDesc.Texture2DMSArray.ArraySize = 1;
                    ViewDesc.Texture2DMSArray.FirstArraySlice = id;
                }
                xray::render::note_device_object(xray::render::dok_view);
                CHK_DX(CreateShaderResourceView(pSurface, &ViewDesc, &srv_per_slice[id]));
            }
            set_slice(-1);
        }
        else
        {
            _RELEASE(m_pSRView);
            xray::render::note_device_object(xray::render::dok_view);
            CHK_DX(CreateShaderResourceView(pSurface, nullptr, &m_pSRView));
        }
    }
}

rhi::Texture* CTexture::surface_get() const
{
    if (pSurface)
        pSurface->AddRef();
    return pSurface;
}

void CTexture::PostLoad()
{
    if (pTheora)
        bind = fastdelegate::FastDelegate2<CBackend&,u32>(this, &CTexture::apply_theora);
    else if (pAVI)
        bind = fastdelegate::FastDelegate2<CBackend&,u32>(this, &CTexture::apply_avi);
    else if (!seqDATA.empty())
        bind = fastdelegate::FastDelegate2<CBackend&,u32>(this, &CTexture::apply_seq);
    else
        bind = fastdelegate::FastDelegate2<CBackend&,u32>(this, &CTexture::apply_normal);
}

void CTexture::apply_load(CBackend& cmd_list, u32 dwStage)
{
    if (!flags.bLoaded)
        Load();
    else
        PostLoad();
    bind(cmd_list, dwStage);
};

void CTexture::Apply(CBackend& cmd_list, u32 dwStage) const
{
    // if( !RImplementation.o.msaa )
    //   VERIFY( !((!pSurface)^(!m_pSRView)) );	//	Both present or both missing
    // else
    //{
    // if( ((!pSurface)^(!m_pSRView)) )
    //   return;
    //}

    if (dwStage < rstVertex) //	Pixel shader stage resources
    {
        cmd_list.SRVSManager.SetPSResource(dwStage, m_pSRView);
    }
    else if (dwStage < rstGeometry) //	Vertex shader stage resources
    {
        cmd_list.SRVSManager.SetVSResource(dwStage - rstVertex, m_pSRView);
    }
    else if (dwStage < rstHull) //	Geometry shader stage resources
    {
        cmd_list.SRVSManager.SetGSResource(dwStage - rstGeometry, m_pSRView);
    }
    else if (dwStage < rstDomain) //	Geometry shader stage resources
    {
        cmd_list.SRVSManager.SetHSResource(dwStage - rstHull, m_pSRView);
    }
    else if (dwStage < rstCompute) //	Geometry shader stage resources
    {
        cmd_list.SRVSManager.SetDSResource(dwStage - rstDomain, m_pSRView);
    }
    else if (dwStage < rstInvalid) //	Geometry shader stage resources
    {
        cmd_list.SRVSManager.SetCSResource(dwStage - rstCompute, m_pSRView);
    }
    else
        VERIFY("Invalid stage");
}

void CTexture::apply_theora(CBackend& cmd_list, u32 dwStage)
{
    if (pTheora->Update(m_play_time != 0xFFFFFFFF ? m_play_time : RHost().Frame().dwTimeContinual))
    {
        rhi::TexInfo surf_info; // net835
        R_ASSERT(rhi::tex_info(pSurface, surf_info) && surf_info.dim == 2);
        rhi::Texture2D* T2D = (rhi::Texture2D*)pSurface;
        D3D_MAPPED_TEXTURE2D mapData;
        RECT rect;
        rect.left = 0;
        rect.top = 0;
        rect.right = pTheora->Width(true);
        rect.bottom = pTheora->Height(true);
        const bool map_dg = dg_map_texture(HW.get_context(cmd_list.context_id), T2D, D3D_MAP_WRITE_DISCARD, mapData); // net836
        R_ASSERT(mapData.pData);
        u32 _w = mapData.RowPitch / 4;
        int _pos = 0;
        pTheora->DecompressFrame((u32*)mapData.pData, _w - rect.right, _pos);
        VERIFY(u32(_pos) == rect.bottom * _w);

        dg_unmap_texture(HW.get_context(cmd_list.context_id), T2D, map_dg); // net836
    }
    Apply(cmd_list, dwStage);
}

void CTexture::apply_avi(CBackend& cmd_list, u32 dwStage) const
{
    // AVI
    if (pAVI->NeedUpdate())
    {
        rhi::TexInfo surf_info; // net835
        R_ASSERT(rhi::tex_info(pSurface, surf_info) && surf_info.dim == 2);
        rhi::Texture2D* T2D = (rhi::Texture2D*)pSurface;
        D3D_MAPPED_TEXTURE2D mapData;

        u8* ptr{};
        pAVI->GetFrame(&ptr);

        const bool map_dg = dg_map_texture(HW.get_context(CHW::IMM_CTX_ID), T2D, D3D_MAP_WRITE_DISCARD, mapData); // net836
        R_ASSERT(mapData.pData);
        size_t rowSize = size_t(pAVI->m_dwWidth) * 4;
        if (mapData.RowPitch == rowSize)
            CopyMemory(mapData.pData, ptr, rowSize * pAVI->m_dwHeight);
        else
        {
            u8* destRow = static_cast<u8*>(mapData.pData);
            for (u32 row = 0; row < pAVI->m_dwHeight; ++row)
            {
                CopyMemory(destRow, ptr, rowSize);
                ptr += rowSize;
                destRow += mapData.RowPitch;
            }
        }
        dg_unmap_texture(HW.get_context(CHW::IMM_CTX_ID), T2D, map_dg); // net836
    }
    Apply(cmd_list, dwStage);
}

void CTexture::apply_seq(CBackend& cmd_list, u32 dwStage)
{
    // SEQ
    u32 frame = RHost().Frame().dwTimeContinual / seqMSPF; // RHost().Frame().dwTimeGlobal
    u32 frame_data = seqDATA.size();
    if (flags.seqCycles)
    {
        u32 frame_id = frame % (frame_data * 2);
        if (frame_id >= frame_data)
            frame_id = (frame_data - 1) - (frame_id % frame_data);
        pSurface = seqDATA[frame_id];
        m_pSRView = m_seqSRView[frame_id];
    }
    else
    {
        u32 frame_id = frame % frame_data;
        pSurface = seqDATA[frame_id];
        m_pSRView = m_seqSRView[frame_id];
    }
    Apply(cmd_list, dwStage);
}

void CTexture::apply_normal(CBackend& cmd_list, u32 dwStage) const
{
    Apply(cmd_list, dwStage);
}

void CTexture::set_slice(int slice)
{
    m_pSRView = (slice < 0) ? srv_all : srv_per_slice[slice];
    curr_slice = slice;
}

// net919 (RS2, resources_plan.md §0): текстура, понадобившаяся в кадре (вне загрузки уровня), грузится на фоновом
// потоке xrResources; до готовности у неё заглушка - общая серая 1x1 (свои ссылки на неё: Unload отпускает как обычно).
// Готовые подменяет главный поток в начале кадра (AsyncPoll из CRender::OnFrame). Только DG (Diligent создаёт
// текстуры с любого потока); загрузка уровня, СДК-путь до первого кадра и не главный поток - как раньше, сразу
namespace
{
#ifdef XR_RENDER_DG
struct TexAsyncJob
{
    CTexture* tex{};
    ref_texture hold; // объект жив до подмены (создаётся и отпускается на главном потоке)
    xr_string name; // копия имени для фонового потока (shared_str на нём не трогаем)
    bool seq{};
    xr_vector<xr_string> frames;
    rhi::Texture* result{};
    u32 mem{};
    xr_vector<rhi::Texture*> frame_tex;
    xr_vector<u32> frame_mem;
    std::atomic<bool> done{false};
};
xr_vector<TexAsyncJob*> s_tex_jobs; // главный поток
rhi::Texture* s_ph_tex{};
rhi::SRV* s_ph_srv{};
bool s_ph_tried{};

bool tex_placeholder()
{
    if (s_ph_tried)
        return s_ph_tex && s_ph_srv;
    s_ph_tried = true;
    static const u32 gray = 0xff808080; // RGBA8: серый, альфа 1 (альфа-тест не вырезает всё)
    dg::TextureSubData sub{&gray, 4, 4};
    dg::TextureInit init;
    init.width = 1;
    init.height = 1;
    init.depth = 1;
    init.array_size = 1;
    init.mip_levels = 1;
    init.dxgi_format = int(DXGI_FORMAT_R8G8B8A8_UNORM);
    init.subs = &sub;
    s_ph_tex = dg::create_texture_immutable(init, "$res_placeholder");
    if (s_ph_tex)
        CreateShaderResourceView(s_ph_tex, nullptr, &s_ph_srv);
    if (!s_ph_tex || !s_ph_srv)
        Msg("! res: texture placeholder not created - in-frame textures load synchronously");
    return s_ph_tex && s_ph_srv;
}
#endif
} // namespace

bool CTexture::IsAsyncPending() const
{
#ifdef XR_RENDER_DG
    return s_ph_tex && pSurface == s_ph_tex;
#else
    return false;
#endif
}

bool CTexture::LoadAsync(const xr_vector<xr_string>* seq_frames)
{
#ifdef XR_RENDER_DG
    if (!ps_r__tex_async || xray::resources::loading() || !xray::resources::on_main_thread() || !tex_placeholder())
        return false;
    auto* job = xr_new<TexAsyncJob>();
    job->tex = this;
    job->hold = this;
    job->name = cName.c_str();
    job->seq = seq_frames != nullptr;
    if (seq_frames)
        job->frames = *seq_frames;
    s_ph_tex->AddRef();
    s_ph_srv->AddRef();
    pSurface = s_ph_tex;
    m_pSRView = s_ph_srv;
    flags.MemoryUsage = 0;
    s_tex_jobs.push_back(job);
    xray::resources::run_background([job] {
        if (job->seq)
        {
            for (const xr_string& f : job->frames)
            {
                u32 mem = 0;
                if (rhi::Texture* t = RImplementation.texture_load(f.c_str(), mem))
                {
                    job->frame_tex.push_back(t);
                    job->frame_mem.push_back(mem);
                }
            }
        }
        else
            job->result = RImplementation.texture_load(job->name.c_str(), job->mem);
        job->done.store(true, std::memory_order_release);
    });
    return true;
#else
    (void)seq_frames;
    return false;
#endif
}

void CTexture::AsyncPoll()
{
#ifdef XR_RENDER_DG
    if (s_tex_jobs.empty())
        return;
    u32 applied = 0;
    for (size_t i = 0; i < s_tex_jobs.size();)
    {
        TexAsyncJob* job = s_tex_jobs[i];
        if (!job->done.load(std::memory_order_acquire))
        {
            ++i;
            continue;
        }
        CTexture* t = job->tex;
        // за время загрузки текстуру могли выгрузить (Unload отпустил заглушку) или подменить - результат не нужен
        if (!t->flags.bLoaded || t->pSurface != s_ph_tex)
        {
            _RELEASE(job->result);
            for (rhi::Texture*& f : job->frame_tex)
                _RELEASE(f);
        }
        else
        {
            _RELEASE(t->m_pSRView); // ссылки на заглушку
            _RELEASE(t->pSurface);
            if (!job->seq)
            {
                t->pSurface = job->result;
                if (t->pSurface)
                {
                    t->flags.MemoryUsage = job->mem;
                    xray::render::note_device_object(xray::render::dok_view);
                    CreateShaderResourceView(t->pSurface, nullptr, &t->m_pSRView);
                }
            }
            else
            {
                for (size_t k = 0; k < job->frame_tex.size(); ++k)
                {
                    t->seqDATA.push_back(job->frame_tex[k]);
                    t->m_seqSRView.push_back(nullptr);
                    xray::render::note_device_object(xray::render::dok_view);
                    CreateShaderResourceView(t->seqDATA.back(), nullptr, &t->m_seqSRView.back());
                    t->flags.MemoryUsage += job->frame_mem[k];
                }
            }
            t->desc_cache = nullptr;
            t->PostLoad();
            ++applied;
        }
        xr_delete(job); // ref_texture отпускается здесь, на главном потоке
        s_tex_jobs[i] = s_tex_jobs.back();
        s_tex_jobs.pop_back();
    }
    if (applied && frame_census::enabled())
        frame_census::add_count("res", "texture_async_applied", applied);
#endif
}

void CTexture::AsyncShutdown()
{
#ifdef XR_RENDER_DG
    // фоновые загрузки создают текстуры через устройство - дождаться их до сноса (не дольше 10 с)
    for (int i = 0; i < 2000; ++i)
    {
        bool all = true;
        for (TexAsyncJob* job : s_tex_jobs)
            all = all && job->done.load(std::memory_order_acquire);
        if (all)
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    AsyncPoll(); // готовые - по местам (или отпустить)
    // не дождались (зависшее чтение) - задачу не удалять: фоновый поток ещё запишет в неё; утечка лучше порчи памяти
    if (!s_tex_jobs.empty())
        Msg("! res: %u texture loads still running at renderer shutdown - left behind", u32(s_tex_jobs.size()));
    s_tex_jobs.clear();
    _RELEASE(s_ph_srv); // текстуры с заглушкой держат свои ссылки - объект уйдёт с последней
    _RELEASE(s_ph_tex);
    s_ph_tried = false;
#endif
}

u32 CTexture::AsyncPending()
{
#ifdef XR_RENDER_DG
    return u32(s_tex_jobs.size());
#else
    return 0;
#endif
}

void CTexture::Preload()
{
    m_bumpmap = RImplementation.Resources->m_textures_description.GetBumpName(cName);
    m_material = RImplementation.Resources->m_textures_description.GetMaterial(cName);
}

void CTexture::Load()
{
    flags.bLoaded = true;
    desc_cache = 0;
    if (pSurface)
        return;

    flags.bUser = false;
    flags.MemoryUsage = 0;
    if (0 == xr_stricmp(cName.c_str(), "$null"))
        return;
    // we need to check only the beginning of the string,
    // so let's use strncmp instead of strstr.
    if (0 == strncmp(cName.c_str(), "$user$", sizeof("$user$") - 1))
    {
        flags.bUser = true;
        return;
    }

    ZoneScoped;

    Preload();

    bool bCreateView = true;

    // Check for OGM
    string_path fn;
    if (FS.exist(fn, "$game_textures$", cName.c_str(), ".ogm"))
    {
        // AVI
        pTheora = xr_new<CTheoraSurface>();
        m_play_time = 0xFFFFFFFF;

        if (!pTheora->Load(fn))
        {
            xr_delete(pTheora);
            FATAL("Can't open video stream");
        }
        else
        {
            flags.MemoryUsage = pTheora->Width(true) * pTheora->Height(true) * 4;
            pTheora->Play(TRUE, RHost().Frame().dwTimeContinual);

            // Now create texture
            rhi::Texture2D* pTexture = 0;
            u32 _w = pTheora->Width(false);
            u32 _h = pTheora->Height(false);

            D3D_TEXTURE2D_DESC desc;
            desc.Width = _w;
            desc.Height = _h;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.SampleDesc.Quality = 0;
            desc.Usage = D3D_USAGE_DYNAMIC;
            desc.BindFlags = D3D_BIND_SHADER_RESOURCE;
            desc.CPUAccessFlags = D3D_CPU_ACCESS_WRITE;
            desc.MiscFlags = 0;
            xray::render::note_device_object(xray::render::dok_texture);
            HRESULT hrr = CreateTexture2D(desc, nullptr, &pTexture);

            pSurface = pTexture;
            if (FAILED(hrr))
            {
                FATAL("Invalid video stream");
                R_CHK(hrr);
                xr_delete(pTheora);
                pSurface = 0;
                m_pSRView = 0;
            }
            else
            {
                xray::render::note_device_object(xray::render::dok_view);
                CHK_DX(CreateShaderResourceView(pSurface, nullptr, &m_pSRView));
            }
        }
    }
    else if (FS.exist(fn, "$game_textures$", cName.c_str(), ".avi"))
    {
        // AVI
        pAVI = xr_new<CAviPlayerCustom>();

        if (!pAVI->Load(fn))
        {
            xr_delete(pAVI);
            FATAL("Can't open video stream");
        }
        else
        {
            flags.MemoryUsage = pAVI->m_dwWidth * pAVI->m_dwHeight * 4;

            // Now create texture
            rhi::Texture2D* pTexture = 0;
            D3D_TEXTURE2D_DESC desc;
            desc.Width = pAVI->m_dwWidth;
            desc.Height = pAVI->m_dwHeight;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.SampleDesc.Quality = 0;
            desc.Usage = D3D_USAGE_DYNAMIC;
            desc.BindFlags = D3D_BIND_SHADER_RESOURCE;
            desc.CPUAccessFlags = D3D_CPU_ACCESS_WRITE;
            desc.MiscFlags = 0;
            xray::render::note_device_object(xray::render::dok_texture);
            HRESULT hrr = CreateTexture2D(desc, nullptr, &pTexture);

            pSurface = pTexture;
            if (FAILED(hrr))
            {
                FATAL("Invalid video stream");
                R_CHK(hrr);
                xr_delete(pAVI);
                pSurface = 0;
                m_pSRView = 0;
            }
            else
            {
                xray::render::note_device_object(xray::render::dok_view);
                CHK_DX(CreateShaderResourceView(pSurface, nullptr, &m_pSRView));
            }
        }
    }
    else if (FS.exist(fn, "$game_textures$", cName.c_str(), ".seq"))
    {
        // Sequence
        string256 buffer;
        IReader* _fs = FS.r_open(fn);

        flags.seqCycles = FALSE;
        _fs->r_string(buffer, sizeof(buffer));
        if (0 == xr_stricmp(buffer, "cycled"))
        {
            flags.seqCycles = TRUE;
            _fs->r_string(buffer, sizeof(buffer));
        }
        u32 fps = atoi(buffer);
        seqMSPF = 1000 / fps;

        // net919: имена кадров - сначала (файл .seq маленький), загрузка кадров - асинхронно, если можно
        xr_vector<xr_string> frames;
        while (!_fs->eof())
        {
            _fs->r_string(buffer, sizeof(buffer));
            _Trim(buffer);
            if (buffer[0])
                frames.emplace_back(buffer);
        }
        FS.r_close(_fs);
        if (!LoadAsync(&frames))
        {
            for (const xr_string& f : frames)
            {
                // Load another texture
                u32 mem = 0;
                pSurface = RImplementation.texture_load(f.c_str(), mem);
                if (pSurface)
                {
                    seqDATA.push_back(pSurface);
                    m_seqSRView.push_back(0);
                    xray::render::note_device_object(xray::render::dok_view);
                    CreateShaderResourceView(seqDATA.back(), nullptr, &m_seqSRView.back());
                    flags.MemoryUsage += mem;
                }
            }
            pSurface = 0;
        }
    }
    else if (!LoadAsync(nullptr)) // net919: в кадре - заглушка и фоновая загрузка
    {
        // Normal texture
        u32 mem = 0;
        pSurface = RImplementation.texture_load(cName.c_str(), mem);

        // Calc memory usage and preload into vid-mem
        if (pSurface)
        {
            flags.MemoryUsage = mem;
            xray::render::note_device_object(xray::render::dok_view);
            CHK_DX(CreateShaderResourceView(pSurface, nullptr, &m_pSRView));
        }
    }

#if defined(DEBUG) && !defined(XR_RENDER_DG) // net847
    if (pSurface)
    {
        pSurface->SetPrivateData(WKPDID_D3DDebugObjectName, cName.size(), cName.c_str());
    }
#endif

    PostLoad();
}

void CTexture::Unload()
{
    ZoneScoped;
#ifdef DEBUG
    string_path msg_buff;
    xr_sprintf(msg_buff, sizeof(msg_buff), "* Unloading texture [%s] pSurface RefCount =", cName.c_str());
    _SHOW_REF(msg_buff, pSurface);
#endif // DEBUG

    flags.bLoaded = FALSE;
    if (!seqDATA.empty())
    {
        for (u32 I = 0; I < seqDATA.size(); I++)
        {
            _RELEASE(seqDATA[I]);
            _RELEASE(m_seqSRView[I]);
        }
        seqDATA.clear();
        m_seqSRView.clear();
        pSurface = 0;

        // У анимированной текстуры m_pSRView - тоже ПСЕВДОНИМ: apply_seq()
        // назначает его из m_seqSRView на текущий кадр, а сами виды уже
        // отпущены циклом выше. Без этой строки проверка ниже видела не-нулевой
        // указатель, не находила его среди srv_all/срезов и отпускала второй
        // раз - слой отладки ловил это исключением прямо в Unload().
        m_pSRView = nullptr;
    }

    _RELEASE(pSurface);

    // m_pSRView отпускался нигде - вот и вся утечка.
    //
    // У обычной текстуры вид создаётся отдельно (CreateShaderResourceView в
    // surface_set/Load) и принадлежит ей. Unload отпускала pSurface, srv_all и
    // срезы, а m_pSRView оставляла жить - а он держит ссылку на саму текстуру,
    // поэтому та не освобождалась вовсе. Перепись живых объектов после свопа
    // показала ровно это: тысяча с лишним rhi::SRV с одной
    // ссылкой и без внутренних, плюс полтора гигабайта кучи на каждый своп.
    //
    // В игре это не всплывало: текстуры выгружаются один раз, на выходе из
    // процесса. Смена рендера на лету делает то же самое каждые пару секунд.
    //
    // Тонкость: у массивов, целей рендера и анимированных текстур m_pSRView -
    // НЕ владелец, а псевдоним: set_slice() назначает его из srv_all или
    // srv_per_slice, apply_seq() - из m_seqSRView. Отпустить его там значило бы
    // освободить чужой объект дважды, поэтому сначала проверяем, не псевдоним ли
    // это (случай последовательности закрыт выше обнулением).
    const bool srv_is_alias = m_pSRView &&
        (m_pSRView == srv_all ||
         std::find(srv_per_slice.begin(), srv_per_slice.end(), m_pSRView) != srv_per_slice.end());

    if (srv_is_alias)
        m_pSRView = nullptr;
    else
        _RELEASE(m_pSRView);

    _RELEASE(srv_all);
    for (auto& srv : srv_per_slice)
    {
        _RELEASE(srv);
    }
    srv_per_slice.clear();
    curr_slice = -1;


    xr_delete(pAVI);
    xr_delete(pTheora);

    bind = fastdelegate::FastDelegate2<CBackend&,u32>(this, &CTexture::apply_load);
}

void CTexture::desc_update()
{
    desc_cache = pSurface;
    if (pSurface)
    {
        // net835: описание - rhi (реестр DG), не GetType/GetDesc родной текстуры
        if (rhi::tex2d_desc(pSurface, desc))
        {
            m_width = desc.Width;
            m_height = desc.Height;
        }
    }
}

D3D_USAGE CTexture::GetUsage()
{
    // net835: rhi (реестр DG), не GetType/GetDesc
    rhi::TexInfo info;
    return rhi::tex_info(pSurface, info) ? info.usage : D3D_USAGE_DEFAULT;
}

void CTexture::video_Play(BOOL looped, u32 _time)
{
    if (pTheora)
        pTheora->Play(looped, (_time != 0xFFFFFFFF) ? (m_play_time = _time) : RHost().Frame().dwTimeContinual);
}

void CTexture::video_Pause(BOOL state) const
{
    if (pTheora)
        pTheora->Pause(state);
}

void CTexture::video_Stop() const
{
    if (pTheora)
        pTheora->Stop();
}

BOOL CTexture::video_IsPlaying() const
{
    return (pTheora) ? pTheora->IsPlaying() : FALSE;
}
} // namespace xray::render::RENDER_NAMESPACE
