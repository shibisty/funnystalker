#pragma once

#include "Engine/xrEngine/api/render/ImGuiRender.h"
#include "Engine/xrEngine/api/render/RmlRender.h" // net965 (U2)

namespace xray::render::RENDER_NAMESPACE
{
class dxImGuiRender final : public IImGuiRender
{
    void SetState(ImDrawData* data);

public:
    void Copy(IImGuiRender& _in) override;

    void Frame() override;
    void Render(ImDrawData* data) override;

    void OnDeviceCreate(ImGuiContext* context) override;
    void OnDeviceDestroy() override;
    void OnDeviceResetBegin() override;
    void OnDeviceResetEnd() override;
};

// net965 (U2, doc/ui_plan.md): новый интерфейс (RmlUi) - рисует DG через Diligent (dg_rml.cpp); R4/GL - нет.
// Здесь, а не в своём файле: dxImGuiRender уже входит во все модули рендера.
class dxRmlRender final : public IRmlRender
{
    xr_unordered_map<u64, ref_texture> m_engine_textures; // текстуры движка живы, пока RmlUi их держит

public:
    ~dxRmlRender() override;
    bool Available() override;
    u64 CreateGeometry(const RmlVertex* vertices, u32 vertex_count, const int* indices, u32 index_count) override;
    void ReleaseGeometry(u64 geometry) override;
    u64 LoadTexture(pcstr engine_name, int& width, int& height) override;
    u64 CreateTexture(const u8* rgba, int width, int height) override;
    void ReleaseTexture(u64 texture) override;
    void BeginFrame(int width, int height) override;
    void SetTransform(const float* matrix) override;
    void SetScissor(bool enable, int x, int y, int width, int height) override;
    void Draw(u64 geometry, float translate_x, float translate_y, u64 texture) override;
    void EndFrame() override;
};
} // namespace xray::render::RENDER_NAMESPACE
