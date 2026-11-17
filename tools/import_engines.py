#!/usr/bin/env python3
"""Importe les moteurs audio des plugins NINE HANDS | DSP dans engines/ (sans leur interface).

Usage : python3 tools/import_engines.py <dossier contenant qmix, LMix, CompMix, PreMix>

Seuls le processeur et ses fichiers DSP sont copiés ; l'éditeur, le point d'entrée du plugin
(createPluginFilter) et l'inclusion de PluginEditor.h sont retirés : MasterMix pilote ces
processeurs comme des étages internes, avec exactement le même code audio que les plugins seuls.
"""
import os, re, sys, shutil

SRC = sys.argv[1] if len(sys.argv) > 1 else '..'
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ENGINES = {
    'qmix':    ('qmix',    'QmixProcessor',    ['EqMath.h', 'ConsoleColour.h']),
    'lmix':    ('LMix',    'LmixProcessor',    ['LimiterDsp.h']),
    'compmix': ('CompMix', 'CompMixProcessor', ['OptoDsp.h']),
    'premix':  ('PreMix',  'PreMixProcessor',  ['ConsoleDsp.h']),
}
for name, (folder, cls, extra) in ENGINES.items():
    src = os.path.join(SRC, folder); dst = os.path.join(ROOT, 'engines', name)
    os.makedirs(dst, exist_ok=True)
    for f in extra:
        shutil.copy(os.path.join(src, f), os.path.join(dst, f))
    h = open(os.path.join(src, 'PluginProcessor.h'), encoding='utf-8').read()
    h = h.replace('bool hasEditor() const override { return true; }', 'bool hasEditor() const override { return false; }')
    h = '// Copie importée par tools/import_engines.py (moteur seul, sans interface) : ne pas modifier ici\n' + h
    open(os.path.join(dst, 'PluginProcessor.h'), 'w', encoding='utf-8').write(h)
    c = open(os.path.join(src, 'PluginProcessor.cpp'), encoding='utf-8').read()
    c = c.replace('#include "PluginEditor.h"', '#include "PluginProcessor.h"')
    c = re.sub(r'AudioProcessorEditor\* ' + cls + r'::createEditor\(\)\s*\{[^}]*\}',
               'AudioProcessorEditor* ' + cls + '::createEditor() { return nullptr; }', c)
    c = re.sub(r'AudioProcessor\* JUCE_CALLTYPE createPluginFilter\(\)\s*\{[^}]*\}', '', c)
    c = '// Copie importée par tools/import_engines.py (moteur seul, sans interface) : ne pas modifier ici\n' + c
    open(os.path.join(dst, 'PluginProcessor.cpp'), 'w', encoding='utf-8').write(c)
    print('ok', name)
