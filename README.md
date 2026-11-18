# MasterMix — NINE HANDS | DSP

Suite de mastering VST3 (Windows et macOS) : toute la chaîne d'un studio de mastering dans une seule fenêtre, avec un assistant qui écoute le mix et propose des réglages adaptés à ce mix précis.

<p align="center">
  <a href="https://github.com/Nine-Hands-Dsp/MasterMix/releases/latest/download/MasterMix-VST3-Windows.zip"><img alt="Télécharger pour Windows" src="https://img.shields.io/badge/%E2%AC%87%20T%C3%A9l%C3%A9charger-Windows-0078D6?style=for-the-badge"></a>
  <a href="https://github.com/Nine-Hands-Dsp/MasterMix/releases/latest/download/MasterMix-VST3-macOS.zip"><img alt="Télécharger pour macOS" src="https://img.shields.io/badge/%E2%AC%87%20T%C3%A9l%C3%A9charger-macOS-111111?style=for-the-badge&logo=apple&logoColor=white"></a>
  <br>
  <a href="https://github.com/Nine-Hands-Dsp/MasterMix/releases/latest/download/MasterMix-Notice.pdf"><img alt="Télécharger la notice (PDF)" src="https://img.shields.io/badge/%F0%9F%93%96%20Notice-PDF-919496?style=for-the-badge"></a>
  <br>
  <a href="https://github.com/Nine-Hands-Dsp/MasterMix/releases/latest"><img alt="Dernière version" src="https://img.shields.io/github/v/release/Nine-Hands-Dsp/MasterMix?label=derni%C3%A8re%20version&color=a78bfa"></a>
</p>

## La chaîne

ENTRÉE → [CONSOLE · EQ · COMP · MULTI · STÉRÉO · BANDE] (ordre réglable par glisser-déposer) → LIMITEUR → SORTIE

| Module | Moteur | Dans l'esprit de |
|---|---|---|
| Entrée | gain, polarité L / R, balance | — |
| Console | **PreMix** (même code audio) : Tube, Transistor, Op-Amp, Neve VR Legend, SSL 4000 G, Digital, gain automatique | consoles de transfert de mastering |
| EQ | **QMix** (même code audio) : 24 bandes, phase linéaire, minimale ou analogique (Précision, SSL 4000 G, Neve VR), bandes Mid / Side, bandes dynamiques + plateaux **Baxandall** (Tonalité, Air) à phase cohérente | Weiss EQ1, Maselec MEA-2, Dangerous BAX |
| Comp | étage 1 **opto** (CompMix, cellule T4) ou **Vari-Mu à lampes** (taux qui monte avec le niveau, retours 0.2 à 8 s), puis **VCA discret** à crans (1.2:1 à 20:1, retour Dual), puis **transformateur de sortie** Nickel / Iron / Steel | Shadow Hills Mastering Compressor, Manley Variable Mu |
| Multi | **CompMix** multibande 4 bandes (phase minimale ou linéaire) | Maselec MLA-4, Weiss DS1 |
| Stéréo | largeur M/S, basses en mono par **égaliseur elliptique** 12 ou 24 dB/oct | égaliseurs elliptiques de gravure |
| Bande | magnétophone 1/2" à 15 ou 30 ips : bosse de tête, pré / désaccentuation, saturation douce | ATR-102 |
| Limiteur | **LMix** (même code audio) : true peak garanti, 8 styles, suréchantillonnage jusqu'à 32x, écrêteur doux | Pro-L 2, Weiss |
| Sortie | dither TPDF 16 / 24 bits avec mise en forme du bruit | — |

Les étages non linéaires propres à MasterMix (VCA, Vari-Mu, transformateurs, bande) tournent en suréchantillonnage 4x à phase linéaire. La latence est compensée partout (bypass, delta, gain match).

## Assistant de mastering

Aucun preset, aucune courbe de genre : l'assistant écoute **ce** mix (pendant la lecture) et explique ce qu'il entend, comme un ingénieur de mastering, avec des réglages applicables d'un clic.

- **Équilibre tonal** : spectre moyen Mid + Side en 1/6 d'octave comparé à sa propre tendance ; sub, grave, bas médium, médium, présence, sibilances et air ; pente globale (mix sombre ou brillant) ; résonances étroites.
- **Dynamique** : sonie intégrée, PLR, LRA, transitoires, écart de niveau par bande (grave irrégulier), sibilances qui sautent par moments.
- **Stéréo** : corrélation et Side dans le grave, risque de phase, image trop étroite.
- **Santé du fichier** : écrêtage déjà présent, marge, composante continue.
- **Volume final** : le limiteur est rejoué sur tout le morceau pour trouver le gain le plus fort dont le travail reste inaudible, réparti entre compression lente, limiteur et écrêteur, plafond -1 dBTP.
- **Contrôler le master** : seconde écoute après traitement (réduction de gain du limiteur, PLR, true peak, attaques et grave tassés, équilibre tonal déplacé) avec les corrections.
- **Référence comparée** : la référence est analysée comme un mix, son spectre se superpose à celui du master, avec des pistes chiffrées pour s'en rapprocher.
- **Mode album** : chaque titre (dans son propre MasterMix) s'ajoute à un album partagé ; sonie et couleur s'alignent sur les autres titres.
- **Annuler et historique** : chaque application, passage A / B ou preset mémorise l'état complet ; retour en arrière à tout moment.
- **Fiche de master en PDF** : n° de fiche, titre, artiste, album, label et ingénieur saisis avant l'enregistrement ; mesures avant / après, spectre, suggestions appliquées ou non, journal, tous les réglages retenus et zones de signature ; le PDF contient aussi la sauvegarde du mastering, rechargeable en entier ou module par module.

## Écoute

Gain match (comparer à volume égal), Delta (n'entendre que ce que MasterMix change), Mono, Side, L, R, morceau de **référence** joué à volume égal, comparaisons **A / B** de tous les réglages, **Solo** d'un module ou d'une bande d'EQ (Mid, Side, L, R), écoute **codec** simulée (MP3 128, AAC 256) avec le true peak après codec, mesures EBU R128 (intégré, court terme, momentané, LRA, true peak, PLR), corrélation et goniomètre.

## Installation

Les boutons ci-dessus téléchargent toujours la dernière version.

- **Windows** : décompresser et copier `MasterMix.vst3` dans `C:\Program Files\Common Files\VST3`.
- **macOS** : décompresser et copier `MasterMix.vst3` dans `~/Library/Audio/Plug-Ins/VST3` (signé ad hoc ; au premier lancement, autoriser si besoin dans Réglages Système > Confidentialité et sécurité).

Dans Reaper, le plugin apparaît sous le nom **MasterMix (NINE HANDS | DSP)**. Placez-le seul sur la piste master (ou sur la piste du mix à masteriser).

## Compilation

JUCE 8.0.15 (récupéré par CMake) :

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Les moteurs de QMix, LMix, CompMix et PreMix sont copiés dans `engines/` par `tools/import_engines.py` (processeur seul, sans interface). `tools/render` compile MasterMix sous Linux, vérifie l'alignement de la latence, mesure la distorsion des étages, déroule une analyse complète sur un mix de test et exporte des captures de l'interface.
