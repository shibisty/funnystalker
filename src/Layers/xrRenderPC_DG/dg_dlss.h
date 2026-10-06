#pragma once
// net443 (B4, DG (д'), dg_plan.md 3.8): DLSS через NGX (NVIDIA DLSS SDK, Externals/DLSS) на устройстве D3D11 модуля.
// Сначала - DLAA (родное разрешение, вместо TAA DG); входы готовит dg::dlss (dg_passes.cpp). Типов NGX здесь нет.
struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11Resource;

namespace xray::render::dg::ngx
{
// Ленивая инициализация NGX (раз); false - нет (не NVIDIA, старый драйвер, нет nvngx_dlss.dll) - причина в логе
bool available(ID3D11Device* device);

struct Eval
{
    ID3D11DeviceContext* ctx{};
    ID3D11Resource* color{}; // кадр (с дрожанием), LDR
    ID3D11Resource* output{}; // итог (UAV)
    ID3D11Resource* depth{}; // глубина 0..1 (R32F)
    ID3D11Resource* motion{}; // RG16F: прошлый - текущий, пиксели
    ID3D11Resource* bias{}; // R8: доля текущего кадра (прозрачное), nullptr - нет
    unsigned width{}; // вход (сцена)
    unsigned height{};
    unsigned out_width{}; // net445: выход (экран); = вход - DLAA
    unsigned out_height{};
    int mode{}; // net445: dg_dlss_mode - 0 DLAA, 1 качество, 2 баланс, 3 производительность, 4 ультра
    float jitter_x{}; // пиксели, как у проекции (dg_dlss_jitter переворачивает)
    float jitter_y{};
    bool reset{};
    int preset{}; // dg_dlss_preset: 0 - по умолчанию, иначе значение NVSDK_NGX_DLSS_Hint_Render_Preset_* (10 J, 11 K, 12 L, 13 M)
};
bool evaluate(const Eval& e);

void shutdown(ID3D11Device* device);
} // namespace xray::render::dg::ngx
