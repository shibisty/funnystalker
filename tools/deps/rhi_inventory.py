#!/usr/bin/env python3
# net790 (A3.5.0, doc/architecture_plan.md): опись прямого D3D11 в модуле рендера -> doc/rhi_inventory.md.
# A3.5 - своё устройство Diligent (D3D12/Vulkan): всё, что зовёт D3D11 напрямую, должно уйти за слой
# (CBackend/ресурсы на Diligent). Скрипт считает по файлам: вызовы устройства и контекста, типы и константы D3D11,
# DXGI, обёртки Diligent; группы - по каталогу.
import os, re, sys, collections
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
SRC = os.path.join(ROOT, 'src', 'Engine/Render')
OUT = os.path.join(ROOT, 'doc', 'rhi_inventory.md')
SKIP_DIRS = {'xrRenderGL', 'xrRenderPC_GL', 'xrRender_Null', 'xrRenderPC_Null'}
PAT = collections.OrderedDict([
    ('device', re.compile(r'HW\.pDevice\s*->|\bpDevice\s*->Create')),
    ('context', re.compile(r'HW\.get_context\s*\(|->(?:Draw|DrawIndexed|DrawInstanced|DrawIndexedInstanced|Dispatch|CopyResource|CopySubresourceRegion|UpdateSubresource|Map|Unmap|ClearRenderTargetView|ClearDepthStencilView|OMSetRenderTargets|RSSetViewports|PSSetShaderResources|VSSetShaderResources|CSSetShaderResources|CSSetUnorderedAccessViews|IASetVertexBuffers|IASetIndexBuffer|PSSetShader|VSSetShader|GSSetShader|CSSetShader|PSSetConstantBuffers|VSSetConstantBuffers)\s*\(')),
    ('d3d11_types', re.compile(r'\bID3D11\w+|\bID3D\w+\b')),
    ('d3d11_consts', re.compile(r'\bD3D11_\w+|\bD3D_\w+')),
    ('dxgi', re.compile(r'\bDXGI_\w+|\bIDXGI\w+')),
    ('diligent', re.compile(r'\bDiligent::|\bdg::\w+|\bI(?:RenderDevice|DeviceContext|Texture|Buffer|PipelineState)\b')),
])
def scan():
    rows = []
    for dp, dn, fn in os.walk(SRC):
        dn[:] = [d for d in dn if d not in SKIP_DIRS and not d.startswith('.')]
        for f in fn:
            if not f.endswith(('.cpp', '.h', '.hpp', '.inl')) or '.bak' in f:
                continue
            p = os.path.join(dp, f)
            try:
                t = open(p, encoding='utf-8', errors='replace').read()
            except OSError:
                continue
            t = re.sub(r'//[^\n]*', '', t)
            c = {k: len(r.findall(t)) for k, r in PAT.items()}
            if any(c[k] for k in ('device', 'context', 'd3d11_types', 'd3d11_consts', 'dxgi')):
                rows.append((os.path.relpath(p, os.path.join(ROOT, 'src')).replace('\\', '/'), c))
    return rows
def main():
    rows = scan()
    by_dir = collections.OrderedDict()
    for p, c in sorted(rows):
        d = p.rsplit('/', 1)[0]
        agg = by_dir.setdefault(d, collections.Counter(files=0))
        agg['files'] += 1
        agg.update(c)
    keys = list(PAT.keys())
    tot = collections.Counter()
    for c in by_dir.values():
        tot.update(c)
    L = ['# Опись прямого D3D11 в рендере (A3.5.0)', '',
         'Генерируется `tools/deps/rhi_inventory.py` (net790). Считаются вхождения без комментариев; GL и Null не входят.',
         'Колонки: `device` — создание через `HW.pDevice`, `context` — вызовы контекста D3D11 (рисование, копии, привязки),',
         '`types` — типы `ID3D…`, `consts` — `D3D11_*`/`D3D_*`, `dxgi` — DXGI, `dg` — уже через Diligent (обёртки `dg::`).', '',
         'Цель A3.5 — своё устройство Diligent (D3D12/Vulkan): `device` и `context` уходят за слой ресурсов и `CBackend`',
         '(кэш PSO по набору состояний), `types`/`consts` — за типы слоя.', '',
         '## Итого', '',
         '| файлов | device | context | types | consts | dxgi | dg |', '|---|---|---|---|---|---|---|',
         '| %d | %d | %d | %d | %d | %d | %d |' % (tot['files'], *[tot[k] for k in keys]), '',
         '## По каталогам', '', '| каталог | файлов | device | context | types | consts | dxgi | dg |',
         '|---|---|---|---|---|---|---|---|']
    for d, c in sorted(by_dir.items(), key=lambda kv: -(kv[1]['device'] + kv[1]['context'])):
        L.append('| `%s` | %d | %s |' % (d, c['files'], ' | '.join(str(c[k]) for k in keys)))
    L += ['', '## Файлы с прямыми вызовами устройства и контекста (по убыванию)', '',
          '| файл | device | context | types | consts |', '|---|---|---|---|---|']
    for p, c in sorted(rows, key=lambda r: -(r[1]['device'] + r[1]['context'])):
        if c['device'] + c['context'] == 0:
            continue
        L.append('| `%s` | %d | %d | %d | %d |' % (p, c['device'], c['context'], c['d3d11_types'], c['d3d11_consts']))
    open(OUT, 'w', encoding='utf-8').write('\n'.join(L) + '\n')
    print('files', tot['files'], 'device', tot['device'], 'context', tot['context'], '->', OUT)
if __name__ == '__main__':
    main()
