# Diligent: какие компоненты есть и что из них брать (обзор 05.10)

Сейчас у нас — только **DiligentCore 2.5.6** (`Externals/DiligentCore`, Apache-2.0, `XRAY.md`): бэкенд D3D11,
`ShaderTools`, из `GraphicsTools` и `Archiver` — только заголовки. Все проходы DG (`src/Layers/xrRenderPC_DG/
dg_passes.cpp`) написаны у нас поверх текстур D3D11, обёрнутых в Diligent.

Diligent Engine — это четыре репозитория: **DiligentCore** (API, бэкенды, инструменты GPU), **DiligentTools**
(загрузчики, ImGui, приложение), **DiligentFX** (готовые эффекты), **DiligentSamples** (примеры и уроки).
Списки ниже — по документации Diligent; перед подключением сверить с исходником нужной версии и LICENSE
(у Diligent Engine — Apache-2.0).

## 1. DiligentCore: что уже есть, но не используется

| Компонент | Что даёт нам |
|---|---|
| **ShaderSourceFactory** (`ShaderSourceFactoryUtils.h`) | HLSL из файлов с `#include` вместо строк в C++: конец ошибки MSVC C2026 (строка > 16 КБ — уже режем облака на 5 кусков), правка шейдеров без пересборки DLL. **Первый кандидат.** |
| **RenderStateCache / BytecodeCache** | кэш скомпилированных шейдеров и PSO на диске: старт DG без перекомпиляции десятков compute-шейдеров каждый запуск; горячая перезагрузка шейдеров. |
| **Archiver** (сейчас только заголовки) | упаковка PSO заранее (как «предкомпилированные шейдеры» в релизе). |
| **DurationQueryHelper / ScopedQueryHelper** | точное время GPU по проходам (сейчас `frame_census` — время ЦП вокруг вызова). |
| **ScopedDebugGroup** | метки проходов в RenderDoc/PIX (облака, туман, эпиполярный и т. д.). |
| **DynamicTextureAtlas, BufferSuballocator, StreamingBuffer, VertexPool** | для GPU-травы (G4), частиц и будущей отрисовки большого числа объектов без перезаливки буферов. |
| **TextureUploader** | фоновая загрузка текстур (стриминг) — под ассеты высокого разрешения (assets_plan). |

Реализации из `GraphicsTools` (не только заголовки) — взять при первой нужде: это код того же тега, правок нет.

## 2. DiligentFX — готовые эффекты

| Компонент | Что это | У нас сейчас | Как использовать |
|---|---|---|---|
| **EpipolarLightScattering** | лучи солнца вдоль эпиполярных линий, 1D min/max-деревья теней, уточнение точек на разрывах глубины, своя атмосфера | net583 — свой проход без деревьев и уточнения | **взять деревья и уточнение** в наш проход; атмосферу и плотность — наши (Hillaire, туман DG) |
| **ScreenSpaceReflection** (по AMD SSSR, стохастические) | шероховатые отражения, иерархическая глубина, денойзер | `pass_ssr` — свой (net-серия SSR) | сравнить качество/цену; при выигрыше — заменить ядро, оставив наш G-буфер |
| **ScreenSpaceAmbientOcclusion** | AO с временной фильтрацией | GTAO (XeGTAO, net448) | не нужно; посмотреть только денойзер |
| **TemporalAntiAliasing** | TAA с клэмпом и сдвигом | свой TAA (net467) + DLSS | сверить с нашим при проблемах мерцания |
| **Bloom** | физический bloom (каскад уменьшений) | bloom ЗП | заменить: дешевле и без «ореола-квадрата» |
| **DepthOfField** | боке, круг рассеяния по глубине | DOF ЗП | для прицеливания/кат-сцен — позже |
| **ToneMapping** (функции) | ACES, Uncharted 2 и др. | своя кривая (net472) | справочно |
| **ShadowMapManager** | каскады, PCF/VSM/EVSM, фильтрация | каскады X-Ray | идеи фильтрации (EVSM — мягкие тени и лучи без зубцов) |
| **PBR_Renderer / GLTF** | PBR с IBL, загрузчик glTF | PBR-lite (3.1) в планах | справочник формул материала; glTF — в SDK для просмотра/импорта ассетов |
| **Hydrogent (USD/Hydra)** | рендер сцен USD | — | не нужно игре; возможно — SDK |

## 3. DiligentSamples — где смотреть работающий код

* **Atmosphere** — эпиполярное рассеяние + атмосфера в одном примере (эталон для net583).
* **Shadows** — каскады и фильтрация ShadowMapManager.
* **Tutorial27_PostProcessing** — SSR, SSAO, TAA, Bloom, DOF из DiligentFX в одной цепочке.
* **Tutorial25/26** — архивация и кэш состояний (RenderStateCache).
* **GLTFViewer** — PBR и IBL.

## 4. Порядок (предложение)

1. **ShaderSourceFactory + RenderStateCache** — шейдеры DG в файлы `gamedata/shaders/dg/compute/*.hlsl` и кэш:
   уходит ограничение строки, шейдеры правятся без сборки, старт быстрее. Основа для остального.
2. **Подключить DiligentFX** (подмодуль `Externals/DiligentFX`, только нужные компоненты в vcxproj, как с Core).
3. **Эпиполярные: деревья min/max и уточнение** из EpipolarLightScattering в наш проход.
4. **DurationQuery + DebugGroup** — честное время GPU по проходам облаков/тумана/лучей.
5. **Bloom** из DiligentFX вместо bloom ЗП.
6. **SSR** — сравнить с нашим, решить.

Связанное: `dg_plan.md` (3.4 туман, 3.12 небо и облака, эпиполярное), `render_plan.md` (B4 фаза 2 и 3).
