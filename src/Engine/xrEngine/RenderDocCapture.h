#pragma once
// net332 (B1, doc/roadmap.md 13d): RenderDoc внутри движка - in-application API.
//
// Захват не знает ни конвейера, ни устройства: RenderDoc снимает кадр от Present до
// Present, указатель устройства - «любой». Поэтому модуль живёт в xrEngine и один на
// все рендеры (R1-R4, GL, потом DG); смена рендера на лету его не трогает.
//
// Подключение:
//   * net750: только Debug и Mixed (XR_DIAG); в Release и Master Gold - пустые функции.
//   * игра запущена из RenderDoc (renderdoc.dll уже в процессе) - берётся он;
//   * ключ -renderdoc - движок сам грузит renderdoc.dll (PATH, рядом с exe,
//     C:\Program Files\RenderDoc) или librenderdoc.so; без ключа не грузит ничего;
//   * -renderdoc_debug - плюс проверка API (debug layer), стеки вызовов и проверка
//     выхода за буферы: медленно, только для поиска ошибок.
// Грузить надо до создания любого устройства и контекста GL - Initialize() зовётся в
// x_ray.cpp сразу после Core.Initialize, до списка рендеров: проверка железа
// (xrRender_test_hw) создаёт устройство D3D11, и CHW запоминает адрес D3D11CreateDevice
// в static; с поздней загрузкой RenderDoc подключается, но API не видит (net332b).
//
// Консоль: rdoc_capture [n], rdoc_capture_on_switch 0/1, rdoc_ui, rdoc_status.
// Клавиша PrtScr - захват кадра средствами RenderDoc. Файлы - $app_data_root$/captures/,
// имя <повод>_<дата-время>_frameN.rdc; каждый новый файл - строкой "~ rdoc:" в лог.
//
// Маркеры проходов сюда не входят: они уже есть (PIX_EVENT - ID3DUserDefinedAnnotation /
// отладочные группы GL), а маркер на фазу кадра даст контракт фаз B2 (13e).

namespace rdoc
{
void Initialize();
bool Available();

// Захват следующих frames кадров (1..60)
void Capture(u32 frames);

// Смена рендера на лету (CEngineAPI): при rdoc_capture_on_switch 1 своп ждёт один кадр,
// чтобы снять кадр прежнего рендера, а через несколько кадров после свопа снимается кадр
// нового. HoldRendererSwitch() == true - своп в этом кадре не применять.
bool HoldRendererSwitch();
void OnRendererSwitched(pcstr mode);

// Начало кадра (CRenderDevice::ProcessFrame): отложенный захват, новые файлы - в лог
void OnFrame();

void LaunchUI(); // открыть RenderDoc с последним захватом (или просто подключиться)
void Status();

extern int capture_on_switch; // rdoc_capture_on_switch
} // namespace rdoc
