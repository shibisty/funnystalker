#pragma once
// net210 (S6): эхо громких звуков снаружи - отражения от стен, склонов и
// домов вокруг слушателя. Без движка и без miniaudio - проверяется в
// xrTests (test_sound_echo.cpp).
//
// Лучи probe дальнего поля (CSoundRender_CoreM::update_echo_field): 16
// направлений по кругу чуть выше горизонта, до 400 м по CFORM уровня.
// Попадание - «стена» W. Громкий голос в точке S даёт от каждой стены
// отражение с задержкой (|SW| + |WL| - |SL|) / c после прямого звука и
// уровнем по полному пути |SW| + |WL|. Отражения идут в 8 линий задержки
// по сторонам света (две соседние стены - одна линия), у линии - ФНЧ
// (далёкое эхо глухое) и панорама по направлению на её стены.
// net211: отражение от стены - не один импульс, а пучок (фасад, окна,
// кромка): разброс у близкой стены мал (хлопок), у далёкой до 50 мс
// (раскат). Без петель: диффузоры с обратной связью (net210) звенели -
// «металличность» (прогон 26.09).
// net212: пучок - «бархатный шум»: 6 импульсов со случайными знаками и
// местами, свой рисунок у каждого выстрела. Одинаковые пучки у всех
// выстрелов очереди складывались в гребёнку - «первый выстрел чистый,
// со второго металл» (прогон 26.09).
//
// Калибровка - запись выстрелов АК у бетонного забора и домов (прогон
// 25.09, ScreenRec 16-08-37): отражение от забора через 60-70 мс на -15 дБ
// к пику выстрела, раскат 0.2-1 с на -25...-29 дБ, хвост на 4-12 кГц на
// 20 дБ темнее, чем на басах.
#include <array>
#include <cstdint>
#include <vector>

namespace sound_echo
{
inline constexpr unsigned directions = 16;
inline constexpr unsigned lines = 8;
inline constexpr float max_range = 400.f;   // м, луч probe
inline constexpr float min_range = 3.f;     // ближе - это укрытие слушателя, им занят реверб
inline constexpr float max_delay = 2.5f;    // с
inline constexpr float speed_of_sound = 343.3f;
// net369: 16 лучей по кругу считают одну стену несколько раз (дом в 4 м
// закрывает полкруга - 8 «стен» с почти одной задержкой). Энергия всех
// отражений - не больше, чем от full_walls стен: при большем числе попаданий
// каждое тише в sqrt(full_walls / попаданий).
inline constexpr unsigned full_walls = 4;

// Стены вокруг слушателя (оси микшера). distance 0 - промах.
struct Field
{
    float origin[3]{};
    float point[directions][3]{};
    float distance[directions]{};
    float amount{}; // 0..1: доля «снаружи» у слушателя
    float gain{ 1.f }; // snd_echo_gain, линейно
};

// Направление луча i (x - вправо, z - вперёд в осях мира движка), чуть
// выше горизонта - ровная земля не отражает.
struct Direction
{
    float x, y, z;
};
[[nodiscard]] std::array<Direction, directions> ray_directions() noexcept;

// Амплитуда отражения по полному пути (м): -9 дБ на 20 м, -12 дБ на декаду
// (на выходе после ФНЧ и диффузоров пик ниже на ~6 дБ - как в записи).
[[nodiscard]] float tap_gain(float path) noexcept;
// Срез ФНЧ линии по пути (м): 6 кГц на 20 м, 1.9 кГц на 200 м.
[[nodiscard]] float line_cutoff(float path) noexcept;

// Состояние голоса в эхе (только поток звука).
struct VoiceState
{
    float gain[directions]{};
    bool ready{};
    std::uint32_t seed{}; // net212: свой рисунок пучков у каждого выстрела
};

class Echo
{
public:
    // net219: channels - каналы выхода (2, 4, 6, 8), панорама линий - по ним.
    void init(unsigned sample_rate, unsigned channels = 2);
    void set(const Field& field);
    [[nodiscard]] bool active() const { return m_amount > 0.f || m_tail > 0; }
    // Громкий голос: моно-сигнал mono[0..n) - кадры at..at+n текущего блока.
    // source - позиция голоса (оси микшера), listener - слушателя, gain -
    // громкость источника на слушателе: net369 - с затуханием прямого звука
    // по расстоянию (раньше без него, и эхо далёкого выстрела было громче
    // самого выстрела), amount - доля «снаружи» у среды источника.
    void add(VoiceState& state, const float* source, const float* listener, float gain, float amount,
        const float* mono, std::uint32_t at, std::uint32_t n);
    // Добавить n кадров эха к out (m_channels каналов); оси слушателя - для панорамы.
    // feed (если есть) - моно-сумма эха для реверба: эхо само будит
    // отражения, и раскат тянется, а не обрывается после последней стены.
    void process(float* out, std::uint32_t n, const float* listener, const float* right, const float* up,
        const float* forward, float* feed = nullptr);
    void reset();

private:
    unsigned m_rate{};
    unsigned m_channels{ 2 }; // net219
    Field m_field{};
    float m_amount{};
    float m_walls_norm{ 1.f }; // net369: sqrt(full_walls / попаданий), не больше 1
    std::uint32_t m_size{};
    std::uint32_t m_pos{};
    std::int64_t m_tail{}; // кадров до тишины после последнего входа
    std::uint32_t m_rng{ 0x9e3779b9u }; // net212

    struct Line
    {
        std::vector<float> buffer;
        float dir[3]{};  // средняя точка её стен (оси микшера)
        bool used{};
        float lp_coeff{ 1.f };
        float lp1{}, lp2{};
        std::array<float, 8> gain{}; // net219: по каналам выхода
    };
    std::array<Line, lines> m_lines;
};
} // namespace sound_echo
