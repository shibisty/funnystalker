#!/usr/bin/env python3
# net1439: проверка стенда интерфейса по логу xrFrame (tools\bench\ui_screens.bench).
#   python tools/bench/ui_check.py <лог>      код возврата: 0 - всё прошло, 1 - есть провалы, 2 - лог не тот
# Что проверяется:
#   - описания экранов прочитаны, отвергнутых нет;
#   - каждый экран между метками `mark screen <имя>` показан открытым в перечне `ui_screens`;
#   - на отрезке экрана нет ошибок интерфейса (`! [ui]`, `! [js]`);
#   - после `ui_reload` открытыми остались только экраны без ввода (HUD).
import re, sys

MARK = re.compile(r'\* bench: mark (.+?)\s*$')
ROW = re.compile(r'(\w+)\s+(hud|game|dialog|menu|loading)\s+(passive|cursor)\s+\[(open| {4})\]\s+(\S+)')
LOADED = re.compile(r'\[ui\] (\d+) screen blueprint\(s\), (\d+) rejected')
ERROR = re.compile(r'! \[(ui|js)\]')

def main():
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8')  # отчёт перенаправляется в файл: без этого Windows пишет его в cp1251
    if len(sys.argv) < 2:
        print('usage: ui_check.py <log>')
        return 2
    lines = open(sys.argv[1], encoding='utf-8', errors='replace').read().splitlines()

    loaded = [LOADED.search(l) for l in lines]
    loaded = [m for m in loaded if m]
    # отрезки лога по меткам стенда
    segments, current = [], None
    for line in lines:
        m = MARK.search(line)
        if m:
            current = [m.group(1), []]
            segments.append(current)
        elif current:
            current[1].append(line)
    if not segments:
        print('FAIL: в логе нет меток стенда (* bench: mark ...) - xrFrame не дошёл до скрипта или лог не тот')
        return 2

    failed = 0
    report = []
    if not loaded:
        report.append(('описания экранов', 'FAIL', 'нет строки "[ui] N screen blueprint(s)" - xrUI не читал screens.ltx'))
        failed += 1
    else:
        count, rejected = int(loaded[-1].group(1)), int(loaded[-1].group(2))
        ok = count > 0 and rejected == 0
        report.append(('описания экранов', 'ok' if ok else 'FAIL', f'принято {count}, отвергнуто {rejected}'))
        failed += 0 if ok else 1

    known = set()
    for name, body in segments:
        rows = {}
        for line in body:
            m = ROW.search(line)
            if m:
                rows[m.group(1)] = m  # последний перечень на отрезке
        known.update(rows)
        errors = [l.strip() for l in body if ERROR.search(l)]
        if name.startswith('screen '):
            screen = name.split(None, 1)[1]
            row = rows.get(screen)
            if row is None:
                status, note = 'FAIL', 'экрана нет в перечне ui_screens'
            elif row.group(4) != 'open':
                status, note = 'FAIL', f'не открылся ({row.group(5)})'
            elif errors:
                status, note = 'FAIL', f'открыт, но ошибок: {len(errors)}'
            else:
                status, note = 'ok', row.group(5)
            report.append((screen, status, note))
            failed += 0 if status == 'ok' else 1
            for e in errors[:5]:
                report.append(('', '', e[-160:]))
        elif name == 'ui begin':
            # net1443: сверка описаний с зарегистрированными игрой моделями и намерениями (печатает ui_screens)
            checked = [l for l in body if 'screens checked against' in l]
            status = 'ok' if checked and not errors else 'FAIL'
            note = checked[-1].split('[ui] ', 1)[-1].strip() if checked else 'нет строки "screens checked against" - xrUI старой сборки'
            report.append(('сверка с игрой', status, note))
            failed += 0 if status == 'ok' else 1
            for e in errors[:8]:
                report.append(('', '', e[-160:]))
        elif name == 'ui reload':
            still = sorted(n for n, m in rows.items() if m.group(4) == 'open' and m.group(3) != 'passive')
            status = 'ok' if not still and not errors and rows else 'FAIL'
            note = 'после ui_reload открыты только экраны без ввода' if status == 'ok' else (
                'нет перечня' if not rows else 'остались открыты: ' + ', '.join(still) if still else f'ошибок: {len(errors)}')
            report.append(('ui_reload', status, note))
            failed += 0 if status == 'ok' else 1
            for e in errors[:5]:
                report.append(('', '', e[-160:]))

    tested = {n.split(None, 1)[1] for n, _ in segments if n.startswith('screen ')}
    missed = sorted(known - tested)
    if missed:
        report.append(('не проверены', 'FAIL', ', '.join(missed) + ' - есть в screens.ltx, нет в ui_screens.bench'))
        failed += 1
    if not any(n == 'ui end' for n, _ in segments):
        report.append(('конец скрипта', 'FAIL', 'метки "ui end" нет - xrFrame упал или завис раньше'))
        failed += 1

    width = max(len(r[0]) for r in report) + 2
    print('Стенд интерфейса:', sys.argv[1])
    for name, status, note in report:
        print(f'  {name:<{width}}{status:<5} {note}')
    print(f'ИТОГ: {"PASS" if not failed else "FAIL"} - проверок {sum(1 for r in report if r[1])}, провалов {failed}')
    return 1 if failed else 0

if __name__ == '__main__':
    sys.exit(main())
