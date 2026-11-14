#!/usr/bin/env python3
# net1162: чистка репозитория от устаревших файлов и бэкапов. По умолчанию - только отчёт (dry-run).
#
#   python tools/cleanup/cleanup.py                 # отчёт: что и сколько будет удалено
#   python tools/cleanup/cleanup.py --apply         # удалить
#
# Что удаляется всегда (при --apply):
#   * файлы *.bak_netNNN с номером < --keep-from (по умолчанию 1100) - всё, что до них, собрано, прогнано и есть в git;
#   * файлы *.bak без номера net, *.orig, *.rej, *.chk, *.tmp, *~;
#   * каталоги __pycache__;
#   * пустые каталоги src/utils и src/Layers (после переноса net1161);
#   * мусор в корне: _to_delete/, _xrp_check/, vg_test.obj, Externals/_to_delete*;
# По ключам:
#   --all-bak       все *.bak_net* без порога;
#   --scratch       "Claude outputs/" и _tools/ (черновики, снимки, разовые скрипты);
#   --backup        _backup/vendored/ (внешние библиотеки до перехода на подмодули, net745; ~140 МБ).
#                   _backup/before-rewrite-2026-10-09.bundle (git до переписывания истории) НЕ трогается никогда -
#                   удалять руками, если решите;
#   --vs            src/.vs/ (кэш Visual Studio; после переноса net1161 лучше снести);
#   --intermediate  build/intermediate/ (объектные файлы; пересборка с нуля).
# Не трогается: .git, bin, packages, Externals (кроме _to_delete*), res, sdk, doc, tools/patches, tools/refactor, misc.
import argparse, os, re, shutil, stat, sys, io

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
SKIP_DIRS = {'.git', 'bin', 'packages', 'Externals', 'res', 'sdk', 'build', '_backup'}
BAK_NET_RE = re.compile(r'\.bak_net(\d+)[a-z]?$')
JUNK_EXT = ('.orig', '.rej', '.chk', '.tmp')


def human(n):
    for u in ('Б', 'КБ', 'МБ', 'ГБ'):
        if n < 1024 or u == 'ГБ':
            return '%.1f %s' % (n, u) if u != 'Б' else '%d %s' % (n, u)
        n /= 1024.0


def size_of(path):
    if os.path.isfile(path):
        return os.path.getsize(path)
    total = 0
    for dp, dns, fns in os.walk(path):
        for fn in fns:
            try:
                total += os.path.getsize(os.path.join(dp, fn))
            except OSError:
                pass
    return total


def on_rm_error(func, path, exc):
    # Windows: файлы только для чтения
    try:
        os.chmod(path, stat.S_IWRITE)
        func(path)
    except OSError:
        pass


class Plan:
    def __init__(self):
        self.items = {}  # категория -> список (путь, размер, каталог?)

    def add(self, cat, path):
        if not os.path.lexists(path):
            return
        self.items.setdefault(cat, []).append((path, size_of(path), os.path.isdir(path) and not os.path.islink(path)))

    def report(self):
        grand_n = grand_sz = 0
        for cat in sorted(self.items):
            lst = self.items[cat]
            n = len(lst)
            sz = sum(s for _, s, _ in lst)
            grand_n += n
            grand_sz += sz
            print('%-28s %6d  %10s' % (cat, n, human(sz)))
        print('%-28s %6d  %10s' % ('итого', grand_n, human(grand_sz)))

    def write_list(self, path):
        with io.open(path, 'w', encoding='utf-8') as f:
            for cat in sorted(self.items):
                for p, s, d in self.items[cat]:
                    f.write('%s    %s    %d\n' % (cat, os.path.relpath(p, ROOT), s))

    def apply(self):
        done = failed = 0
        for cat in sorted(self.items):
            for p, s, is_dir in self.items[cat]:
                try:
                    if is_dir:
                        shutil.rmtree(p, onerror=on_rm_error)
                    else:
                        try:
                            os.remove(p)
                        except PermissionError:
                            os.chmod(p, stat.S_IWRITE)
                            os.remove(p)
                    done += 1
                except OSError as e:
                    failed += 1
                    print('! не удалено:', os.path.relpath(p, ROOT), e)
        print('удалено %d, не удалось %d' % (done, failed))


def main():
    ap = argparse.ArgumentParser(description='чистка репозитория (по умолчанию - отчёт)')
    ap.add_argument('--apply', action='store_true', help='удалить (без ключа - только отчёт)')
    ap.add_argument('--keep-from', type=int, default=1100, help='бэкапы .bak_netN с N >= этого номера остаются (1100)')
    ap.add_argument('--all-bak', action='store_true', help='удалить все .bak_net* без порога')
    ap.add_argument('--scratch', action='store_true', help='"Claude outputs/" и _tools/')
    ap.add_argument('--backup', action='store_true', help='_backup/vendored/ (bundle не трогается)')
    ap.add_argument('--vs', action='store_true', help='src/.vs/')
    ap.add_argument('--intermediate', action='store_true', help='build/intermediate/')
    a = ap.parse_args()

    plan = Plan()
    # 1. бэкапы и мусорные файлы по всему дереву (кроме SKIP_DIRS)
    for dp, dns, fns in os.walk(ROOT):
        rel = os.path.relpath(dp, ROOT)
        if rel == '.':
            dns[:] = [d for d in dns if d not in SKIP_DIRS and d not in ('Claude outputs', '_tools', '_to_delete', '_xrp_check')]
        else:
            dns[:] = [d for d in dns if d not in ('.git', '__pycache__', '.vs')]
        for d in list(dns):
            if d == '__pycache__':
                plan.add('__pycache__', os.path.join(dp, d))
        if '__pycache__' in os.path.basename(dp):
            continue
        for fn in fns:
            p = os.path.join(dp, fn)
            m = BAK_NET_RE.search(fn)
            if m:
                if a.all_bak or int(m.group(1)) < a.keep_from:
                    plan.add('bak_net (< %d)' % a.keep_from if not a.all_bak else 'bak_net (все)', p)
                continue
            low = fn.lower()
            if '.bak' in low and not m:
                plan.add('bak без номера', p)
            elif low.endswith(JUNK_EXT) or low.endswith('~'):
                plan.add('orig/rej/chk/tmp', p)
    # каталоги __pycache__ внутри пропущенных корневых каталогов не ищем - они не наши

    # 2. пустые каталоги после переноса net1161
    for d in ('src/utils', 'src/Layers'):
        p = os.path.join(ROOT, d)
        if os.path.isdir(p) and not os.listdir(p):
            plan.add('пустые каталоги', p)

    # 3. мусор в корне
    for d in ('_to_delete', '_xrp_check', 'vg_test.obj'):
        plan.add('мусор в корне', os.path.join(ROOT, d))
    ext = os.path.join(ROOT, 'Externals')
    if os.path.isdir(ext):
        for d in os.listdir(ext):
            if d.startswith('_to_delete'):
                plan.add('мусор в корне', os.path.join(ext, d))

    # 4. по ключам
    if a.scratch:
        plan.add('черновики (--scratch)', os.path.join(ROOT, 'Claude outputs'))
        plan.add('черновики (--scratch)', os.path.join(ROOT, '_tools'))
    if a.backup:
        plan.add('_backup/vendored (--backup)', os.path.join(ROOT, '_backup', 'vendored'))
    if a.vs:
        plan.add('src/.vs (--vs)', os.path.join(ROOT, 'src', '.vs'))
    if a.intermediate:
        plan.add('build/intermediate', os.path.join(ROOT, 'build', 'intermediate'))

    plan.report()
    lst = os.path.join(ROOT, 'tools', 'cleanup', 'last_cleanup.txt')
    os.makedirs(os.path.dirname(lst), exist_ok=True)
    plan.write_list(lst)
    print('список:', os.path.relpath(lst, ROOT))
    if a.apply:
        plan.apply()
    else:
        print('это отчёт; удалить - добавить --apply')


if __name__ == '__main__':
    main()
