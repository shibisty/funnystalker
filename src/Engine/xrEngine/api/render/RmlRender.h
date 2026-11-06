#pragma once
// net965 (U2, doc/ui_plan.md): отрисовка нового интерфейса (RmlUi, модуль xrUI) рендером.
// xrUI держит свою копию сеток и картинок и вызывает рендер; рендер даёт ручки (u64, 0 - нет).
// Сейчас рисует только DG (Diligent); R4/GL - Available() == false, интерфейс не рисуется.

// Вершина - как Rml::Vertex: позиция (пиксели), цвет RGBA8 с умноженной альфой, текстурная координата.
struct RmlVertex
{
    float x, y;
    u32 color;
    float u, v;
};

class XR_NOVTABLE IRmlRender
{
public:
    virtual ~IRmlRender() = 0;

    virtual bool Available() = 0;

    virtual u64 CreateGeometry(const RmlVertex* vertices, u32 vertex_count, const int* indices, u32 index_count) = 0;
    virtual void ReleaseGeometry(u64 geometry) = 0;

    // Текстура движка по имени (как в шейдерах: "ui\\ui_icon_equipment"); альфа не умножена.
    virtual u64 LoadTexture(pcstr engine_name, int& width, int& height) = 0;
    // Картинка RGBA8 с умноженной альфой (атласы шрифтов, градиенты RmlUi).
    virtual u64 CreateTexture(const u8* rgba, int width, int height) = 0;
    virtual void ReleaseTexture(u64 texture) = 0;

    virtual void BeginFrame(int width, int height) = 0;
    // 4x4 по столбцам (как Rml::Matrix4f) или nullptr - без преобразования.
    virtual void SetTransform(const float* matrix) = 0;
    virtual void SetScissor(bool enable, int x, int y, int width, int height) = 0;
    virtual void Draw(u64 geometry, float translate_x, float translate_y, u64 texture) = 0;
    virtual void EndFrame() = 0;
};

inline IRmlRender::~IRmlRender() = default;
