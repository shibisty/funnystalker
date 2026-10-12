#pragma once
// net201 (S4): микшер бэкенда miniaudio. Без движка и без miniaudio.h в
// заголовке - проверяется в xrTests (test_sound_mixer.cpp) без устройства.
//
// Устройство - ma_device (стерео, float, частота устройства). Графа узлов
// miniaudio нет: голоса смешивает свой цикл в колбэке устройства.
// Голос - кольцо PCM, которое пополняет главный поток (как очередь буферов
// OpenAL), ресэмплер (частота файла и pitch) и панорама / затухание как у
// OpenAL Soft (SoundRender_Pan.h), чтобы громкости при смене бэкенда совпали.
//
// Потоки: всё, кроме колбэка, - главный поток. Голос защищён спин-блокировкой:
// колбэк держит её, пока смешивает голос; главный берёт её на старт, стоп и
// смену параметров. Кольцо - один писатель (главный), один читатель (колбэк).
#include <atomic> // net758
#include <cstdint>
#include <string> // net626
#include <vector>

#include "SoundRender_Reverb.h" // net204
#include "SoundRender_Echo.h"   // net210

namespace sound_mixer
{
struct Mixer;

// net207: шины реверба - своя среда у источников в другом помещении. 0 -
// среда слушателя, 1..3 - среды источников (назначает ядро).
inline constexpr unsigned reverb_buses = 4;

// Позиции в осях OpenAL (правая тройка, z уже отражён, как у TargetA).
struct VoiceParams
{
    float position[3]{};
    bool relative{};        // 2D: позиция относительно слушателя
    float min_distance{ 1.f };
    float max_distance{ 100.f };
    float rolloff{ 1.f };
    float gain{ 1.f };      // уже с потолком
    float pitch{ 1.f };
    float send{ 1.f };      // net204: посыл в реверб среды (0 - музыка)
    unsigned bus{ 0 };      // net207: шина реверба (0 - среда слушателя)
    // net209: окклюзия (0 - прямой путь открыт, 1 - за стеной): прямой звук
    // идёт через ФНЧ 12 дБ/окт, срез от 20 кГц до occlusion_cutoff_hz.
    // Посыл в реверб не фильтруется - хвост помещения источника доходит
    // через проёмы.
    float occlusion{ 0.f };
    // net209: громкий звук (выстрел, взрыв, попадание) - эхо снаружи в
    // полную силу; тихий - посыл снаружи на quiet_outdoor_send.
    bool loud{};
    // net211: удар (попадание пули, рикошет) - не громкий, но и не тихий:
    // снаружи посыл в реверб без -20 дБ, эха нет.
    bool impact{};
};

// net209: срез ФНЧ прямого звука при полной окклюзии и посыл тихого звука
// в реверб полностью снаружи.
inline constexpr float occlusion_cutoff_hz = 700.f;
inline constexpr float quiet_outdoor_send = 0.1f; // -20 дБ
// net213: тихий звук (шаги, голос, предметы) и в помещении -6 дБ: «шаги по
// решётке оставляют эхо, хотя звук недостаточно громкий» (прогон 26.09).
inline constexpr float quiet_indoor_send = 0.5f;
// net210: громкий звук - посыл в реверб +6 дБ (запись 25.09: раскат
// выстрела на ~10 дБ громче, чем у пресета open_space). net211: и в
// помещении («не хватает громкости» при стрельбе внутри). net212: в
// помещении +10 дБ - «внутри должно быть громче, чем в поле» (прогон
// 26.09): отражения стен приходят в первые мс и складываются с выстрелом.
inline constexpr float loud_send_outdoor = 2.f;   // +6 дБ
inline constexpr float loud_send_indoor = 3.162f; // +10 дБ

// net211: оглушение. Доза - сумма громких звуков у слушателя (квадрат
// громкости на слушателе; в помещении x2.5 - отражения бьют по ушам), с
// забыванием за dose_tau. От dose_start до dose_full - от чистого слуха до
// «заложенных ушей»: общий ФНЧ до deaf_cutoff_hz, -12 дБ, и писк
// tinnitus_hz, который держится дольше (спад ~6 с).
inline constexpr float dose_tau = 2.5f;
// net213: пороги ниже (прогон 26.09: писк наступал долго, в логе очередь в
// помещении давала дозу 13-15 и оглушение 0.2), глушение сильнее и заметно
// уже с малой дозы (корень): при полном - ФНЧ до 500 Гц и -16 дБ, как
// SndShockEffector ЗП у близкого взрыва (громкость x SND_MIN_VOLUME_FACTOR).
inline constexpr float dose_start = 2.f;
inline constexpr float dose_full = 10.f;
inline constexpr float deaf_cutoff_hz = 500.f;
inline constexpr float deaf_gain_drop = 0.85f;
inline constexpr float tinnitus_hz = 3700.f;
// net214: писк на 17% тише и короче (спад ~3 с, было ~6 с) - «держится
// долговато, можно тише на 15-20%» (прогон 26.09).
inline constexpr float tinnitus_level = 0.066f; // -23.6 дБ к полной шкале
inline constexpr float tinnitus_release = 3.f;  // с
// net214: доза снаружи x0.35, в помещении x2.5: «оглушило у стены здания
// на улице» (прогон 26.09: на улице очередь давала дозу 5-6, оглушение
// 0.4-0.7). Отражения помещения бьют по ушам, открытое место - нет.
inline constexpr float dose_outdoor = 0.35f;
inline constexpr float dose_indoor = 2.5f;

// net209: частота среза ФНЧ окклюзии (лог-интерполяция 20 кГц -> срез).
[[nodiscard]] float occlusion_cutoff(float occlusion);

struct ListenerParams
{
    float position[3]{};
    float forward[3]{ 0.f, 0.f, -1.f };
    float up[3]{ 0.f, 1.f, 0.f };
};

struct Info
{
    unsigned sample_rate{};
    unsigned channels{};        // net219: каналы выхода микшера (2, 4, 6, 8)
    unsigned device_channels{}; // net219: родные каналы устройства
    unsigned voices{};
    char device[256]{};
    char backend[32]{};
    bool device_matched{}; // нашлось устройство с именем, которое просили
};

struct Stats
{
    std::uint64_t callbacks{};
    std::uint64_t frames{};
    std::uint64_t underrun_frames{}; // голос хотел данных, а кольцо пусто
    std::uint64_t busy_us{};         // время в колбэке, сумма
    std::uint64_t busy_us_max{};
    unsigned playing_max{};
    unsigned buses_max{}; // net207: шин реверба со средой одновременно
    float deaf_max{};     // net211: оглушение 0..1
    float dose_max{};
};

// voices - число голосов. device_name - имя устройства (UTF-8) или nullptr -
// устройство по умолчанию. with_device = false - без устройства: микшер
// считают mixer_render (тесты), sample_rate тогда обязателен.
// net219: channels - каналы выхода: 0 - как у устройства (без устройства -
// стерео), 2/4/6/8 - явно; прочее - стерео.
// net626: имена устройств вывода (для snd_device; было - перечисление OpenAL). false - нет звуковой системы.
bool list_devices(std::vector<std::string>& names);
[[nodiscard]] Mixer* open(unsigned voices, const char* device_name, bool with_device, unsigned sample_rate,
    Info& info, const char*& error, unsigned channels = 0);
void close(Mixer* mixer);

// Без устройства: смешать frames кадров в out (Info::channels каналов на кадр).
void render(Mixer* mixer, float* out, std::uint32_t frames);

void set_listener(Mixer* mixer, const ListenerParams& listener);
// net204 (S5): реверб среды слушателя (gain 0 - нет). Посыл голоса затухает
// с расстоянием медленнее прямого сигнала - как у OpenAL Soft (EFX, room
// rolloff 0: «начальное затухание посыла» по времени затухания среды).
void set_reverb(Mixer* mixer, const sound_reverb::Params& params);
// net207: среда шины bus (0..reverb_buses-1); gain 0 - шина молчит.
void set_reverb(Mixer* mixer, unsigned bus, const sound_reverb::Params& params);
void set_master(Mixer* mixer, float gain);
// net210: стены вокруг слушателя для эха громких звуков (amount 0 - эха нет).
void set_echo(Mixer* mixer, const sound_echo::Field& field);
// net211: множитель дозы оглушения (snd_deafness: 0 - выкл, 1 - как задумано).
void set_deafness(Mixer* mixer, float scale);
// net367: поглощение воздухом - множитель расстояния (0 - выкл, 1 - 20 °C и
// влажность 50 %; ядро берёт его из snd_air_absorption и условий среды).
void set_air(Mixer* mixer, float scale);
// net221: текущее оглушение слушателя 0..1 (для скриптов).
[[nodiscard]] float deafness(Mixer* mixer);
// Снять и обнулить счётчики.
void take_stats(Mixer* mixer, Stats& stats);

// Голос v: начать звук (каналы 1, 2, 4, 6, 8 в порядке OpenAL, float32 или
// s16), кольцо на ring_frames кадров. Играть начнёт после voice_play.
bool voice_start(Mixer* mixer, unsigned v, unsigned channels, unsigned sample_rate, bool float32,
    std::uint32_t ring_frames);
void voice_play(Mixer* mixer, unsigned v);
void voice_stop(Mixer* mixer, unsigned v);
// Сколько кадров войдёт в кольцо; записать кадры (формат voice_start).
[[nodiscard]] std::uint32_t voice_writable(Mixer* mixer, unsigned v);
std::uint32_t voice_write(Mixer* mixer, unsigned v, const void* frames, std::uint32_t count);
void voice_set(Mixer* mixer, unsigned v, const VoiceParams& params);
// Сколько кадров источника голос уже сыграл с voice_start (для тестов).
[[nodiscard]] std::uint64_t voice_consumed(Mixer* mixer, unsigned v);

// net758: вызывается один раз в каждом потоке вывода (обратный вызов miniaudio) - движок записывает поток в реестр.
// Микшер сам движок не знает (собирается и в тестах без xrCore).
extern std::atomic<void (*)()> on_audio_thread;
} // namespace sound_mixer
