#!/usr/bin/env python3
"""Importe les moteurs audio des plugins NINE HANDS | DSP dans engines/ (sans leur interface).

Usage : python3 tools/import_engines.py <dossier contenant qmix, LMix, CompMix, PreMix>

Seuls le processeur et ses fichiers DSP sont copiés ; l'éditeur, le point d'entrée du plugin
(createPluginFilter) et l'inclusion de PluginEditor.h sont retirés : MasterMix pilote ces
processeurs comme des étages internes, avec exactement le même code audio que les plugins seuls.
"""
import os, re, sys, shutil

SRC = sys.argv[1] if len(sys.argv) > 1 else '..'
ONLY = [x.lower() for x in sys.argv[2:]]          # moteurs à importer (tous si rien n'est précisé)
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ENGINES = {
    'qmix':    ('qmix',    'QmixProcessor'),
    'lmix':    ('LMix',    'LmixProcessor'),
    'compmix': ('CompMix', 'CompMixProcessor'),
    'premix':  ('PreMix',  'PreMixProcessor'),
}
SKIP = ('PluginEditor.h', 'PluginProcessor.h')

def folder_of(base, name):
    for d in os.listdir(base):
        if d.lower() == name.lower(): return os.path.join(base, d)
    raise SystemExit('dossier introuvable : ' + name)

def headers(src, start):
    """En-têtes locaux inclus par le processeur, de proche en proche (hors interface et outils de fenêtre)."""
    seen, todo = [], list(start)
    while todo:
        f = todo.pop(0)
        for inc in re.findall(r'#include "([^"]+)"', open(os.path.join(src, f), encoding='utf-8').read()):
            if inc in SKIP or inc.startswith('NineHands') or inc in seen or not os.path.exists(os.path.join(src, inc)): continue
            seen.append(inc); todo.append(inc)
    return seen

def fix(text):
    # les outils de fenêtre communs sont ceux de MasterMix
    return re.sub(r'#include "(NineHands[A-Za-z]+\.h)"', r'#include "../../\1"', text)

for name, (folder, cls) in ENGINES.items():
    if ONLY and name not in ONLY: continue
    src = folder_of(SRC, folder); dst = os.path.join(ROOT, 'engines', name)
    os.makedirs(dst, exist_ok=True)
    keep = headers(src, ['PluginProcessor.h', 'PluginProcessor.cpp'])
    for f in os.listdir(dst):
        if f.endswith('.h') and f not in keep and f != 'PluginProcessor.h': os.remove(os.path.join(dst, f))
    for f in keep:
        open(os.path.join(dst, f), 'w', encoding='utf-8').write(fix(open(os.path.join(src, f), encoding='utf-8').read()))
    h = fix(open(os.path.join(src, 'PluginProcessor.h'), encoding='utf-8').read())
    h = h.replace('bool hasEditor() const override { return true; }', 'bool hasEditor() const override { return false; }')
    h = '// Copie importée par tools/import_engines.py (moteur seul, sans interface) : ne pas modifier ici\n' + h
    open(os.path.join(dst, 'PluginProcessor.h'), 'w', encoding='utf-8').write(h)
    c = fix(open(os.path.join(src, 'PluginProcessor.cpp'), encoding='utf-8').read())
    c = c.replace('#include "PluginEditor.h"', '#include "PluginProcessor.h"')
    c = re.sub(r'AudioProcessorEditor\* ' + cls + r'::createEditor\(\)\s*\{[^}]*\}',
               'AudioProcessorEditor* ' + cls + '::createEditor() { return nullptr; }', c)
    c = re.sub(r'AudioProcessor\* JUCE_CALLTYPE createPluginFilter\(\)\s*\{[^}]*\}', '', c)
    c = '// Copie importée par tools/import_engines.py (moteur seul, sans interface) : ne pas modifier ici\n' + c
    open(os.path.join(dst, 'PluginProcessor.cpp'), 'w', encoding='utf-8').write(c)
    print('ok', name, ':', ', '.join(sorted(keep)))
