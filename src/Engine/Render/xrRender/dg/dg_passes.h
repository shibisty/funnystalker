#pragma once
#include "dg_gi.h" // net1105: GiLightParams
// net434 (B4, DG фаза 2.2 (д') - «замена по фазам», doc/render_plan.md): проходы DG прямо на Diligent. Старые фазы R4
// живут на D3D11 в том же кадре; на стыке: перед проходом Diligent - InvalidateState (dg_passes.cpp), после -
// RCache.Invalidate() у движка (его кэши состояний не знают, что ставил Diligent).
// Типов Diligent здесь нет: заголовок включает общий код R4 под XR_RENDER_DG.
struct ID3D11Resource;
struct ID3D11Buffer; // net508
namespace Diligent
{
struct IBuffer; // net845
struct ITexture; // net847: цели движка - сами ITexture (rhi::Texture)
struct IBufferView;
} // namespace Diligent
struct ID3D11ShaderResourceView;

namespace xray::render::dg
{
// Экспозиция (бывший phase_luminance R4): bloom 256x256 -> 64x64 -> 8x8 -> 1x1 со сглаживанием по прошлой.
// Те же формулы и точки выборок, что у bloom_luminance_1..3 (gamedata/shaders/r3), свои шейдеры DG.
struct LuminanceTargets
{
    Diligent::ITexture* bloom{}; // rt_Bloom_1, вход
    Diligent::ITexture* lum64{}; // rt_LUM_64
    Diligent::ITexture* lum8{}; // rt_LUM_8
    Diligent::ITexture* prev{}; // пул: прошлая экспозиция (src)
    Diligent::ITexture* dest{}; // пул: новая (dest)
    // net472: экспозиция по гистограмме - вкл (1/0), доли отсечения снизу/сверху, ключ (множитель яркости)
    float hist[4]{0.f, 0.5f, 0.95f, 1.f};
    // net473: привыкание глаза - вкл (1/0), время к свету и к темноте (с, постоянная), шаг кадра (с)
    float adapt[4]{0.f, 0.6f, 3.f, 0.f};
    // net553: предел множителя экспозиции (тёмный кадр вытягивается не больше чем в столько раз); 0 - без предела
    float max_scale{};
};
// middle_gray - как у R4 (x, y, z - кривая, w - доля подстройки). true - сделано Diligent; false - не вышло
// (Diligent нет, цель не обёрнута, шейдер не собрался) - рисует R4
bool luminance(const LuminanceTargets& t, const float middle_gray[4], float bloom_w, float bloom_h);

// net437 (dg_plan.md 3.8): TAA - кадр копится с историей (RGBA16F, своя у Diligent). Векторы движения - по камере:
// точка G-буфера (rt_Position, вид) -> прошлый кадр; небо (глубина >= 0,99999, rmFar) - луч без переноса; худ
// (глубина < 0,02, rmNear) движется с камерой - на месте. История ограничена соседями текущего кадра (дисперсия в
// YCoCg), выборка истории - Катмулл-Ром. Скиннинг, листва, частицы - следующими шагами (свои векторы).
struct TaaInputs
{
    Diligent::ITexture* color{}; // rt_Generic_0: вход и выход
    Diligent::ITexture* position{}; // rt_Position: точка в пространстве вида (xyz)
    Diligent::ITexture* depth{}; // rt_Base_Depth (R24G8): маски худа и неба
    Diligent::ITexture* velocity{}; // net439: rt_Velocity (RGBA16F) - смещение точки за кадр (вид); nullptr - только камера
    float reproject[16]{}; // Fmatrix: вид этого кадра -> отсечение прошлого (строка * матрица)
    float proj[4]{}; // _11, _22, _31, _32 проекции этого кадра (с дрожанием)
    float blend{0.1f}; // доля нового кадра
    bool reset{}; // историю не брать
    int debug{}; // dg_taa_debug: 1 - сдвиг с прошлого кадра и маски, 2 - вклад TAA и ограничение
    float reactive{}; // net442: сила реакции на прозрачное (dg_taa_reactive); снимок - taa_opaque
    float sky_bias{}; // net586: DLSS - маска «брать текущий кадр» на небе (облака, звёзды), 0..1 (dg_dlss_sky)
    float clip_static{2.5f}; // net494: dg_taa_clip - ширина коробки истории на месте (сигм)
    float antiflicker{1.f}; // net494: dg_taa_antiflicker - веса по яркости
    bool unjitter{true}; // net499: dg_taa_unjitter - точка прошлого кадра без дрожания этого
    // net443: DLSS
    float jitter[2]{}; // дрожание проекции, пиксели (x вправо, y вниз)
    int dlss_preset{}; // dg_dlss_preset
    int dlss_jitter{}; // dg_dlss_jitter: 1 - x, 2 - y с обратным знаком
    // net445: DLSS-SR - выход полного размера (rt_Generic_0 при dg_render_scale < 1); nullptr - в color (DLAA)
    Diligent::ITexture* output{};
    int dlss_mode{}; // dg_dlss_mode: 0 DLAA, 1 качество, 2 баланс, 3 производительность, 4 ультра
    float hud_proj[4]{}; // net447: _11, _22, _31, _32 проекции худа (с дрожанием); _11 = 0 - худ без векторов
};
// true - сделано Diligent; false - нет (обёртки нет, шейдер не собрался) - кадр без TAA
bool taa(const TaaInputs& in);
// net467: G-буфер 2 (dg_gbuffer) - TAA и GTAO берут z из rt_Position.x (R32F), нормаль - октаэдром из rt_Normal.xy.
// Ставит рендер при создании (CRender::create); шейдеры проходов собираются с DG_GBUFFER2 при первом использовании
void set_gbuffer2(bool on);

// net468 (GB2): гибрид глубины - G-буфер z не пишет (цель 0 не привязана), после G-буфера этот проход переводит
// буфер глубины сцены в линейную z вида (rt_Position, R32F): небо (>= 0,99999) - 0, худ (< 0,02, rmNear) - по
// проекции худа. proj - _33, _43 проекции сцены; hud - то же у худа (hud[1] = 0 - худа нет: по проекции сцены)
struct LinearDepthInputs
{
    Diligent::ITexture* depth{}; // глубина сцены (R24G8)
    Diligent::ITexture* output{}; // rt_Position (R32F)
    float proj[2]{};
    float hud[2]{};
};
bool linear_depth(const LinearDepthInputs& in);

// net478 (dg_plan 3.6.1): SSR - отражения в экранном пространстве. После сборки 1, до прозрачного: копия кадра
// (непрозрачное, уже тонмаппинг) -> луч от точки по отражённому направлению в виде, марш по z вида (rt_Position) ->
// попавшее - цвет кадра в точке попадания x доля отражения (split-sum, металл - цвет альбедо) x затухания (край экрана,
// длина луча, шероховатость, луч к камере) - прибавляется к кадру. Только G-буфер 2
struct SsrInputs
{
    Diligent::ITexture* color{}; // rt_Generic_0 (сцены): вход и выход (прибавка)
    Diligent::ITexture* position{}; // rt_Position (R32F, z вида)
    Diligent::ITexture* normal{}; // rt_Normal (октаэдр, блеск, hemi/материал)
    Diligent::ITexture* albedo{}; // rt_Color (альбедо, блеск после дождя)
    float proj[4]{}; // _11, _22, _31, _32 (с дрожанием)
    float strength{1.f}; // dg_ssr
    float max_rough{0.6f}; // dg_ssr_rough - шероховатее - не отражает
    float distance{40.f}; // dg_ssr_dist, м
    float steps{24.f}; // dg_ssr_steps
    float thickness{0.5f}; // dg_ssr_thick, м
    float rough0{0.85f}, rough1{0.25f}; // как dg_pbr_rough0/1
    float metal{1.f}; // dg_pbr_metal
    float wet_boost{3.f}; // net483: dg_ssr_wet_boost
    float wet_rough{0.3f}; // net1030: dg_wet_rough - шероховатость мокрого = сухая x это
    float wet_film{1.f}; // net1034: dg_wet_film - гладь воды к горизонту
    bool glossy{true}; // net603: матовое отражение по GGX (TAA сводит выборки)
    float glossy_bias{0.7f}; // net603: доля хвоста GGX
    bool hiz{true}; // net604: обход по пирамиде Hi-Z (дальние лучи)
    float wet{1.f}; // net482: dg_ssr_wet - мокрое (прибавка дождя к блеску) - гладкое
    float gloss{4.f}; // net481: dg_ssr_gloss - множитель блеска для шероховатости SSR
    float debug{}; // net479: dg_ssr_debug - 1 маска (зелёный попадание/вес, синий промах, красный шероховато), 2 цвет, 3 блеск
    unsigned frame{};
};
bool ssr(const SsrInputs& in);
// net630: SSGI - отражённый свет по экрану (лучи в полусфере нормали, цвет кадра в попадании), прибавкой к color
struct SsgiInputs
{
    Diligent::ITexture* color{}; // rt_Generic_0: вход и выход (прибавка)
    Diligent::ITexture* position{}; // rt_Position (z вида)
    Diligent::ITexture* normal{}; // rt_Normal
    Diligent::ITexture* albedo{}; // rt_Color
    float proj[4]{};
    float strength{1.f}; // dg_ssgi
    float radius{3.f}; // dg_ssgi_radius, м
    int rays{6}; // dg_ssgi_rays
    int steps{10}; // dg_ssgi_steps
    float thickness{0.5f}; // dg_ssgi_thick, м
    float clamp{4.f}; // предел яркости попадания (светлячки)
    float debug{}; // dg_ssgi_debug: 1 - только отражённый свет
    bool half{true}; // net634: dg_ssgi_half - счёт в половинном разрешении + апскейл по z
    unsigned frame{};
};
bool ssgi(const SsgiInputs& in);
// net1101 (GI G2d/G3): отладочный вид SDF поверх кадра - лучи из камеры по каскадам. 1 - кирпичи, 2 - SDF с освещением по
// нормали, 3 - число шагов, 4 - сверка с глубиной G-буфера (зелёный - в пределах двух вокселей, красный - SDF ближе, синий - дальше)
struct GiViewInputs
{
    Diligent::ITexture* color{}; // rt_Generic_0: рисуется поверх (смешением)
    Diligent::ITexture* position{}; // rt_Position (z вида)
    float proj[4]{}; // _11, _22, _31, _32
    float right[3]{}, up[3]{}, fwd[3]{}, cam[3]{}; // камера в мире
    int mode{};
};
bool gi_view(const GiViewInputs& in);

// net1105 (GI G4): освещение кэша излучения (захват альбедо с G-буфера + свет солнца и неба в ячейки)
struct GiLightInputs
{
    Diligent::ITexture* position{}; // rt_Position (z вида)
    Diligent::ITexture* normal{}; // rt_Normal
    Diligent::ITexture* albedo{}; // rt_Color
    GiLightParams params; // камера, солнце, небо (размер G-буфера берётся из текстуры)
};
bool gi_light(const GiLightInputs& in);

// net1106 (GI G5): диффузный свет зондов в кадр - albedo * освещённость (билинейно по 4 зондам с весами по нормали и глубине)
struct GiApplyInputs
{
    Diligent::ITexture* color{}; // rt_Generic_0: прибавка
    Diligent::ITexture* position{}; // rt_Position (z вида)
    Diligent::ITexture* normal{}; // rt_Normal
    Diligent::ITexture* albedo{}; // rt_Color
    float right[3]{}, up[3]{}, fwd[3]{};
    float scale{1.f};
    int mode{}; // 1 - прибавка отскока; 2 - только albedo * полный свет (вместо кадра); 3 - только освещённость
};
bool gi_apply(const GiApplyInputs& in);

// net1107 (GI G6): отражения по SDF - луч по зеркальному (GGX) направлению, в попадании излучение кэша; прибавкой к кадру
struct GiSpecInputs
{
    Diligent::ITexture* color{}; // rt_Generic_0: прибавка
    Diligent::ITexture* position{}; // rt_Position
    Diligent::ITexture* normal{}; // rt_Normal
    Diligent::ITexture* albedo{}; // rt_Color (альбедо, блеск)
    float proj[4]{};
    float right[3]{}, up[3]{}, fwd[3]{}, cam[3]{};
    float strength{1.f};
    float rough0{0.85f}, rough1{0.25f}, gloss{4.f}, metal{1.f}, max_rough{0.6f}; // как у SSR
    unsigned frame{};
    int mode{}; // 1 - прибавка (промах = 0, там отражение неба движка), 2 - только отражение вместо кадра
};
bool gi_spec(const GiSpecInputs& in);

// net632: зонды отражённого света - сетка вокруг камеры (CPU, лучи по статике), прибавкой к color до SSGI
struct ProbeInputs
{
    Diligent::ITexture* color{}; // rt_Generic_0: выход (прибавка)
    Diligent::ITexture* position{}; // rt_Position (z вида)
    Diligent::ITexture* normal{}; // rt_Normal
    Diligent::ITexture* albedo{}; // rt_Color
    Diligent::ITexture* ao{}; // rt_ssao_temp (s_occ) или null
    float proj[4]{};
    float inv_view[12]{}; // 3 строки: мир = строка . (x, y, z, 1) вида
    const float* sun{}; // w*h*w float4: передача солнца (a, b.xyz), свет = a + dot(b, n)
    const float* sky{}; // w*h*w float4: передача неба (a, b.xyz)
    const float* info{}; // w*h*w float2: x - зонд годен (0/1), y - доля лучей в стену (замкнутость)
    const float* la{}; // net633: w*h*w float4: свет источников a.rgb (готовый цвет)
    const float* lb{}; // net633: w*h*w float4: b.xyz по яркости, w - яркость a
    const float* tint{}; // net685: w*h*w float4: rgb - оттенок отражённого (альбедо стен вокруг / яркость), w - альбедо (0 - нет)
    // net689/690: видимость (E3): w*h*w float4 x 4 - дальности 16 лучей зонда (спираль, как в phase_combine) - свет зонда
    // не проходит сквозь стены
    const float* vis0{};
    const float* vis1{};
    const float* vis2{};
    const float* vis3{};
    bool vis_on{true};
    float light_strength{1.f}; // net633: dg_probe_lights
    bool dirty{}; // данные сетки менялись - залить
    unsigned w{}, h{};
    float spacing{2.f};
    float origin[3]{}; // мир, центр зонда [0,0,0]
    unsigned cascades{1}; // net637: каскадов (в текстурах друг над другом по высоте, по h каждый)
    float spacing1{6.f}; // net637: дальний каскад
    float origin1[3]{};
    float sun_color[3]{};
    float sky_color[3]{};
    float amb_color[3]{};
    float strength{1.f}; // dg_probe
    float wall_albedo{0.35f}; // dg_probe_albedo - альбедо стен в окружении (для окружающего отражённого)
    float debug{}; // dg_probe_debug: 1 - только свет зондов, 2 - годность/замкнутость, 3 - сетка
};
bool probes(const ProbeInputs& in);
// net685: альбедо с экрана (окружение E1) - count точек G-буфера по хешу метки tag (одинаково на ЦП): float4(альбедо rgb
// как в rt_Color, z вида); копия в кольцо, чтение через 4 кадра. out - образцы более раннего запуска с меткой tag_out
// и размером экрана out_w x out_h (out = nullptr - готового нет)
// net686: локальные кубы отражений (окружение E2). Кубы res x res x 6 в ячейках сетки у камеры (слот - по ячейке мира
// по модулю), считает ЦП (лучи по статике, альбедо E1); в текселе передачи: солнце rgb + промах, небо rgb + дальность,
// источники rgb. Здесь - заливка изменённых слотов и прибавка отражения к кадру (до SSR: SSR замещает, где попал)
struct RCubeInputs
{
    Diligent::ITexture* color{}; // rt_Generic_0 - прибавка
    Diligent::ITexture* position{};
    Diligent::ITexture* normal{};
    Diligent::ITexture* albedo{};
    float proj[4]{};
    float inv_view[12]{};
    unsigned slots{}, res{16};
    const float* data{}; // [слот][3][6 граней][res*res] float4
    const unsigned* upload{}; // слоты к заливке
    unsigned upload_count{};
    const float* meta{}; // [слот] 3 x float4: центр + годен, мин бокса, макс бокса
    float grid[4]{}; // шаг по xz, шаг по y, слотов по x/z, по y
    float sun_color[3]{}, sky_color[3]{};
    float strength{1.f};
    float rough0{0.85f}, rough1{0.25f}, gloss{4.f}, metal{1.f};
    float debug{};
    // net699 (E4.3): свет захвата на GPU - солнце с тенью каскадов кадра (как у тумана), небо - hemi захвата
    Diligent::ITexture* smap{}; // rt_smap_depth
    unsigned cascades{};
    float shadow[64]{}; // по каскаду: мир -> (u, v, глубина карты)
    float sun_dir[3]{}; // направление лучей солнца (мир)
    bool gpu_light{}; // dg_rcube_gpu
};
bool rcubes(const RCubeInputs& in);
// net695: массив захвата G-буфера кубов (E4): родная текстура D3D11 (куб-массив, slots * 6 граней res²);
// net699: kind 0 - альбедо RGBA8, 1 - нормаль RGBA16 UNORM, 2 - z R32F
Diligent::ITexture* rcube_capture_array(unsigned slots, unsigned res, unsigned kind = 0);
// net939 (FP4.1): атласы импосторов деревьев - Texture2DArray, слой на породу (8x8 кадров полуоктаэдра);
// kind 0 - альбедо RGBA8 (как rt_Color), 1 - нормаль RGBA16 UNORM (как rt_Normal), 2 - z вида R32F (покрытие: 0 - пусто)
Diligent::ITexture* fp4_atlas_array(unsigned slices, unsigned res, unsigned kind);
void fp4_atlas_release();
struct AlbedoGatherInputs
{
    Diligent::ITexture* albedo{}; // rt_Color
    Diligent::ITexture* position{}; // rt_Position (z вида)
    unsigned count{256};
    unsigned tag{};
};
bool albedo_gather(const AlbedoGatherInputs& in, const float*& out, unsigned& n, unsigned& tag_out, unsigned& out_w,
    unsigned& out_h);
// net644: искры в луче - пылинки/капли в свете фонаря и ламп (процедурное поле в мире), прибавкой к кадру после TAA
struct MotesInputs
{
    Diligent::ITexture* color{}; // кадр (после TAA и растяжки) - прибавка
    Diligent::ITexture* position{}; // rt_Position (z вида, разрешение сцены)
    float min_light{0.003f}; // net894: наименьшая яркость пылинки в центре отпечатка (тусклее - не рисуется)
    float proj[2]{}; // _11, _22
    float inv_view[12]{}; // вид -> мир, 3 строки
    float cam[3]{};
    float time{};
    const float* lights{}; // по 3 x float4, как у тумана (m_dg_fog_lights)
    unsigned light_count{};
    float strength{1.f}; // dg_motes x контраст с окружением
    float cell{0.12f}; // dg_motes_cell, м
    float density{0.08f}; // dg_motes_density - доля ячеек
    float distance{10.f}; // dg_motes_dist, м
    float size{0.003f}; // dg_motes_size - радиус, м
    float twinkle{0.6f};
    float anisotropy{0.6f};
    float wind[4]{}; // xyz - снос (м), w - колыхание (доля ячейки)
    // net646: где пылинки - в помещении (карта «под крышей» тумана, net523) и в тумане (fogness 0..1 снаружи)
    const unsigned char* indoor{};
    unsigned indoor_w{}, indoor_h{};
    float indoor_cell{4.f};
    float indoor_origin[3]{};
    float fogness{};
    float cap{1.5f}; // предел яркости одной пылинки (яркость)
    // net719: пылинки в лучах солнца - видимость солнца из сетки тумана (свет частиц, net718)
    float sun_dir[3]{}; // направление лучей
    float sun_color[3]{};
    float sun_strength{}; // dg_motes_sun (0 - нет)
    float sun_distance{6.f}; // dg_motes_sun_dist, м
    float fog_near{0.5f}, fog_k{}; // сетка тумана: near и 1/ln(far/near) (0 - тумана нет)
};
bool motes(const MotesInputs& in);
// net721 (F4.0): брызги дождя - GPU-частицы (рождение по карте дождя, движение, касание глубины кадра), после TAA
// net723 (F4.1): общий буфер GPU-частиц - и частицы попаданий (осколки, пыль, искры, щепки, комья) с отскоком
struct GpuParticleInputs
{
    Diligent::ITexture* color{}; // кадр (после TAA и растяжки)
    Diligent::ITexture* position{}; // rt_Position (z вида)
    Diligent::ITexture* rain_map{}; // rt_smap_rain (вид сверху); nullptr - брызг не рождать (частицы доигрывают)
    float rain_proj[12]{}; // мир -> карта дождя (uv, глубина), 3 строки
    float proj[2]{};
    float inv_view[12]{};
    float cam[3]{};
    float view_dir[3]{};
    float time{}, dt{};
    float rain{}; // сила дождя сейчас 0..1
    float rate{60.f}; // dg_splash_rate - брызг на м² в с при полном дожде
    float distance{18.f}; // dg_splash_dist, м
    float strength{1.f}; // dg_splash
    float size{1.f}; // dg_splash_size
    int debug{};
    float fog_near{0.5f}, fog_k{}; // сетка тумана (свет частиц net718)
    float fallback[3]{}; // свет без сетки
    // net723: попадания кадра - по 8 float: точка xyz, размер следа; нормаль xyz, класс (1 камень, 2 металл, 3 дерево,
    // 4 земля); до 64
    const float* hits{};
    unsigned hit_count{};
    float hit_scale{1.f}; // dg_impact - множитель числа частиц (0 - нет)
    // net725: таблица видов (16 x 7 x float4, net730) и классов (8 x 2 x float4) - configs\fx\gpu_particles.ltx
    const float* kinds{};
    const float* classes{};
    // net726 (A1): постоянные источники кадра - по 8 float: точка, число частиц; направление, вид (2..15)
    const float* streams{};
    unsigned stream_count{};
    // net727 (A2): ветер (xyz м/с, w порывистость) и силовые поля - по 12 float (см. g_field), до 32
    float wind[4]{};
    float sun[4]{}; // net729 (A3): xyz - направление на солнце, w - сила подсветки клубов (0 - ночь)
    float haze{1.f}; // net730 (A4): марево над пламенем (dg_particles_haze; 0 - нет)
    float fall_count{}; // net734 (C): капель падающего дождя при силе 1 (dg_rain_drops; 0 - нет, старый дождь)
    float fall_size{1.f}; // dg_rain_drop_size
    float drip_rate{}; // net735: проб края крыш в кадре (dg_rain_drips; 0 - нет капели)
    float wet{}; // net735: мокрость мира 0..1 (капель после дождя)
    // net736: карта воды (как у дымки над водой) - круги от капель: по 2 float (доля, высота x доля), water_w^2 ячеек
    const float* water{};
    unsigned water_w{};
    float water_cell{4.f};
    float water_origin[2]{};
    const float* fields{};
    unsigned field_count{};
};
bool gpu_particles(const GpuParticleInputs& in);
// net443: DLAA (DLSS на родном разрешении, NGX) вместо taa - те же входы: проход ps_mv (векторы в пикселях, глубина,
// маска реакции) -> NGX -> итог в color. false - нет (не NVIDIA, драйвер, nvngx_dlss.dll) - тогда taa
bool dlss(const TaaInputs& in);
// net442: снимок кадра до прозрачного (rt_Generic_0 перед cb_forward) - TAA сравнивает с ним итог: где прозрачное
// (частицы, вода, дождь) изменило кадр, истории меньше. На один кадр; нет снимка - без маски
bool taa_opaque(Diligent::ITexture* color);
// net444: растянуть src на весь dst (билинейно) - сцена в пониженном разрешении -> полное (dg_render_scale)
bool blit(Diligent::ITexture* src, Diligent::ITexture* dst);

// net1409: разбор кадра (консоль r_view, SDK - список «Этапы кадра»): вместо итога показать один из промежуточных
// буферов. Пишет в output (rt_Generic_0) перед итоговой сборкой, так что картинка дальше идёт обычным путём.
// mode: 1 - альбедо (rt_Color.rgb), 2 - нормали (вид, n * 0.5 + 0.5), 3 - глубина (лог. шкала до 500 м),
// 4 - блеск (rt_Color.a), 5 - накопленный свет (rt_Accumulator, сжат до [0, 1]), 6 - AO (rt_ssao_temp).
constexpr int kFrameViewModes = 6;
struct FrameViewInputs
{
    int mode{};                     // 1..kFrameViewModes
    Diligent::ITexture* color{};    // rt_Color
    Diligent::ITexture* position{}; // rt_Position
    Diligent::ITexture* normal{};   // rt_Normal (может не быть при gbuffer_opt)
    Diligent::ITexture* accum{};    // rt_Accumulator
    Diligent::ITexture* ao{};       // rt_ssao_temp (может не быть)
    Diligent::ITexture* output{};   // rt_Generic_0
    bool gbuffer_opt{};             // без G-буфера 2: нормаль упакована в rt_Position.xy
};
bool frame_view(const FrameViewInputs& in);

// net448: GTAO (по XeGTAO) вместо SSAO/HDAO/HBAO R4 - проход в разрешении сцены по rt_Position (z, нормаль при
// gbuffer_opt) и глубине (маски худа и неба), затем размытие 3x3 по глубине и (net449) накопление по кадрам -
// в output (rt_ssao_temp, R16F).
// Сборка 1 (DG_GTAO) берёт AO из s_occ. false - не сделано (обёртки нет, шейдер) - вызывающий ставит AO 1
struct GtaoInputs
{
    Diligent::ITexture* position{}; // rt_Position
    Diligent::ITexture* normal{}; // rt_Normal (без gbuffer_opt; иначе нормаль - в rt_Position.xy)
    Diligent::ITexture* depth{}; // глубина сцены (R24G8)
    Diligent::ITexture* output{}; // rt_ssao_temp
    float proj[4]{}; // _11, _22, _31, _32 проекции (с дрожанием)
    bool gbuffer_opt{};
    float radius{0.5f}; // dg_gtao_radius, м
    float power{2.2f}; // dg_gtao_power
    int quality{2}; // dg_gtao_quality
    unsigned frame{}; // шум по кадрам
    // net449: накопление по кадрам (как у TAA): history - прошлый кадр есть (TAA, без разрыва камеры)
    Diligent::ITexture* velocity{}; // rt_Velocity; nullptr - только камера
    float reproject[16]{}; // вид этого кадра -> отсечение прошлого
    bool history{};
    float blend{0.2f}; // dg_gtao_blend - доля нового кадра (1 - без накопления)
};
bool gtao(const GtaoInputs& in);

// net491: объёмный туман на фрокселях (dg_plan 3.4) - сетка 160x90x64 в пирамиде вида; свет - солнце с тенью
// каскадов (rt_smap_depth - массив по каскадам) и окружающий. Матрицы - строки Fmatrix (как у reproject).
// Возврат - родная 3D-текстура итога (RGBA16F: rgb - рассеяние, a - пропускание до среза) для s_dg_fog сборки 1;
// nullptr - нет
struct FogInputs
{
    Diligent::ITexture* smap{}; // rt_smap_depth
    unsigned cascades{}; // сколько каскадов в shadow (0 - без тени)
    float shadow[64]{}; // по каскаду: мир -> (u, v, глубина карты)
    float inv_view[16]{}; // вид -> мир
    float proj[4]{}; // _11, _22, _31, _32 (с дрожанием TAA)
    float sun_dir[3]{}; // направление лучей солнца (мир)
    float sun_color[3]{};
    float sun_scale{1.f}; // dg_fog_sun
    float ambient[3]{}; // уже x dg_fog_ambient
    float density{0.004f}; // 1/м
    float height_falloff{0.05f}; // 1/м, от высоты камеры
    float anisotropy{0.6f}; // g Хеньи-Гринстейна
    float near_dist{0.5f}, far_dist{120.f};
    float camera_y{};
    unsigned frame{};
    // net498: накопление по кадрам - вид и вид·проекция прошлого кадра (без дрожания), история есть, доля нового
    float prev_view[16]{};
    float prev_viewproj[16]{};
    bool history{};
    float blend{0.15f}; // dg_fog_blend
    // net501: шум плотности в мире - сдвиг (ветер, м), размер клочьев (м), сила
    float noise_offset[3]{};
    float noise_size{30.f};
    float noise{0.6f};
    // net515: источники света кадра - по 3 x float4 (позиция и дальность, направление и cos конуса или -2, цвет)
    const float* lights{};
    unsigned light_count{};
    float light_scale{1.f}; // dg_fog_lights
    unsigned res{}; // net517: dg_fog_res - сетка 160x90 / 240x135 / 320x180
    int debug{}; // net518: dg_fog_debug
    float iso{0.4f}; // net522: dg_fog_iso - доля изотропного рассеяния
    float rain_scatter{}; // net525: рассеяние света источников на каплях (1/м) = сила дождя x dg_fog_rain
    // net526: тени прожекторов - до 4 слоёв (fog_light_shadow_copy прошлого кадра), по 16 float: строки Fmatrix
    // мир -> отсечение света (combine); слой источника - в его 3-й строке, w = слой + 1 (0 - без тени)
    const float* lsm{};
    unsigned lsm_count{};
    // net544: облака пыли от попаданий - по 5 float: центр xyz, радиус, плотность (1/м); до 32
    const float* dust{};
    unsigned dust_count{};
    // net523: локальный туман помещений - карта «под крышей» (R8, w x h x w ячеек по cell м, угол origin), nullptr - нет
    const unsigned char* indoor{};
    unsigned indoor_w{}, indoor_h{};
    float indoor_cell{4.f};
    float indoor_origin[3]{};
    float indoor_dust{4.f};
    float indoor_ambient{0.25f};
    float cloud_shadow{}; // net559: тень облаков в тумане (сила; 0 - нет) - лучи в разрывах облаков
    // net643: дымка над водой - карта воды (w x w ячеек по cell м, угол origin xz; float2: покрытие, высота x покрытие),
    // nullptr - нет; плотность у поверхности (1/м, уже x условия), толщина слоя (м)
    const float* water{};
    unsigned water_w{};
    float water_cell{4.f};
    float water_origin[2]{};
    float mist_density{};
    float mist_height{3.f};
    float mist_light{2.f}; // net649: dg_fog_mist_light - добавка окружающего света дымке (белёсая, не тёмная)
    // net737 (D1): подвижный туман - поля кадра (по 12 float, как у частиц: тела раздвигают, аномалии закручивают),
    // шаг кадра (с), снос ветром (м/с, как у шума), сила (dg_fog_move; 0 - выкл)
    const float* fields{};
    unsigned field_count{};
    float dt{};
    float move_wind[3]{};
    float move{1.f};
    // net583: эпиполярные лучи солнца - глубина сцены (rt_Position, z вида), солнце на экране (uv), 1 - солнце /
    // -1 - антисолнце (за спиной) / 0 - нет, сила (0 - выкл: солнце в сетке, как раньше), линий, точек на линии, шагов,
    // дальность марша по сцене и по небу (м)
    Diligent::ITexture* epi_position{};
    float epi_sun_uv[2]{};
    float epi_sun_side{};
    float epi_strength{};
    float epi_contrast{3.f}; // net592: контраст лучей (1 - физично)
    unsigned epi_slices{512}, epi_samples{256}, epi_steps{32};
    float epi_dist{400.f}, epi_sky_dist{800.f};
};
Diligent::ITexture* fog(const FogInputs& in);
Diligent::ITexture* epipolar_result(); // net583: RGBA16F по экрану - добавка лучей солнца (после fog того же кадра), nullptr - нет
// net718: свет ячеек сетки тумана для частиц (RGBA16F 3D, как итог тумана) - после fog того же кадра
Diligent::ITexture* fog_particle_light();
// net526: скопировать тень прожектора из карты (слой 0 rt_smap_depth, область источника u0, v0, size - доли карты)
// в слой slot (0..3) карты теней тумана 512x512; зовётся после теней группы прожекторов (rp_lights). true - скопировано
bool fog_light_shadow_copy(Diligent::ITexture* smap, unsigned slot, const float rect[3]);

// net537 (dg_plan 3.12): небо - физическая атмосфера (Hillaire 2020). Таблица вида неба 192x108 RGBA16F
// (rgb - свет неба на единицу освещённости солнца, a - пропускание до края); u - азимут от солнца 0..pi,
// v - широта: c = 2v - 1, широта = sign(c) c² pi/2. Небо (sky2.ps) смешивает её с кубами погоды
struct SkyInputs
{
    float sun_dir[3]{0.f, 1.f, 0.f}; // НА солнце, мир
    float camera_height_km{0.05f};
    float mie_scale{1.f}; // дымка (туман и влажность погоды)
    float rayleigh_scale{1.f};
    float ground_albedo{0.3f};
    float mie_g{0.85f}; // net543: dg_sky_glow
    // net542: тон ЗП - кубы неба погоды (A, B, доля B), цвет неба погоды, яркость атмосферы (как dg_sky_p.x)
    Diligent::ITexture* cube0{};
    Diligent::ITexture* cube1{};
    float cube_weight{};
    float sky_color[3]{1.f, 1.f, 1.f};
    float brightness{1.f};
    // net546: кубы окружения погоды (env_s0/1, #small) и доля атмосферы в кубе окружения (dg_sky_mix с ночью), тон ЗП
    Diligent::ITexture* env0{};
    Diligent::ITexture* env1{};
    float env_mix{};
    float tone{1.f};
};
Diligent::ITexture* sky(const SkyInputs& in);
// net549 (3.12): объёмные облака - луч через слой; RGBA16F в разрешении вывода: rgb - свет (единицы таблицы вида),
// a - пропускание. Зовётся после sky() того же кадра; nullptr - нет (шум не запечён, выкл.)
struct CloudsInputs
{
    bool async{}; // net1116: основные проходы облаков - на очереди compute (ожидание - clouds_wait)
    unsigned width{}, height{}; // разрешение вывода (доля экрана)
    float inv_view[16]{}; // вид -> мир (Fmatrix)
    float proj[4]{}; // _11, _22, _31, _32
    float camera_height_km{0.05f};
    float bottom_km{1.5f}, thick_km{2.5f};
    float cover{0.5f}, type{0.5f};
    float density{30.f}; // 1/км при плотности 1
    unsigned steps{48};
    float ambient{1.f};
    float offset_km[2]{}; // сдвиг ветром
    float haze_km{40.f};
    float sun{1.f}; // net550: сила солнца в облаках
    float shape_km{8.f}, detail_km{1.f}, erosion{0.5f}; // net561: тайл формы и детали (км), эрозия краёв
    float sharp{3.f}; // net562: резкость края облака (множитель плотности над порогом)
    float vary{0.8f}; // net563: разброс высоты облаков по месту
    float temporal{0.9f}; // net566: вес истории накопления по кадрам (0 - без накопления)
    float shafts{1.f}; // net581: сумеречные лучи в небе (тени облаков в воздухе), сила
    float sky_cache{1.f}; // net587: кеш неба по направлениям - сила (0 - выкл)
    bool cache_reset{}; // net587: сброс кеша (перемотка времени мира)
    bool checker{true}; // net578: шахматка 2x2 - луч в 1/4 пикселей за кадр (нужно накопление)
    // net569: средний ярус - покрытие (0 - нет), низ и толщина (км), тип (0 пелена, 1 барашки), плотность (1/км),
    // масштаб ячеек (км), сдвиг ветром (км, по модулю 48)
    float alto{}, alto_km{4.5f}, alto_thick_km{0.6f}, alto_type{0.6f}, alto_density{12.f}, alto_scale_km{2.f};
    float alto_offset_km[2]{};
    // net565: перистые - покрытие (0 - нет), высота (км), оптическая толща, масштаб (км), сдвиг ветром высоты (км, в
    // осях полос: вдоль, поперёк; по модулю 12 x масштаб, 4 x масштаб), направление полос (мир xz)
    float cirrus{}, cirrus_km{9.f}, cirrus_depth{0.4f}, cirrus_scale_km{6.f};
    float cirrus_offset_km[2]{};
    // net570: верхний ярус - пелена (перисто-слоистые), рябь (перисто-кучевые), сила гало
    float cirrus_veil{}, cirrocumulus{}, halo{1.f};
    // net571: гроза (башни до storm_top_km над землёй, наковальня), слоисто-дождевые, полосы дождя под облаками
    float storm{}, storm_top_km{9.f}, nimbo{}, rain_shafts{};
    // net575: вспышка молнии в облаке - положение (xz от камеры, высота над землёй; км), сила (0 - нет), радиус
    // свечения (км)
    float flash_km[3]{};
    float flash{}, flash_radius_km{1.5f};
    float cirrus_dir[2]{1.f, 0.f};
    // net558: тень облаков на земле - сила (0 - нет), центр области (мир xz, км), размер (км), на свет сцены
    float shadow{};
    float shadow_center_km[2]{};
    float shadow_size_km{16.f};
    float light_dir[3]{0.f, 1.f, 0.f};
    float env{1.f}; // net560: облака в кубе окружения (окружающий свет, отражения); 0 - нет
    // mm15: «потолок темноты» света в облаке - доля изотропно освещённого облака и неба, ниже которой точка не
    // темнеет (0 - как было); доля уровня погоды (кубов ЗП) в свете низа облаков при сплошной облачности (0 - как
    // было); свет дня - во сколько раз свет облаков ярче воздуха под ними (dg_daylight.h; 1 - как было)
    float dark_floor{0.15f}, weather_tone{1.f}, gain{1.f};
    unsigned frame{};
};
Diligent::ITexture* clouds(const CloudsInputs& in);
// net585: пропускание облаков к свету в точке мира (м) по карте тени облаков (копия на ЦП, задержка ~0,3 с);
// -1 - неизвестно (нет карты, вне её). Молнии ЗП - только под облаками
float cloud_shadow_at(float x, float z);
[[nodiscard]] bool async_ready(); // net1116: есть вторая очередь (compute)
void clouds_wait(); // net1116: графика ждёт результат облаков с очереди compute (если он был запущен там); безвредно, если нет
Diligent::ITexture* clouds_shadow(); // net558: карта тени облаков 256x256 R16F (после clouds этого кадра); nullptr - нет
// net557: звёзды (dg_stars.bin) - текстура звёзд и ячеек для sky2.ps; false - нет каталога/устройства
// line_row/lines - линии созвездий в текстуре звёзд: первая строка, число отрезков (по 2 текселя: a.xyz, b.xyz)
bool stars(Diligent::ITexture*& stars_tex, Diligent::ITexture*& cells_tex, unsigned* line_row = nullptr, unsigned* lines = nullptr);
Diligent::ITexture* sky_env(); // net546: куб окружения из атмосферы (после sky()); nullptr - нет кубов погоды/выкл
Diligent::ITexture* sky_tone(); // net542: 32x2 RGBA16F - по высоте: строка 0 - отношение куб / атмосфера, 1 - средняя атмосфера (net543)

// net503 (B5 G4.1, render_plan.md): трава на GPU - первый шаг. Данные уровня на GPU: слоты level.details (16 байт как
// есть, DetailSlot), карта высот земли (R32F, 4x4 текселя на слот 2x2 м - высота статики под кустом, как луч
// cache_Decompress; нет земли - ниже -9000), матрица дизеринга, виды (масштаб, качание). Вычислительный шейдер
// раскладывает кусты слотов в квадрате кэша вокруг камеры по тем же правилам, что cache_Decompress (палитра,
// дизеринг, джиттер, масштаб; случайности - хэш, не CRandom) и пока только считает их по видам - сверка с кэшем ЦП.
// Рисование (буферы экземпляров, косвенные вызовы) - следующий шаг
struct GrassGpuInit
{
    const void* slots{}; // DetailSlot[sx * sz]
    unsigned sx{}, sz{};
    int offs_x{}, offs_z{}; // dtH.x_offs/z_offs: слот мира sx_w - индекс sx_w + offs
    const float* height{}; // (sx * 4) x (sz * 4)
    const int* dither{}; // 16 x 16 ([col][row], как bwdithermap)
    unsigned objects{}; // видов (до 64)
    const float* min_scale{}; // по видам
    const float* max_scale{};
    const unsigned char* no_wave{};
    // net508: рисование - радиус модели (bv_sphere.R), копия 0 модели в VB деталей: индексов, первый индекс, вершина
    const float* radius{};
    const unsigned* index_count{};
    const unsigned* first_index{};
    const unsigned* first_vertex{};
};
bool grass_gpu_init(const GrassGpuInit& in);
void grass_gpu_release();
struct GrassGpuFrame
{
    float cam_x{}, cam_z{};
    int half_slots{}; // dm_current_size: квадрат (2 * half + 1)^2 слотов вокруг слота камеры
    float density{0.1f}; // ps_r__Detail_density (шаг сетки кустов, м)
    float height_scale{1.f}; // ps_current_detail_height
    bool report{}; // этим кадром - запуск подсчёта и строка в лог (готовый прошлый результат)
    // net508 (G4.2): отсев при рисовании - как UpdateVisibleM
    float cam_y{};
    float fade{100.f}; // край радиуса, м (dm_fade)
    float lod_dist{}; // r__detail_lod_dist (0 - без прореживания)
    float lod_min{0.1f};
    float lod_widen{2.f};
    float ssa_discard{};
    float ssa_cheap{};
    unsigned planes{}; // плоскостей пирамиды вида (до 6)
    float plane[6][4]{}; // xyz - нормаль, w - d (CFrustum: снаружи, если n·c + d > r)
    bool edge_dither{true}; // net511: край радиуса - дизерингом (false - сжатие, как ЦП)
    float edge_start{0.6f}; // доля радиуса, с которой кусты начинают уходить
    float shadow_keep{}; // net512: ближе (м) - без отсечения пирамидой вида (тень травы от солнца)
    // net909 (FP1, far_plan.md): дальние кусты за радиусом травы
    float far_radius{}; // м; не больше fade - выкл
    float far_count{}; // кустов на слот 2x2 м у края радиуса (дальше - как (R / d)^2)
    float far_width{2.5f}, far_height{1.f};
};
// net508: экземпляры травы этого кадра (счёт, области, запись) - до записи травы в G-буфер, основной поток
bool grass_gpu_generate(const GrassGpuFrame& in);
// для рисования (D3D11 напрямую): аргументы DrawIndexedInstancedIndirect - по области (вид * 3 + качание) 20 байт;
// экземпляры (4 x float4) и начала областей - чтение вершинным шейдером (t8, t9). false - этого кадра нет
struct GrassGpuDraw
{
    Diligent::IBuffer* args{}; // net845
    Diligent::IBufferView* inst{}; // net847: rhi::BufferSRV
    Diligent::IBufferView* base{};
};
bool grass_gpu_draw_info(GrassGpuDraw& out);
// true - запущено; итог прошлого запуска - в лог (`~ dg: grass gpu: ...`)
bool grass_gpu_count(const GrassGpuFrame& in);

// net891 (GD3 шаг 1): отбор статики на GPU (dg_passes.cpp). Экземпляр - 48 байт, как Gd3Inst шейдера
struct Gd3Instance
{
    float sphere[4];
    unsigned bucket[2]; // HQ, LQ; ~0u - нет
    unsigned mat[2];
    unsigned sw_base, sw_count; // net901: строки таблицы LOD {индексов, первый индекс}; normal - одна строка
    int base_vertex;
    unsigned pad;
};
struct Gd3Frame
{
    float planes[6][4]; // внутрь: dot(n, p) + d >= -r
    float eye[3];
    float dtex_range;
    float glod_start, glod_end; // net901: LOD progressive - как calcLOD
    // net904 (Hi-Z): вид (мир -> вид, строки: x = dot(view[0], (p, 1))), проекция (_11, _22, _31, _32), ближняя граница;
    // проход 1 - матрицы прошлого кадра (пирамида прошлого кадра), проход 2 - этого
    float view[3][4];
    float proj[4];
    float znear;
    bool hiz; // проход 1: отсев по пирамиде прошлого кадра
    bool debug; // net905: раз в ~2 с - снимок пирамиды и счётчиков в лог (ждёт GPU)
    // net949 (FP5.2): LOD статики - ошибка окна (м) x lod_scale / расстояние < lod_px (пикселей); lod_px 0 - выкл
    float lod_scale{}, lod_px{};
    float vg_px{}; // net1087 (VG3): порог ошибки кластера запечённой статики, пикселей
};
// bucket_base[b] - первый слот аргументов корзины b; draws - всего слотов (сумма ёмкостей); sw - строки LOD по 4 u32:
// {индексов, первый индекс, корзины окна HQ | LQ << 16 (~0u - корзины экземпляра), ошибка окна (float; < 0 - progressive)}
bool gd3_upload(const Gd3Instance* inst, unsigned n, const unsigned* sw, unsigned sw_rows, const unsigned* bucket_base,
    unsigned buckets, unsigned draws, const float* dag = nullptr, unsigned dag_count = 0);
// net1087 (VG3): dag - по 12 float на кластер (3 float4): {lod_sphere}, {parent_sphere.xyz, error}, {parent_sphere.w, parent_error, 0, 0};
// Gd3Instance::pad = индекс + 1 (0 - не кластер)
bool gd3_cull(const Gd3Frame& f); // немедленный контекст, до рисования корзин
bool gd3_buffers(Diligent::IBuffer*& args, Diligent::IBuffer*& counts);
// net904: проход 2 Hi-Z - после рисования G-буфера: пирамида дальней z из буфера глубины (proj33/43 - линеаризация),
// кандидаты прохода 1 - против неё; прошедшие - область 1 аргументов (рисовать сразу). Немедленный контекст
bool gd3_hiz_phase2(const Gd3Frame& f, Diligent::ITexture* depth, float proj33, float proj43);
bool gd3_hiz_ready(); // пирамида прошлого кадра есть
void gd3_invalidate_hiz(); // скачок камеры - пирамида прошлого кадра не годится
void gd3_layout(unsigned& draws, unsigned& buckets); // слотов и корзин на область
void gd3_release();

// net1095 (VG5, gpu_driven_plan.md): потоковая подгрузка страниц запечённой статики. loc - по кластеру uint4 {первый индекс
// в пуле индексов, первая вершина в пуле вершин группы, флаги (бит 0 - страница кластера в памяти, бит 1 - страница его
// детей в памяти) | страница << 2, группа детей (~0u - лист)}; отбор GD3/GD4 читает loc и пишет в req биты запросов групп и
// использованных страниц (слов групп = ceil(groups / 32), далее ceil(pages / 32) слов страниц). Раз в кадр (gd3_cull) req
// копируется в кольцо чтения и обнуляется; vg_stream_poll отдаёт готовое с задержкой в несколько кадров.
constexpr unsigned kVgNoGroup = 0xFFFFFFFFu;
bool vg_stream_init(unsigned clusters, unsigned groups, unsigned pages, const unsigned* loc);
void vg_stream_release();
bool vg_loc_update(unsigned first_cluster, unsigned count, const unsigned* loc4); // немедленный контекст
// words: group_words + page_words слов; false - готового нет. Вызывать раз в кадр до gd3_cull
bool vg_stream_poll(const unsigned*& words, unsigned& group_words, unsigned& page_words);
// запись участка буфера движка (пул вершин / индексов страниц) немедленным контекстом
bool vg_pool_update(Diligent::IBuffer* buffer, unsigned offset, unsigned size, const void* data);

// net896 (GD4 шаг 1): тени солнца - отбор статики на GPU по каскадам (dg_passes.cpp). Экземпляр - 48 байт
constexpr unsigned kGd4Cascades = 4;
// net908: область тени источника (прожектор, грань точечного) - после каскадов; отбор и рисование - на немедленном
// контексте подряд для каждого источника (одна область на все: порядок GPU тот же, что у записи)
constexpr unsigned kGd4Light = kGd4Cascades;
constexpr unsigned kGd4Regions = kGd4Cascades + 1;
struct Gd4Instance
{
    float sphere[4];
    unsigned bucket[2]; // вариант 0 - быстрый путь/полная, 1 - прокси level.b3; ~0u - нет
    unsigned sw_base[2], sw_count[2]; // net901: строки таблицы LOD варианта (progressive - уровни SWI)
    int base_vertex[2];
    unsigned dag;      // net1088 (VG4): индекс кластера DAG + 1 (0 - обычный экземпляр)
    unsigned pad[3];
};
struct Gd4Frame
{
    float planes[kGd4Cascades][8][4]; // внутрь: dot(n, p) + d >= -r
    unsigned plane_count[kGd4Cascades];
    bool proxy[kGd4Cascades];
    bool active[kGd4Cascades];
    float cam[3];
    float ssa_discard; // 0 - без отсева по размеру
    float glod_start, glod_end; // net901
    float lod_scale{}, lod_px{}; // net951 (FP5.3): LOD статики в тени - как Gd3Frame (lod_px 0 - выкл)
    float vg_px{}; // net1088 (VG4): порог ошибки кластера запечённой статики, пикселей (по камере)
};
// net951: строки LOD - по 8 u32 {индексов, первый индекс, корзина (~0u - варианта), база вершин, ошибка (float;
// < 0 - progressive), 0, 0, 0}
// draws - слотов на каскад (сумма ёмкостей корзин); области каскадов идут подряд
bool gd4_upload(const Gd4Instance* inst, unsigned n, const unsigned* sw, unsigned sw_rows, const unsigned* bucket_base,
    unsigned buckets, unsigned draws, const float* dag = nullptr, unsigned dag_count = 0);
// области [first, first + count): каскады - (0, 4), тень источника - (kGd4Light, 1), её пирамида - planes[0]
bool gd4_cull(const Gd4Frame& f, unsigned first = 0, unsigned count = kGd4Cascades); // немедленный контекст
bool gd4_buffers(Diligent::IBuffer*& args, Diligent::IBuffer*& counts, unsigned& draws, unsigned& buckets);
void gd4_release();

// net899 (GD5 шаг 1): деревья - отбор на GPU для G-буфера (вид 0) и каскадов солнца (виды 1..4). Экземпляр - 48 байт
// (Gd5Inst шейдера); данные дерева для вершинного шейдера - g_tree (6 float4 на дерево, общая сигнатура bindless),
// номер дерева - StartInstanceLocation вызова. LOD progressive-дерева - выбор строки таблицы g_sw на GPU
constexpr unsigned kGd5Views = 1 + kGd4Cascades + 1; // net908: + вид 5 - тень источника
constexpr unsigned kGd5Light = 1 + kGd4Light;
constexpr unsigned kGd5HizRegion = kGd5Views; // net906/908: область прохода 2 Hi-Z (6)
struct Gd5Instance
{
    float sphere[4];
    unsigned bucket[3]; // G-буфер HQ, LQ, тень; ~0u - нет
    unsigned sw_base, sw_count;
    int base_vertex;
    unsigned pad[2];
};
struct Gd5Frame
{
    float planes[kGd5Views][8][4]; // внутрь: dot(n, p) + d >= -r
    unsigned plane_count[kGd5Views];
    bool active[kGd5Views];
    float cam[3];
    float ssa_discard[2]; // вид 0, тени; 0 - без отсева
    float glod_start, glod_end; // r_ssaGLOD_*: LOD = sqrt(saturate((ssa - end) / (start - end)))
    float dtex_range; // HQ ближе
    // net906 (Hi-Z деревьев, вид 0): вид и проекция - как Gd3Frame (проход 1 - прошлого кадра, проход 2 - этого)
    float view[3][4];
    float proj[4];
    float znear;
    bool hiz;
    // net942 (FP4.2): импосторы - группа FLOD (pad[0] экземпляра = группа + 1) с SSA ниже порога: сетки вида 0 не
    // рисуются, главный кусок кладёт группу в список импосторов
    float fp4_ssa{};
    float fp4_band{1.f}; // net946: импостор - с SSA ниже порог x полоса (переход дизерингом)
    bool fp4{};
};
// net942 (FP4.2): группа импостора - 80 байт, как Fp4Grp шейдера
struct Fp4Group
{
    float sphere[4]; // сфера группы FLOD (мир)
    float m0[4]; // поворот: образец -> группа (строки), m0.w - порода (uint), m1.w - lod_factor, m2.w - главный экземпляр (uint)
    float m1[4];
    float m2[4];
    float extra[4]; // x - радиус запекания породы
};
// после gd5_upload; n = 0 - заглушки (импосторов нет)
// net958 (FP6.3): группы [far_first, far_first + far_n) - дальний лес на кольце горизонта: их список - область 5,
// постоянная (без отбора), аргументы - со смещения 100
bool fp4_upload(const Fp4Group* groups, unsigned n, unsigned far_first = 0, unsigned far_n = 0);
// аргументы косвенного вызова (20 байт на область), список групп (t8), таблица групп (t9)
// net944: per_region - групп на область списка (область r: аргументы с r * 20, список с r * per_region)
bool fp4_draw_info(Diligent::IBuffer*& args, Diligent::IBufferView*& list, Diligent::IBufferView*& groups,
    unsigned& per_region, unsigned* far_n = nullptr);
// sw - пары {число индексов, первый индекс} уровней LOD; tree - 24 float на дерево (как g_tree)
bool gd5_upload(const Gd5Instance* inst, const float* tree, unsigned n, const unsigned* sw, unsigned sw_count,
    const unsigned* bucket_base, unsigned buckets, unsigned draws);
// виды [first, first + count): G-буфер - (0, 1), каскады - (1, 4); немедленный контекст
bool gd5_cull(const Gd5Frame& f, unsigned first, unsigned count);
// net906: проход 2 Hi-Z деревьев - после gd3_hiz_phase2 (пирамида этого кадра); открывшиеся - область kGd5HizRegion
bool gd5_hiz_phase2(const Gd5Frame& f);
bool gd5_buffers(Diligent::IBuffer*& args, Diligent::IBuffer*& counts, unsigned& draws, unsigned& buckets);
void gd5_release();
} // namespace xray::render::dg
