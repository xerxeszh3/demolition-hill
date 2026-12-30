# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes down whose code is in dh_link.dll (libdh_link.so on Linux), with every licence: licences.py OUT.txt"""
import json
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
TARGET = 'x86_64-unknown-linux-gnu' if sys.platform == 'linux' else 'x86_64-pc-windows-msvc'


def main(out):
    raw = subprocess.run(['cargo', 'metadata', '--locked', '--format-version', '1', '--filter-platform', TARGET],
                         cwd=HERE, check=True, stdout=subprocess.PIPE).stdout
    meta = json.loads(raw)
    packages = {each['id']: each for each in meta['packages']}
    nodes = {each['id']: each for each in meta['resolve']['nodes']}
    # What tests and build scripts need isn't in the library.
    seen, todo = set(), [meta['resolve']['root']]
    while todo:
        now = todo.pop()
        if now in seen:
            continue
        seen.add(now)
        todo += [dep['pkg'] for dep in nodes[now]['deps'] if any(kind['kind'] is None for kind in dep['dep_kinds'])]
    seen.remove(meta['resolve']['root'])

    texts, bare = {}, []
    for package in sorted((packages[each] for each in seen), key=lambda each: each['name']):
        name = '%s %s (%s)' % (package['name'], package['version'], package['license'] or 'see its licence file')
        folder = pathlib.Path(package['manifest_path']).parent
        files = [each for each in sorted(folder.iterdir()) if each.is_file()
                 and each.name.upper().startswith(('LICENSE', 'LICENCE', 'COPYING', 'NOTICE', 'UNLICENSE'))]
        for each in files:
            text = each.read_text(encoding='utf-8', errors='replace').replace('\r\n', '\n').strip()
            texts.setdefault(text, []).append(name)
        if not files:
            bare.append('%s - %s' % (name, package['repository'] or 'crates.io'))
    with open(out, 'w', encoding='utf-8', newline='\r\n') as file:
        file.write('dh_link.dll, for joining a game by its code, contains %d libraries besides our own code.\n' % len(seen))
        for text, names in sorted(texts.items(), key=lambda each: each[1]):
            file.write('\n%s\n%s\n\n%s\n' % ('=' * 78, '\n'.join(names), text))
        file.write('\n%s\nThese come without a file of their own; the licence is the one named:\n\n%s\n' % ('=' * 78, '\n'.join(bare)))
    print('%d libraries, %d texts, %d without one' % (len(seen), len(texts), len(bare)))


main(sys.argv[1])
