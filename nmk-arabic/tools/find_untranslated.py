#!/usr/bin/env python3
"""Lists UI strings in src/ (menu options, titles, messages) that have no entry in translations_ar.json."""
import re, glob, json, os, collections
here = os.path.dirname(os.path.abspath(__file__)); root = os.path.join(here, '..', '..')
tr = json.load(open(os.path.join(here, '..', 'translations_ar.json'), encoding='utf8'))
keys = set(tr) | {k.strip() for k in tr}
lit = r'"((?:[^"\\]|\\.)*)"'
pats = [re.compile(r'\{\s*(?:String\()?' + lit),
        re.compile(r'(?:displayInfo|displayError|displayWarning|displaySuccess|displayTextLine|displayRedStripe|printTitle|printSubtitle|drawMainBorderWithTitle|printFootnote|printCenterFootnote|padprintln|padprint)\s*\(\s*(?:String\()?' + lit),
        re.compile(r'MenuItemInterface\(' + lit)]
found = collections.OrderedDict()
for f in sorted(glob.glob(os.path.join(root, 'src', '**', '*.cpp'), recursive=True)):
    if 'bjs_interpreter' in f or 'serial_commands' in f: continue
    t = open(f, encoding='utf8', errors='replace').read()
    for p in pats:
        for m in p.finditer(t):
            s = m.group(1); k = s.strip(); kl = k.rstrip(':').strip()
            if len(k) < 2 or not re.search('[A-Za-z]{2}', k) or k in keys or kl in keys: continue
            if ':' in k and k.split(':')[0].strip() in keys: continue
            found.setdefault(os.path.relpath(f, root), []).append(s)
total = 0
for f, items in found.items():
    items = list(dict.fromkeys(items)); total += len(items)
    print(f'\n## {f} ({len(items)})'); print(' | '.join(items))
print(f'\nTotal untranslated: {total}')
