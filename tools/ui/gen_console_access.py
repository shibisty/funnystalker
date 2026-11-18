# net1061: doc/console_commands.md (колонка "Доступ") -> src/Engine/xrEngine/console_access.inl.
# В inl лежит список команд, разрешённых клиенту ("SDK, клиент"). Всё остальное и всё, чего нет в доке, - только SDK.
import re, pathlib
root = pathlib.Path(__file__).resolve().parents[2]
names = set()
for l in (root / 'doc' / 'console_commands.md').read_text(encoding='utf-8').split('\n'):
    m = re.match(r'\|\s*`([A-Za-z0-9_]+)[^`]*`.*\|\s*SDK, клиент\s*\|$', l)
    if m: names.add(m.group(1))
body = ',\n'.join(f'    "{n}"' for n in sorted(names))
(root / 'src' / 'Engine' / 'xrEngine' / 'console_access.inl').write_text(
    '// net1061: СГЕНЕРИРОВАНО tools/ui/gen_console_access.py из doc/console_commands.md (колонка "Доступ") - не править руками.\n'
    '// Команды, доступные клиенту (процесс без -sdk). Отсортировано (strcmp), поиск бинарный. Остальные - только SDK.\n'
    f'static constexpr pcstr kClientCommands[] = {{\n{body}\n}};\n', encoding='utf-8')
print(len(names))
