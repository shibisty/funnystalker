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
edit(H,'''        SlotItemVec r_items[3]; // список кустиков for render
    };''','''        SlotItemVec r_items[3]; // список кустиков for render
        // net345: те же кусты r_items[k] подряд - готовые константы экземпляра, 4 float4 на
        // куст (строки матрицы с масштабом, цвет), как их пишет hw_Render_dump. Считаются на
        // воркере вместе с r_items (раз в 15-30 кадров на слот), отправка их только копирует
        xr_vector<Fvector4> r_packed[3];
    };''')
edit(H,'''    vis_list m_visibles[3]; // 0=still, 1=Wave1, 2=Wave2
''','''    vis_list m_visibles[3]; // 0=still, 1=Wave1, 2=Wave2
    // net345: параллельно m_visibles - указатели на SlotPart::r_packed (DX11 hw_Render_dump)
    xr_vector<xr_vector<const xr_vector<Fvector4>*>> m_visibles_packed[3];
''')
C='src/Layers/xrRender/DetailManager.cpp'
edit(C,'''    for (u32 i = 0; i < 3; ++i)
        m_visibles[i].resize(objects.size());
    cache_Initialize();''','''    for (u32 i = 0; i < 3; ++i)
    {
        m_visibles[i].resize(objects.size());
        m_visibles_packed[i].resize(objects.size());
    }
    cache_Initialize();''')
edit(C,'''    m_visibles[0].clear();
    m_visibles[1].clear();
    m_visibles[2].clear();
    FS.r_close(dtFS);''','''    m_visibles[0].clear();
    m_visibles[1].clear();
    m_visibles[2].clear();
    for (auto& packed : m_visibles_packed)
        packed.clear();
    FS.r_close(dtFS);''')
edit(C,'''    for (int i = 0; i != 3; ++i)
        for (auto& vis : m_visibles[i])
            vis.clear();
''','''    for (int i = 0; i != 3; ++i)
    {
        for (auto& vis : m_visibles[i])
            vis.clear();
        for (auto& packed : m_visibles_packed[i])
            packed.clear();
    }
''')
edit(C,'''                        sp.r_items[0].clear();
                        sp.r_items[1].clear();
                        sp.r_items[2].clear();
''','''                        sp.r_items[0].clear();
                        sp.r_items[1].clear();
                        sp.r_items[2].clear();
                        sp.r_packed[0].clear();
                        sp.r_packed[1].clear();
                        sp.r_packed[2].clear();
''')
edit(C,'''                            sp.r_items[vis_id].push_back(siIT);
''','''                            sp.r_items[vis_id].push_back(siIT);

                            // net345: константы экземпляра - как в hw_Render_dump (3x4 матрица с
                            // масштабом, затем цвет: солнце x3, полусфера)
                            const Fmatrix& M = Item.mRotY;
                            auto& packed = sp.r_packed[vis_id];
                            packed.push_back({ M._11 * scale, M._21 * scale, M._31 * scale, M._41 });
                            packed.push_back({ M._12 * scale, M._22 * scale, M._32 * scale, M._42 });
                            packed.push_back({ M._13 * scale, M._23 * scale, M._33 * scale, M._43 });
                            packed.push_back({ Item.c_sun, Item.c_sun, Item.c_sun, Item.c_hemi });
''')
edit(C,'''                    if (!sp.r_items[0].empty())
                    {
                        m_visibles[0][sp.id].push_back(&sp.r_items[0]);
                    }
                    if (!sp.r_items[1].empty())
                    {
                        m_visibles[1][sp.id].push_back(&sp.r_items[1]);
                    }
                    if (!sp.r_items[2].empty())
                    {
                        m_visibles[2][sp.id].push_back(&sp.r_items[2]);
                    }''','''                    for (int k = 0; k < 3; ++k)
                    {
                        if (sp.r_items[k].empty())
                            continue;
                        m_visibles[k][sp.id].push_back(&sp.r_items[k]);
                        m_visibles_packed[k][sp.id].push_back(&sp.r_packed[k]); // net345
                    }''')
D='src/Layers/xrRenderDX11/dx11DetailManager_VS.cpp'
edit(D,'''                u32 dwBatch = 0;

                for (SlotItemVec* items : vis)
                {
                    for (SlotItem* item : *items)
                    {
                        SlotItem& Instance = *item;
                        u32 base = dwBatch * 4;

                        // Build matrix ( 3x4 matrix, last row - color )
                        float scale = Instance.scale_calculated;
                        Fmatrix& M = Instance.mRotY;
                        c_storage[base + 0].set(M._11 * scale, M._21 * scale, M._31 * scale, M._41);
                        c_storage[base + 1].set(M._12 * scale, M._22 * scale, M._32 * scale, M._42);
                        c_storage[base + 2].set(M._13 * scale, M._23 * scale, M._33 * scale, M._43);
                        // RCache.set_ca(&*constArray, base+0, M._11*scale,	M._21*scale,	M._31*scale,	M._41	);
                        // RCache.set_ca(&*constArray, base+1, M._12*scale,	M._22*scale,	M._32*scale,	M._42	);
                        // RCache.set_ca(&*constArray, base+2, M._13*scale,	M._23*scale,	M._33*scale,	M._43	);

                        // Build color
                        // R2 only needs hemisphere
                        float h = Instance.c_hemi;
                        float s = Instance.c_sun;
                        c_storage[base + 3].set(s, s, s, h);
                        // RCache.set_ca(&*constArray, base+3, s,				s,				s,				h
                        // );
                        dwBatch++;
                        if (dwBatch == hw_BatchLive)
                        {''','''                u32 dwBatch = 0;

                // net345: константы экземпляров уже посчитаны воркером подряд (SlotPart::r_packed) -
                // копируем кусками по свободному месту в пачке. Раньше здесь на каждый куст
                // (36 тыс. на радиусе 200) - переход по указателю на SlotItem, умножения и запись:
                // ~64 нс на куст, 2,2-2,6 мс на кадр независимо от числа вызовов (net344)
                for (const xr_vector<Fvector4>* packed : m_visibles_packed[var_id][O])
                {
                    const Fvector4* src = packed->data();
                    u32 left = u32(packed->size() / 4);
                    while (left)
                    {
                        const u32 n = std::min(left, u32(hw_BatchLive) - dwBatch);
                        CopyMemory(c_storage + dwBatch * 4, src, n * 4 * sizeof(Fvector4));
                        src += n * 4;
                        left -= n;
                        dwBatch += n;
                        if (dwBatch == hw_BatchLive)
                        {''')
print('ok')
