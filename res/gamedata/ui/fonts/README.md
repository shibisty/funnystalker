# Шрифты нового интерфейса (RmlUi)

net747 (U1, `doc/ui_plan.md`). Движок при старте клиента загружает все `.ttf` и `.otf` этой папки
(`xrUI`, строка `* [ui] ... font face(s)` в логе). Мод добавляет свой шрифт, положив файл сюда; в RCSS он
доступен по имени семейства из самого файла (`font-family: PT Sans;`).

| Файл | Семейство, начертание | Лицензия |
|---|---|---|
| `PT_Sans-Web-Regular.ttf` | PT Sans, обычный — запасной шрифт (символы, которых нет в шрифте документа) | OFL 1.1, `OFL-PT_Sans.txt` |
| `PT_Sans-Web-Bold.ttf` | PT Sans, полужирный | OFL 1.1 |
| `PT_Sans-Web-Italic.ttf` | PT Sans, курсив | OFL 1.1 |
| `PT_Sans-Web-BoldItalic.ttf` | PT Sans, полужирный курсив | OFL 1.1 |
| `PTM55FT.ttf` | PT Mono, обычный | OFL 1.1, `OFL-PT_Mono.txt` |

Источник — ParaType через https://github.com/google/fonts (`ofl/ptsans`, `ofl/ptmono`, коммит `2eb0b48`),
файлы без изменений. Имена «PT Sans» и «ParaType» — зарезервированные (OFL): изменённый шрифт нужно
переименовать.
