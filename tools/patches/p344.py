import sys,os
root=sys.argv[1]
def edit(p, old, new):
    p=os.path.join(root,p)
    raw=open(p,'rb').read(); crlf=b'\r\n' in raw
    s=raw.decode('utf-8').replace('\r\n','\n')
    assert s.count(old)==1, (p, old[:60])
    s=s.replace(old,new)
    if crlf: s=s.replace('\n','\r\n')
    open(p,'wb').write(s.encode('utf-8'))
H='src/Layers/xrRender/DetailManager.h'
edit(H,'''    ref_geom hw_Geom;
    size_t hw_BatchSize;
''','''    ref_geom hw_Geom;
    size_t hw_BatchSize; // экземпляров в копиях модели в VB (раскладка буферов)
    // net344: сколько экземпляров реально кладём в один вызов - не больше, чем вмещает массив
    // констант `array` шейдера (старые шейдеры - 61*4); подбирается при первой отрисовке
    size_t hw_BatchLive{};
    u32 m_frame_instances{}; // net344: кустов за кадр (перепись details_inst)
''')
V='src/Layers/xrRender/DetailManager_VS.cpp'
edit(V,'''    // Analyze batch-size
    hw_BatchSize = (u32(HW.Caps.geometry.dwRegisters) - c_hdr) / c_size;
    clamp<size_t>(hw_BatchSize, 0, 64);
    Msg("* [DETAILS] VertexConsts(%u), Batch(%zu)", u32(HW.Caps.geometry.dwRegisters), hw_BatchSize);

    // Pre-process objects
    u32 dwVerts = 0;
    u32 dwIndices = 0;
''','''    // Analyze batch-size
#if defined(USE_DX11)
    // net344: предел 256 регистров - наследие DX9 (61 экземпляр на вызов). Буфер констант DX11
    // вмещает 4096 float4; 256 экземпляров = 1024 float4 = 16 КБ. На радиусе травы 200 это
    // ~600 вызовов -> ~150-200. Шейдеру нужен массив array[256*4] (r3/deffer_detail_*_flat.vs);
    // со старым (61*4) отрисовка сама откатится до 61 - см. hw_BatchLive.
    hw_BatchSize = 256;
#else
    hw_BatchSize = (u32(HW.Caps.geometry.dwRegisters) - c_hdr) / c_size;
    clamp<size_t>(hw_BatchSize, 0, 64);
#endif
    // индексы 16-битные: копии одной модели не должны выйти за 65536 вершин
    for (const CDetail* D : objects)
    {
        if (D->number_vertices > 0 && hw_BatchSize * D->number_vertices > 65536)
            hw_BatchSize = 65536 / D->number_vertices;
    }
    hw_BatchLive = hw_BatchSize;
    Msg("* [DETAILS] VertexConsts(%u), Batch(%zu)", u32(HW.Caps.geometry.dwRegisters), hw_BatchSize);

    // Pre-process objects
    u32 dwVerts = 0;
    u32 dwIndices = 0;
''')
D='src/Layers/xrRenderDX11/dx11DetailManager_VS.cpp'
edit(D,'''                Fvector4* c_storage = 0;
                //	Map constants to memory directly
                {
                    void* pVData;
                    cmd_list.get_ConstantDirect(strArray, hw_BatchSize * sizeof(Fvector4) * 4, &pVData, 0, 0);
                    c_storage = (Fvector4*)pVData;
                }
                VERIFY(c_storage);
''','''                Fvector4* c_storage = 0;
                //	Map constants to memory directly
                {
                    void* pVData;
                    cmd_list.get_ConstantDirect(strArray, hw_BatchLive * sizeof(Fvector4) * 4, &pVData, 0, 0);
                    c_storage = (Fvector4*)pVData;
                    // net344: массив шейдера меньше пачки (старый шейдер, 61*4) - AccessDirect вернул
                    // null. Сужаем пачку до 61, как было; раскладка VB (hw_BatchSize) та же.
                    if (!c_storage && hw_BatchLive > 61)
                    {
                        Msg("! [DETAILS] shader constant 'array' is smaller than %zu instances - using 61 "
                            "(update shaders r3/deffer_detail_*_flat.vs: array[256*4])", hw_BatchLive);
                        hw_BatchLive = std::min<size_t>(hw_BatchSize, 61);
                        cmd_list.get_ConstantDirect(strArray, hw_BatchLive * sizeof(Fvector4) * 4, &pVData, 0, 0);
                        c_storage = (Fvector4*)pVData;
                    }
                }
                if (!c_storage)
                    continue; // шейдер без массива - рисовать нечем
''')
edit(D,'''                        dwBatch++;
                        if (dwBatch == hw_BatchSize)
                        {
                            // flush
                            RImplementation.BasicStats.DetailCount += dwBatch;''','''                        dwBatch++;
                        if (dwBatch == hw_BatchLive)
                        {
                            // flush
                            RImplementation.BasicStats.DetailCount += dwBatch;
                            m_frame_instances += dwBatch;''')
edit(D,'''                                cmd_list.get_ConstantDirect(strArray, hw_BatchSize * sizeof(Fvector4) * 4, &pVData, 0, 0);
                                c_storage = (Fvector4*)pVData;
                            }
                            VERIFY(c_storage);''','''                                cmd_list.get_ConstantDirect(strArray, hw_BatchLive * sizeof(Fvector4) * 4, &pVData, 0, 0);
                                c_storage = (Fvector4*)pVData;
                            }
                            VERIFY(c_storage);''')
edit(D,'''                if (dwBatch)
                {
                    RImplementation.BasicStats.DetailCount += dwBatch;''','''                if (dwBatch)
                {
                    RImplementation.BasicStats.DetailCount += dwBatch;
                    m_frame_instances += dwBatch;''')
M='src/Layers/xrRender/DetailManager.cpp'
edit(M,'''        const u32 instances0 = RImplementation.BasicStats.DetailCount;
        if (UseVS())
            hw_Render(cmd_list);
        else
            soft_Render();
        if (frame_census::enabled()) // net343: кустов травы за кадр
            frame_census::add_count(g_rphase ? g_rphase : "rp_none", "details_inst",
                RImplementation.BasicStats.DetailCount - instances0);''','''        // net344: BasicStats.DetailCount обнуляется в каждом hw_Render_dump - считаем сами (DX11)
        m_frame_instances = 0;
        if (UseVS())
            hw_Render(cmd_list);
        else
            soft_Render();
        if (frame_census::enabled()) // net343: кустов травы за кадр
            frame_census::add_count(g_rphase ? g_rphase : "rp_none", "details_inst", m_frame_instances);''')
print('ok')
