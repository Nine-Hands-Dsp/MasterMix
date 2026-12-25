# MasterMix (NINE HANDS | DSP) - notice PDF en français, illustrée avec le rendu réel du plugin (tools/render).
# Usage : python3 tools/manual.py <dossier des captures (sortie de tools/render)> <fichier PDF de sortie>
import os, sys, re, subprocess
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from reportlab.lib.pagesizes import A4
from reportlab.lib.units import mm
from reportlab.lib import colors
from reportlab.lib.styles import ParagraphStyle
from reportlab.platypus import (BaseDocTemplate, PageTemplate, NextPageTemplate, Frame, Paragraph, Spacer, Image as RLImage,
                                Table, TableStyle, PageBreak, KeepTogether, CondPageBreak)
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SHOTS = sys.argv[1]
OUT = sys.argv[2]
VERSION = re.search(r"project\(MasterMix VERSION ([0-9.]+)\)", open(os.path.join(ROOT, "CMakeLists.txt")).read()).group(1)
TMP = os.path.join(os.path.dirname(os.path.abspath(OUT)), "notice_tmp")
os.makedirs(TMP, exist_ok=True)

FONTS = os.path.join(ROOT, "fonts"); FONTS2 = os.path.join(ROOT, "tools", "fonts_notice")
for n, f, d in (("Pop", "Poppins-Regular", FONTS), ("PopL", "Poppins-Light", FONTS2), ("PopM", "Poppins-Medium", FONTS), ("PopB", "Poppins-Bold", FONTS),
                ("Title", "BarlowCondensed-ExtraBold", FONTS2)):
    pdfmetrics.registerFont(TTFont(n, os.path.join(d, f + ".ttf")))

ACC = colors.HexColor("#8B6FE8"); ACC_L = colors.HexColor("#A78BFA")        # violet d'accent de MasterMix (thème Graphite)
DARK = colors.HexColor("#1A1C22"); GREY = colors.HexColor("#646B76"); LIGHT = colors.HexColor("#F1EDFD")
LOGO_PNG = os.path.join(TMP, "nine_hands_logo_blanc.png")
subprocess.run(["rsvg-convert", "-w", "1200", os.path.join(ROOT, "logo", "NineHandsLogoWhite.svg"), "-o", LOGO_PNG], check=True)

def shot(m): return Image.open(os.path.join(SHOTS, "mm_1600_%d.png" % m)).convert("RGB")
IN, CON, EQ, COMP, MULTI, ST, SAT, LIM, OUTM, ANA = 0, 1, 2, 3, 4, 5, 6, 7, 8, 9
src = shot(EQ)
k = src.width / 960.0                                  # repère de l'interface : 960 x 540 unités (taille 60 %)

# ---------- capture annotée ----------
marks = [(1, 372, 23), (2, 742, 23), (3, 834, 38), (4, 912, 23), (5, 40, 62), (6, 330, 62), (7, 20, 124), (8, 790, 124),
         (9, 790, 290), (10, 22, 398), (11, 194, 398), (12, 194, 509), (13, 780, 398)]
ann = src.copy(); dr = ImageDraw.Draw(ann)
fnt = ImageFont.truetype(os.path.join(FONTS, "Poppins-Bold.ttf"), 22)
for n, x, y in marks:
    cx, cy, r = x * k, y * k, 17
    dr.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(255, 255, 255), outline=(139, 111, 232), width=4)
    dr.text((cx, cy + 1), str(n), font=fnt, fill=(70, 40, 160), anchor="mm")
annotated = os.path.join(TMP, "annotated.png"); ann.save(annotated)

def crop_u(im, box, name):
    p = os.path.join(TMP, name); im.crop(tuple(int(v * k) for v in box)).save(p); return p
SCREEN = (10, 110, 760, 372)
pages = {m: crop_u(shot(m), SCREEN, "page_%d.png" % m) for m in (IN, CON, EQ, COMP, MULTI, ST, SAT, LIM, OUTM, ANA)}
chainp = crop_u(src, (10, 46, 950, 102), "chain.png")
macrosp = crop_u(src, (183, 380, 760, 530), "macros.png")
metersp = crop_u(src, (768, 110, 950, 372), "meters.png")
_ref = Image.open(os.path.join(SHOTS, "mm_1600_ref.png")).convert("RGB"); _alb = Image.open(os.path.join(SHOTS, "mm_1600_album.png")).convert("RGB")
refp = crop_u(_ref, SCREEN, "page_ref.png")
albp = crop_u(_alb, (10, 110, 450, 372), "page_album.png")
ecoutep = crop_u(_alb, (183, 492, 760, 530), "ecoute.png")
infop = crop_u(Image.open(os.path.join(SHOTS, "mm_1600_info.png")).convert("RGB"), (250, 94, 710, 446), "fiche.png")

# ---------- couverture : fenêtre détourée (coins arrondis) sur fond noir, reflet au sol, halo violet très doux ----------
cov = shot(ANA)
cutw, cuth = cov.size
rmask = Image.new("L", cov.size, 0); ImageDraw.Draw(rmask).rounded_rectangle((0, 0, cutw - 1, cuth - 1), radius=int(16 * k), fill=255)
cut = Image.new("RGBA", cov.size, (0, 0, 0, 0)); cut.paste(cov, (0, 0), rmask)
cw, ch = cut.size
pad = int(cw * 0.10)
canvas = Image.new("RGBA", (cw + 2 * pad, int(ch * 1.30) + pad), (0, 0, 0, 255))
yy, xx = np.mgrid[0:canvas.height, 0:canvas.width].astype(np.float64)
gcx, gcy = canvas.width / 2, pad + ch * 0.45
glow = np.exp(-(((xx - gcx) / (cw * 0.52)) ** 2 + ((yy - gcy) / (ch * 0.48)) ** 2)) * 34
edge = np.clip(np.minimum.reduce([xx, canvas.width - 1 - xx, yy, canvas.height - 1 - yy]) / (pad * 0.9), 0, 1)
glow *= edge ** 2
halo = np.dstack([glow * 0.65, glow * 0.55, glow * 1.0, np.full_like(glow, 255)]).astype(np.uint8)
canvas = Image.alpha_composite(canvas, Image.fromarray(halo, "RGBA"))
refl = cut.transpose(Image.FLIP_TOP_BOTTOM)
ra = np.array(refl).astype(np.float64)
fade = np.clip(1 - np.arange(refl.height) / (refl.height * 0.22), 0, 1) ** 1.6 * 0.22
ra[..., 3] *= fade[:, None]
canvas.alpha_composite(Image.fromarray(ra.astype(np.uint8), "RGBA"), (pad, pad + ch + 6))
canvas.alpha_composite(cut, (pad, pad))
canvas = canvas.crop((0, 0, canvas.width, pad + int(ch * 1.20)))
cover = os.path.join(TMP, "cover_cutout.png"); canvas.convert("RGB").save(cover)
COVER_PAD, COVER_CW, COVER_CH = pad, cw, ch

def img(path, width):
    im = Image.open(path); h = width * im.height / im.width
    return RLImage(path, width=width, height=h)

st = {
    "h1": ParagraphStyle("h1", fontName="PopB", fontSize=20, leading=24, textColor=ACC, spaceAfter=8, spaceBefore=4, keepWithNext=1),
    "h2": ParagraphStyle("h2", fontName="PopM", fontSize=13, leading=17, textColor=DARK, spaceAfter=4, spaceBefore=10, keepWithNext=1),
    "h3": ParagraphStyle("h3", fontName="PopM", fontSize=10.6, leading=14, textColor=ACC, spaceAfter=3, spaceBefore=8, keepWithNext=1),
    "p": ParagraphStyle("p", fontName="Pop", fontSize=9.6, leading=14, textColor=DARK, spaceAfter=5),
    "small": ParagraphStyle("small", fontName="Pop", fontSize=8.2, leading=11.5, textColor=GREY, spaceAfter=6),
    "cell": ParagraphStyle("cell", fontName="Pop", fontSize=8.4, leading=11, textColor=DARK),
    "cellb": ParagraphStyle("cellb", fontName="PopM", fontSize=8.4, leading=11, textColor=DARK),
}
def P(t, s="p"): return Paragraph(t, st[s])
def bullets(items): return [P("&bull;&nbsp;&nbsp;" + i) for i in items]
def table(rows, widths, header=True):
    data = [[P(c, "cellb" if (header and r == 0) else "cell") for c in row] for r, row in enumerate(rows)]
    t = Table(data, colWidths=widths, repeatRows=1 if header else 0)
    style = [("VALIGN", (0, 0), (-1, -1), "TOP"), ("LINEBELOW", (0, 0), (-1, -1), 0.3, colors.HexColor("#E2DDF2")),
             ("TOPPADDING", (0, 0), (-1, -1), 3), ("BOTTOMPADDING", (0, 0), (-1, -1), 3)]
    if header: style += [("BACKGROUND", (0, 0), (-1, 0), LIGHT), ("LINEBELOW", (0, 0), (-1, 0), 0.8, ACC)]
    t.setStyle(TableStyle(style)); return t
TITLES = {0: "Entrée", 1: "Console (PreMix)", 2: "EQ (QMix + Baxandall)", 3: "Comp", 4: "Multi (CompMix multibande)", 5: "Stéréo", 6: "Bande", 7: "Limiteur (LMix)", 8: "Sortie"}
def page(m, caption):
    items = ([P(TITLES[m], "h2")] if m in TITLES else []) + [img(pages[m], W), P(caption, "small")]
    return KeepTogether(items)

W = A4[0] - 36 * mm
f = [NextPageTemplate("p"), Spacer(1, 1), PageBreak()]

# ---------- 1. Présentation ----------
f.append(P("1. Présentation", "h1"))
f += [P("<b>MasterMix</b> réunit dans une seule fenêtre ce qu'on trouve dans la chaîne d'un studio de mastering : une console de transfert, un égaliseur de précision, des compresseurs de mastering (optique, Vari-Mu à lampes, VCA discret), des transformateurs de sortie, un compresseur multibande, un imageur stéréo, un magnétophone à bande, un limiteur true peak et le dither, avec les mesures de sonie et les outils d'écoute d'une cabine de mastering."),
      P("Les modules reprennent les moteurs audio des plugins NINE HANDS | DSP (<b>PreMix</b>, <b>QMix</b>, <b>CompMix</b>, <b>LMix</b>), avec exactement le même code, et y ajoutent des étages écrits pour MasterMix sur le modèle du matériel des studios de mastering :")]
f += bullets(["<b>Compresseur de mastering à deux étages</b> : deux étages en série, un optique puis un VCA discret, et trois transformateurs de sortie Nickel, Iron et Steel (du plus clair au plus coloré).",
              "<b>Vari-Mu</b> : compression à lampes dont le taux monte avec le niveau, attaques et retours à crans.",
              "<b>Égaliseur de mastering</b> : égalisation de précision en phase linéaire, bandes Mid / Side ; plateaux Baxandall à phase cohérente (Tonalité, Air).",
              "<b>Égaliseurs elliptiques de gravure</b> : les basses ramenées au centre sous une fréquence choisie.",
              "<b>Magnétophone de mastering 1/2 pouce</b> à 15 ou 30 ips : bosse de tête et compression douce de la bande."])
f.append(P("Et surtout, un <b>assistant de mastering</b> qui écoute le mix et dit ce qu'il entend, comme un ingénieur de mastering, avec les réglages à appliquer (section 4). Il n'y a ni preset de genre ni courbe cible : chaque conseil vient de l'analyse de votre mix."))

# ---------- 2. Installation ----------
f.append(P("2. Installation", "h1"))
f.append(P("Windows", "h2"))
f.append(P("Téléchargez <b>MasterMix-VST3-Windows.zip</b>, décompressez-le et copiez le dossier <b>MasterMix.vst3</b> dans <b>C:\\Program Files\\Common Files\\VST3</b>."))
f.append(P("macOS", "h2"))
f.append(P("Téléchargez <b>MasterMix-VST3-macOS.zip</b>, décompressez-le et copiez <b>MasterMix.vst3</b> dans <b>~/Library/Audio/Plug-Ins/VST3</b> (binaire universel Apple Silicon et Intel). Le plugin est signé ad hoc : au premier lancement, autorisez-le si besoin dans Réglages Système &gt; Confidentialité et sécurité."))
f.append(P("Dans Reaper", "h2"))
f.append(P("Options &gt; Preferences &gt; Plug-ins &gt; VST : <b>Re-scan</b>. MasterMix apparaît sous le nom <b>MasterMix (NINE HANDS | DSP)</b>. Placez-le seul sur la piste master, ou sur la piste où vous avez importé le mixage stéréo à masteriser. Il annonce sa latence au DAW, qui la compense."))
f.append(PageBreak())

# ---------- 3. Vue d'ensemble ----------
f.append(P("3. Vue d'ensemble", "h1"))
f.append(img(annotated, W)); f.append(Spacer(1, 3 * mm))
f.append(table([["N°", "Élément", "Rôle"],
      ["1", "Barre de presets", "Flèches : preset précédent / suivant ; clic sur le nom : Neutre, Save preset, Load preset. Devient la ligne d'état pendant un réglage (section 9)."],
      ["2", "Latence", "Latence totale annoncée au DAW (elle dépend surtout de la phase linéaire de l'EQ et du suréchantillonnage du limiteur)."],
      ["3", "A / B", "Deux jeux de réglages complets : on passe de l'un à l'autre pour comparer deux masters."],
      ["4", "Power", "Allume ou contourne MasterMix, en fondu ; le son contourné reste retardé de la latence."],
      ["5", "Assistant", "Analyse du mix et suggestions (section 4)."],
      ["6", "Chaîne des modules", "Un clic affiche le module ; le voyant l'allume ou le coupe ; glisser un module entre CONSOLE et SAT change l'ordre de la chaîne (section 5)."],
      ["7", "Écran du module", "Courbes, mesures et tous les réglages du module choisi (sections 6 et 7)."],
      ["8", "LOUDNESS", "Sonie intégrée, court terme, momentanée, true peak, LRA, PLR ; CIBLE : repère d'affichage (section 8)."],
      ["9", "Image stéréo", "Goniomètre, corrélation, rapport Side / Mid."],
      ["10", "ENTRÉE", "Gain d'entrée, inversion de polarité gauche / droite, écoute mono."],
      ["11", "MACROS", "Les 8 réglages les plus utiles de la chaîne, regroupés (section 5)."],
      ["12", "ÉCOUTE", "Gain Match, Delta, Side, L, R, morceau de référence (section 8)."],
      ["13", "SORTIE", "Plafond, true peak, dither 16 ou 24 bits."]],
      [9 * mm, 32 * mm, W - 41 * mm]))
f.append(PageBreak())

# ---------- 4. Assistant ----------
f.append(P("4. L'assistant de mastering", "h1"))
f.append(page(ANA, "L'assistant après une analyse : spectre moyen du mix (blanc), sa tendance (pointillés), le Side (vert), les zones qui dépassent (rouge) ou manquent (bleu), les mesures, et les suggestions."))
f.append(P("Comment s'en servir", "h2"))
f += bullets(["Cliquez sur la tuile <b>Assistant</b>, puis sur <b>Analyser le mix</b>, et lancez la lecture du morceau, idéalement en entier (au moins 10 secondes ; les passages les plus forts comptent le plus). Le mix est mesuré à l'<b>entrée</b> de MasterMix, avant tout traitement.",
              "Cliquez sur <b>Terminer l'écoute</b>. Les suggestions apparaissent, les plus importantes en premier (point rouge : important, orange : conseillé, bleu : à essayer).",
              "<b>Appliquer</b> règle les modules concernés ; <b>Tout appliquer</b> applique tout, sauf ce qui se valide à l'oreille (résonances étroites, recentrage gauche / droite), et finit par le plan de volume. Un <b>clic</b> sur une suggestion la déplie pour lire tout son texte (repère « suite ▾ »), un <b>double-clic</b> ouvre le module concerné. Les suggestions suivent l'ordre d'une séance, indiqué sur chaque carte : fichier, équilibre, stéréo, dynamique, couleur, volume en dernier. La première carte est le <b>diagnostic</b> : caractère du mix, nombre de corrections, instant du passage le plus fort de l'écoute, et, s'il y a lieu, une carte « À reprendre au mixage » pour ce que le mastering compense sans réparer (écrêtages, mix déjà limité, grave très en retrait, phase, sibilances très fortes). Le bouton <b>100 %</b> règle le <b>dosage</b> des corrections à venir (50, 75, 100 ou 125 %) : force des EQ, de la glue, de la couleur et de la largeur ; le fichier et le volume ne sont pas dosés.",
              "Réécoutez, puis cliquez sur <b>Contrôler le master</b> et rejouez le morceau : cette seconde écoute porte sur la <b>sortie</b> et vérifie le travail du limiteur, la sonie obtenue, les crêtes true peak, le grave et les aigus. Appliquez ses corrections. Recommencez si besoin."])
f.append(P("Ce que l'assistant écoute Le contrôle commence par un <b>bilan des corrections</b> : chaque correction appliquée après l'analyse du mix est remesurée sur le master (tenue, améliorée, inchangée, allée trop loin ; double-clic sur la carte pour le détail, mesure par mesure). Une zone du spectre qui n'a pas tenu reçoit une <b>retouche</b> de 1,5 dB au plus : appliquez, puis relancez le contrôle.", "h2"))
f.append(table([["Domaine", "Mesure", "Ce qu'il en tire"],
                ["Équilibre tonal", "Spectre moyen Mid + Side en 1/6 d'octave, comparé à sa propre tendance (droite en dB par octave sur le cœur du spectre, 200 Hz - 8 kHz, que les corrections du grave et de l'aigu ne déplacent pas) ; l'infra-grave et l'air sont jugés par rapport à la pente locale du mix", "Sub trop chargé, grave qui bourdonne ou en retrait, bas médium boueux, médium « carton », présence agressive ou absente, air ; mix sombre ou brillant selon la pente"],
                ["Résonances", "Pics étroits au-dessus du spectre voisin (1/24 d'octave contre 1/2 octave), 150 Hz à 6 kHz", "Encoche fine, à confirmer à l'oreille (une note tenue peut créer un pic)"],
                ["Sibilances", "Énergie 5 - 9 kHz qui saute par moments par rapport à 1 - 4 kHz", "Bande dynamique de l'EQ qui ne descend que sur les pointes"],
                ["Dynamique", "Sonie intégrée, PLR, LRA, indice de transitoires, écart de niveau par bande", "Compression lente (Vari-Mu), VCA pour canaliser les crêtes de batterie, multibande si le grave est irrégulier"],
                ["Stéréo", "Corrélation et Side sous 120 Hz, corrélation globale, niveau comparé des canaux gauche et droit, niveau perdu à l'écoute en mono", "Basses en mono (filtre elliptique), risque de phase, image à élargir ou à resserrer, mix qui penche d'un côté, master qui « fond » en mono"],
                ["Santé", "Écrêtage déjà présent, marge true peak, composante continue, durée écoutée", "Baisser l'entrée, filtre DC, analyse à refaire sur le titre entier si elle a duré moins de 45 s"],
                ["Volume", "Enveloppe du morceau entier (crêtes et sonie pondérée K par blocs de 2,5 ms), densité, transitoires", "Limiteur rejoué sur tout le morceau : sonie finale atteignable sans écrasement audible, style de limiteur, écrêtage doux"],
                ["Couleur", "Rondeur ou clarté du mix", "Console et transformateur adaptés, ou une touche de bande"]],
               [24 * mm, 66 * mm, W - 90 * mm]))
f.append(P("Le volume final", "h2"))
f.append(P("L'assistant ne vise pas une norme : il <b>rejoue le limiteur sur tout le morceau</b> écouté et cherche le gain le plus fort pour lequel son travail reste inaudible. Pour un mix aux attaques franches : 2,5 dB de réduction moyenne au plus, 7 dB sur les 1 % de passages les plus sollicités. Pour un mix dense, où la réduction est continue et s'entend comme un écrasement : 1,8 et 5 dB. Dans tous les cas, au moins 7 dB d'écart entre les crêtes et la sonie. Avec un plafond de −1 dBTP, le master sort aussi fort que le morceau le permet, fort comme les sorties actuelles, sans distorsion audible. Le gain du limiteur est calculé au moment d'appliquer, d'après ce que la chaîne réglée à cet instant (EQ, compression) ajoute ou retire ; avec <b>Tout appliquer</b>, il est posé en dernier. Le contrôle du master ajuste ensuite : il redonne de l'attaque si les transitoires se sont tassées, baisse le gain si le limiteur dépasse 4,5 dB de réduction moyenne ou si le PLR passe sous 6,5 dB, le monte s'il reste de la marge, et retouche l'équilibre tonal que le mono du grave, la saturation ou le limiteur ont déplacé."))
f.append(P("<b>Le plan suit la chaîne.</b> Au moment d'appliquer le volume final, l'assistant rejoue le limiteur <b>derrière la chaîne telle qu'elle est réglée</b> : gain de l'EQ, de la tonalité, de l'imageur, couleur du transformateur et de la bande, travail du Vari-Mu et du VCA rejoué bloc par bloc sur le morceau, et un modèle du limiteur à deux enveloppes propre au style choisi. La sonie annoncée est celle que le master atteint (écart mesuré : 0 à 0,7 dB selon le mix). Appliquez donc le plan de volume en dernier ; <b>Tout appliquer</b> le fait de lui-même."))
f.append(P("<b>Sur les plateformes.</b> Après « Contrôler le master », une ligne d'information dit de combien les services d'écoute baisseront ou remonteront le master (−14 LUFS pour Spotify, YouTube, Tidal et Amazon Music, −16 LUFS pour Apple Music, valeurs observées fin 2026). Ce n'est pas une cible : c'est ce qui arrivera au fichier, pour décider en connaissance de cause."))
f.append(P("Les règles de l'assistant sont des repères d'écoute éprouvés, pas des mesures absolues : gardez toujours le dernier mot à l'oreille, en comparant avec <b>Gain Match</b> et un morceau de <b>référence</b>.", "small"))

f.append(P("Les outils de séance", "h2"))
f.append(P("<b>Livraison.</b> Le bouton <b>Streaming ▾</b> de l'assistant choisit la destination du master et règle ce qu'elle impose : <b>Streaming et fichiers</b> (plafond −1 dBTP, 24 bits), <b>CD</b> (plafond −0,3 dBTP, dither 16 bits), <b>Vinyle</b> (pré-master : grave mono sous 150 Hz, au moins 9 dB de marge crête / sonie, sibilances et extrême aigu surveillés). Ce n'est pas une cible de sonie : le plan de volume reste celui du morceau, avec le plafond et la marge de la destination."))
f.append(P("<b>Contrôle qualité avant livraison.</b> Après « Contrôler le master », une ligne résume les points conformes ; <b>Rapport ▾ &gt; Contrôle qualité avant livraison</b> détaille ceux à revoir : crêtes true peak, crêtes après codec, écrêtage, marge crête / sonie, travail du limiteur, écoute en mono, grave centré, balance, composante continue, dither, limiteur true peak, durée contrôlée, écoutes de contrôle. La fiche PDF reprend toute la liste (conforme, à vérifier, à corriger)."))
f.append(P("<b>Avant / Après.</b> Ce bouton fait entendre les réglages d'avant la dernière action mémorisée (suggestion appliquée, Tout appliquer, livraison, preset), puis revient aux réglages actuels au second clic. Rien n'est perdu : toute modification, ou l'enregistrement du projet, repart des réglages actuels. Avec <b>Gain Match</b>, la comparaison se fait à volume égal."))
f.append(P("<b>Courbe de correspondance.</b> <b>Référence ▾ &gt; Rapprocher le master de la référence</b> compare les deux spectres (calés entre 200 Hz et 8 kHz, lissés sur une octave) et propose une inclinaison de la tonalité et jusqu'à cinq cloches larges, pour 60 % du chemin et 3 dB par bande au plus. L'écart moyen est affiché avant et après ; relancez le contrôle du master puis le rapprochement pour affiner."))
f.append(P("<b>Gain Match par module.</b> Quand <b>Gain Match</b> est allumé, un module que l'on coupe garde le niveau qu'il donnait (sonie mesurée avant et après lui) : on juge sa couleur, pas son volume. Comme les autres écoutes, c'est ignoré à l'export hors temps réel."))
f.append(P("Quatre boutons en haut de l'assistant accompagnent la séance : <b>Annuler</b>, <b>Référence</b>, <b>Album</b> et <b>Rapport</b>."))
f.append(P("Annuler et historique des réglages", "h3"))
f.append(P("Chaque application d'une suggestion (ou de <b>Tout appliquer</b>), chaque passage A / B et chaque chargement de preset mémorise d'abord l'état complet de MasterMix : tous les modules, les bandes de l'EQ et les moteurs. <b>Annuler</b> revient à l'état d'avant la dernière action, autant de fois que nécessaire, et remet les suggestions concernées en « non appliquées ». Clic droit sur le fond &gt; <b>Historique des réglages</b> : les 40 derniers états, avec l'heure, pour revenir à n'importe lequel (l'état quitté est mémorisé à son tour) ; <b>Mémoriser l'état actuel</b> ajoute un repère à la main. L'historique dure le temps de la séance."))
f.append(KeepTogether([P("Référence comparée", "h3"), img(refp, W),
    P("Le morceau de référence chargé (Référence &gt; Charger une référence…, ou le bouton de la zone Écoute) est analysé en arrière-plan, comme un mix : son spectre moyen se superpose en <b>orange</b> à celui du mix ou du master, calé sur le même niveau moyen entre 200 Hz et 8 kHz, et ses mesures s'affichent sous celles du morceau (« réf. »). <b>Rapprocher le master de la référence</b> ajoute en tête de liste des pistes chiffrées : pente du spectre (plateau Baxandall), grave, bas médium, présence, air (la moitié de l'écart seulement, le reste se juge à l'oreille), largeur de l'image et, après « Contrôler le master », sonie (sans descendre sous 6,5 dB de PLR). La référence doit durer au moins 10 secondes.", "small")]))
f.append(KeepTogether([P("Mode album", "h3"), img(albp, W * 0.62),
    P("Chaque titre d'un album a son propre MasterMix. Dans chacun : réglez le master, lancez <b>Contrôler le master</b>, puis <b>Album &gt; Ajouter ce titre</b>. Tous les titres sont écrits dans un même fichier (Documents/Nine Hands DSP/MasterMix Albums/&lt;nom de l'album&gt;.json), partagé entre les instances : la vue album affiche pour chaque titre la sonie, l'<b>écart</b> à la médiane de l'album (orange au-delà de 1 LU), le PLR, la pente du spectre, le grave et l'air ; le titre en cours est surligné. <b>Aligner ce titre sur l'album</b> propose de régler le limiteur sur la sonie médiane des autres titres (un titre calme peut rester 1 à 3 LU en dessous : l'assistant le signale), d'incliner la tonalité vers la pente moyenne et de rapprocher le grave et l'air. <b>Nouvel album…</b> et <b>Changer d'album</b> choisissent le fichier ; le nom de l'album et l'identité du titre sont enregistrés avec le projet. Le nom du titre est celui de la piste du DAW quand il le transmet.", "small")]))
f.append(P("Fiche de master et sauvegarde du mastering", "h3"))
f.append(P("<b>Rapport &gt; Enregistrer le rapport (PDF)…</b> ouvre d'abord la fenêtre <b>Fiche de master</b> : n° de fiche (rempli avec la date et l'heure, modifiable), titre, artiste, album, label et ingénieur de mastering. Le titre et l'album sont pré-remplis ; l'artiste et le label sont gardés dans le projet ; le nom de l'ingénieur est gardé pour toutes les fiches suivantes. <b>Enregistrer le PDF…</b> (ou Entrée) ouvre ensuite la fenêtre « Enregistrer sous » du système (par défaut Documents/Nine Hands DSP/MasterMix Rapports, nom du titre, date et heure). Le PDF A4 est écrit par MasterMix lui-même, sans navigateur ni connexion, sous forme de fiche de master encadrée : page 1 avec les informations de la fiche, la synthèse mix / master / référence (sonie, true peak, PLR, LRA), le spectre moyen superposé (mix en vert, master en bleu, référence en orange pointillé), l'équilibre par zone (rouge : excès, violet : manque) et deux zones de signature (ingénieur, artiste / label) avec les noms imprimés. Pages suivantes, sections numérotées : mesures détaillées, suggestions de l'analyse du mix, du contrôle du master, de la référence et de l'album, chacune cochée et marquée « Appliquée » (vert) ou « Non appliquée » (rouge) ; puis la chaîne, les bandes de l'EQ, les moteurs, le journal de la séance (heure de chaque application ou annulation) et tous les réglages retenus."))
f.append(img(infop, W * 0.55))
f.append(P("Le PDF est aussi une <b>sauvegarde du mastering</b> : il contient, en pièce jointe, tous les réglages (les deux réglages A et B, l'ordre de la chaîne, les bandes de l'EQ, les moteurs, le nom de l'album et l'emplacement de la référence). <b>Rapport &gt; Charger un master (PDF)…</b>, ou un glisser-déposer du PDF sur la fenêtre, ouvre le choix de ce qu'il faut remettre : <b>Tout remettre</b>, ou seulement les éléments cochés (Entrée, Console, EQ et tonalité, Compression, Multibande, Stéréo, Bande, Limiteur, Ordre de la chaîne, Réglages A et B, Référence, Album), par exemple pour reprendre la couleur d'un master sur un autre titre sans toucher au limiteur. L'état d'avant est mémorisé : <b>Annuler</b> revient en arrière. Un PDF qui ne vient pas de MasterMix est refusé."))

# ---------- 5. Chaîne et macros ----------
f.append(P("5. La chaîne et les macros", "h1"))
f.append(img(chainp, W)); f.append(Spacer(1, 2 * mm))
f.append(P("Le signal traverse ENTRÉE, puis les six modules CONSOLE, EQ, COMP, MULTI, STÉRÉO et SAT dans l'ordre affiché, puis le LIMITEUR et la SORTIE. <b>Glissez une tuile</b> pour changer l'ordre (par exemple EQ après la compression). Le <b>voyant</b> de chaque tuile allume ou coupe le module ; un module coupé reste aligné en temps (pas de décalage). La barre en bas de la tuile montre la réduction de gain (COMP, MULTI, LIMIT) ou le niveau (IN, OUT). Clic droit sur une tuile : MIDI Learn de son interrupteur."))
f.append(img(macrosp, W)); f.append(Spacer(1, 2 * mm))
f.append(table([["Macro", "Réglage", "Rôle"],
                ["Tonalité", "Plateaux Baxandall ±6 dB", "Incline tout le spectre autour de 1 kHz (grave vers aigu), à phase cohérente."],
                ["Air", "Plateau Baxandall à 10 kHz, −3 à +6 dB", "Ouvre le haut sans pic."],
                ["Glue", "Peak reduction de l'opto ou seuil du Vari-Mu", "Suit l'étage 1 choisi dans COMP."],
                ["Punch", "TRANSIENT du limiteur", "Laisse passer les attaques."],
                ["Couleur", "Drive de la console", "Le gain automatique de la console garde le volume constant."],
                ["Largeur", "0 à 200 %", "Largeur au-dessus des basses mono."],
                ["Basses mono", "Off ou 20 à 300 Hz", "Fréquence du filtre elliptique."],
                ["Loudness", "Gain du limiteur", "Ce qui pousse le master dans le limiteur."]],
               [24 * mm, 54 * mm, W - 78 * mm]))
f.append(P("Potards : glisser verticalement (Maj : réglage fin), molette, <b>double-clic</b> ou <b>Ctrl / Cmd + clic</b> : valeur par défaut, <b>clic droit</b> : <b>Enter Value</b> (saisir la valeur au clavier, Entrée pour valider, Échap pour annuler), Reset To Default, MIDI Learn.", "small"))

# ---------- 6. Modules ----------
f.append(PageBreak())
f.append(P("6. Les modules", "h1"))
f.append(page(IN, "ENTRÉE : historique du niveau, crêtes gauche / droite, sonie court terme du mix entrant."))
f.append(P("<b>Gain</b> ±24 dB, <b>Balance</b>, <b>Ø Gauche / Ø Droite</b> (inversion de polarité). Réglez le gain pour que le mix arrive avec de la marge (crêtes vers −6 dBFS) : les étages analogiques (console, Vari-Mu, transformateurs, bande) réagissent au niveau qu'on leur envoie, comme en studio."))
f.append(page(CON, "CONSOLE : six consoles, filtres et couleur de PreMix."))
f.append(P("Six consoles : <b>Tube</b>, <b>Transistor</b>, <b>Op-Amp</b>, <b>Vintage</b>, <b>Crisp</b>, <b>Digital</b>. <b>Drive</b> pousse le préampli (plus de couleur), <b>Sortie</b>, <b>HPF</b>, <b>Low</b> / <b>High</b> (filtres de la console), <b>Mix</b> (parallèle). <b>Mode bus</b>, <b>Transformateur</b>, <b>Suréchant. 4x</b>, et <b>Gain auto</b> (allumé par défaut dans MasterMix : Drive change la couleur, pas le volume)."))
f.append(page(EQ, "EQ : analyseur avant (gris) et après (bleu), courbe totale, bandes numérotées, fenêtre de la bande sélectionnée."))
f += bullets(["<b>Phase Naturelle</b> : quatrième mode, qui garde la phase et la courbe des filtres analogiques jusqu'en haut du spectre, pour 320 échantillons de latence (7 ms à 48 kHz). Qualité de la phase linéaire en cinq niveaux (Low à Maximum), latence indiquée au menu. <b>Pente</b> des filtres de 6 à 96 dB/oct, puis Brickwall. <b>Bande dynamique</b> : le bouton Dynamique l'allume à -6 dB de plage avec <b>Seuil Auto</b> (le seuil suit le niveau de crête de la bande, elle ne descend que sur les pointes) ; Seuil Auto éteint, le potard Seuil reprend la main.",
              "<b>Double-clic</b> sur l'écran : ajoute une bande (coupe-bas sous 40 Hz, coupe-haut au-dessus de 15 kHz, cloche ailleurs). <b>Glisser</b> un point : fréquence et gain (Maj : fréquence fixe). <b>Molette</b> : Q ou pente. <b>Clic droit</b> : forme (Bell, Low / High Shelf, Low / High Cut, Notch, Band Pass, Tilt Shelf), placement stéréo, pente, bande dynamique, suppression. Double-clic sur un point : allume / éteint la bande. Jusqu'à 24 bandes.",
              "<b>Stéréo / Mid / Side</b> : placement des nouvelles bandes (et de la bande sélectionnée). La courbe Side s'affiche en pointillés jaunes.",
              "<b>Minimum</b> (sans latence), <b>Phase linéaire</b> (par défaut, aucune rotation de phase, latence 85 ms en qualité moyenne ; clic droit &gt; Linear phase quality), <b>Analogique</b> (réponse des égaliseurs analogiques).",
              "<b>Précision</b> : égalisation neutre ; <b>Crisp</b> et <b>Vintage</b> : réaction des égaliseurs de ces consoles (passe en mode Analogique).",
              "<b>Bande dynamique</b> : la bande n'agit que quand sa zone dépasse le <b>Seuil</b>, jusqu'à la <b>Plage</b> réglée (sibilances, présence qui pique par moments).",
              "Les macros <b>Tonalité</b> et <b>Air</b> (plateaux Baxandall) s'affichent en pointillés violets."])
f.append(page(COMP, "COMP : réduction de gain de l'étage 1 (bleu) et du VCA (violet), puis les réglages des trois étages."))
f += bullets(["<b>Étage 1 Opto</b> (CompMix, cellule optique) : Peak reduction, Gain, HF (sensibilité aux aigus), SC HPF, Mix.",
              "<b>Étage 1 Vari-Mu</b> (à lampes) : Seuil, Attaque à 11 crans (25 à 70 ms), Retour à 5 crans (0,2 / 0,4 / 0,6 / 4 / 8 s), Gain. Le taux monte avec le niveau : environ 2:1 juste au-dessus du seuil, 4:1 à 10 dB, davantage au-delà ; <b>Limit</b> le rend plus ferme. Légère 3e harmonique quand il travaille, comme un étage push-pull.",
              "<b>VCA discret</b> : Seuil, Ratio 1.2:1 à 20:1, Attaque 0,1 à 30 ms, Retour 0,1 à 1,2 s ou <b>Dual</b> (retour à deux constantes de temps, rapide après une crête, lent sur la durée), Gain, Mix (parallèle). <b>SC HPF</b> : le grave sous 90 Hz ne déclenche pas la compression.",
              "<b>Transformateur de sortie</b> : <b>Nickel</b> (clair, bas serré, haut poli), <b>Iron</b> (léger relief vers 110 Hz, harmoniques paires), <b>Steel</b> (relief vers 40 Hz, ouvert, plus de saturation dans le grave), <b>Drive</b>. Le noyau sature davantage dans le grave, comme un vrai transformateur."])
f.append(P("Ces étages (Vari-Mu, VCA, transformateurs) tournent en suréchantillonnage 4x (repliement sous −90 dB). Distorsion mesurée à −6 dBFS, Drive 50 % : Nickel −60 dB à 60 Hz, Iron −43 dB, Steel −36 dB (à 1 kHz : −64, −50 et −53 dB).", "small"))
f.append(page(MULTI, "MULTI : réduction de gain de chaque bande et fréquences de coupure."))
f.append(P("4 bandes optiques : <b>Peak red.</b> (réglage commun), <b>X-over 1 / 2 / 3</b>, réglage relatif de chaque bande (<b>Grave</b>, <b>Bas méd.</b>, <b>Haut méd.</b>, <b>Aigu</b>, ±20 dB autour du réglage commun), <b>Gain</b>, <b>Mix</b>, coupures en <b>phase linéaire</b> (par défaut dans MasterMix : aucune rotation de phase aux fréquences de coupure, le delta et le bypass restent exacts) ou <b>minimale</b> (moins de latence). Utile pour tenir un grave irrégulier sans toucher au reste."))
f.append(page(ST, "STÉRÉO : goniomètre, largeur par fréquence, corrélation et rapport Side / Mid."))
f.append(P("<b>Largeur</b> 0 à 200 % (100 % : inchangé) et <b>Basses mono</b> (Off, 20 à 300 Hz) : sous cette fréquence, le Side est filtré, comme avec les égaliseurs elliptiques de gravure, en <b>12</b> ou <b>24 dB/oct</b>. Le grave reste au centre, l'image s'élargit au-dessus."))
f.append(page(SAT, "BANDE : réponse réelle de la bande à la vitesse choisie."))
f.append(P("<b>15 ips</b> (bosse de tête grave et marquée, haut plus doux) ou <b>30 ips</b> (plus neutre, haut plus ouvert), <b>Drive</b> 0 à +12 dB, <b>Mix</b>. La saturation passe par l'accentuation d'enregistrement : les aigus se compriment avant le grave. Suréchantillonnage 4x : poussée à +12 dB, un sinus de 7 kHz ne replie plus qu'à −92 dB (−54 dB en 2x). Distorsion à 1 kHz −12 dBFS : −54 dB à Drive 0, −42 dB à +6 dB, −32 dB à +12 dB."))
f.append(page(LIM, "LIMITEUR : entrée (gris), sortie (blanc), réduction de gain (rouge)."))
f.append(P("Le moteur complet de LMix : 8 styles (<b>Transparent</b>, <b>Punch</b>, <b>Dynamic</b>, <b>Loud</b>, <b>Bus</b>, <b>Safe</b>, <b>Modern</b>, <b>Aggressive</b>), <b>Gain</b>, <b>Plafond</b>, Attaque, Retour, Lookahead, Transitoires, Enhance, Clip, <b>True Peak</b>, <b>Retour auto</b>, suréchantillonnage <b>OS</b> 1x à 32x, multibande et filtre DC. Plafond garanti, crêtes entre échantillons comprises (voir la notice de LMix pour le détail du moteur)."))
f.append(page(OUTM, "SORTIE : niveau de sortie, plafond et dither."))
f.append(P("<b>Plafond</b>, <b>Sans Dither</b> / <b>16 bits</b> / <b>24 bits</b> (dither TPDF en toute fin de chaîne), <b>Noise Shaping</b>, <b>True Peak</b>. Dither 16 bits pour un fichier 16 bits (CD), 24 bits pour un fichier 24 bits, rien pour un fichier en virgule flottante."))
f.append(P("<b>Garde de crête vraie.</b> Avec True Peak, une garde placée après le limiteur reconstruit 8 points entre deux échantillons et retire les dépassements que la mesure normalisée (4 points) ne voit pas dans un aigu chargé. Sur le mix de test poussé de 9 dB dans le limiteur, la crête réelle mesurée par un outil plus fin que la norme dépassait le plafond de 0,13 à 0,33 dB selon le style ; elle le dépasse maintenant de 0,02 dB au plus, à sonie égale. Le dither vient après la garde : la sortie reste exactement sur la grille 16 ou 24 bits."))

# ---------- 7. (fusion) ----------
# ---------- 8. Écoute et mesures ----------
f.append(P("7. Écoute et mesures", "h1"))
mt = Table([[[P("<b>LOUDNESS</b> (EBU R128 / ITU-R BS.1770-4) : sonie <b>intégrée</b> (verte à ±1 LU de la cible), <b>court terme</b> (3 s), <b>momentanée</b> (400 ms), <b>true peak</b> maximal, <b>LRA</b> (plage de sonie) et <b>PLR</b> (true peak moins sonie intégrée). Le true peak passe en rouge au-dessus du plafond réglé. Les mesures repartent de zéro <b>à chaque démarrage de la lecture</b> (Reset On Play, à décocher dans le menu de CIBLE pour cumuler plusieurs lectures) et d'un <b>clic sur les valeurs</b>. Clic sur <b>CIBLE</b> : choix du repère affiché (plateformes de streaming, CD / Club…). La cible ne règle rien ; elle sert aussi de niveau à l'écoute <b>Plateforme</b>."),
              P("<b>Image stéréo</b> : goniomètre (M vers le haut), <b>corrélation</b> (+1 : mono, 0 : très large, négatif : risque d'annulation en mono), rapport <b>Side / Mid</b>.")],
             [img(metersp, 46 * mm)]]], colWidths=[W - 50 * mm, 50 * mm])
mt.setStyle(TableStyle([("VALIGN", (0, 0), (-1, -1), "TOP"), ("LEFTPADDING", (0, 0), (0, 0), 0)]))
f.append(mt)
f.append(table([["Écoute", "Rôle"],
                ["Gain Match", "Ramène la sortie au volume de l'entrée : on juge le traitement, pas le volume (plus fort semble toujours mieux). L'écart est mesuré sur la sonie à long terme (environ 8 s, figée dans les silences) : il ne pompe pas sur les montées et les breaks."],
                ["Delta", "On n'entend que ce que MasterMix change (sortie moins entrée, à volume égal)."],
                ["Mono, Side, L, R", "Écoute du mono (vérifier la compatibilité), du Side seul, du canal gauche ou droit."],
                ["Référence", "Charge un morceau du commerce (WAV, AIFF, FLAC, OGG, MP3) et le joue à la place du master, au même volume. Clic : écouter / revenir ; clic droit : charger une autre référence ou la retirer."],
                ["A / B", "Deux jeux de réglages complets, enregistrés avec le projet."],
                ["Solo", "Écoute le module affiché seul : les autres modules passent en bypass, la latence reste la même (le module seul porte la mention SOLO dans la chaîne, les autres s'estompent). Clic droit sur une bande de l'EQ &gt; <b>Écouter cette bande seule</b> : on n'entend que la zone qu'elle travaille (cloche : passe-bande à sa fréquence et à son Q ; plateau ou coupe-bas / haut : tout ce qui est sous ou au-dessus), à sa place Mid, Side, gauche, droite ou stéréo. Un clic sur Solo revient à l'écoute normale."],
                ["Plateforme", "<b>Niveau De Lecture</b> : baisse l'écoute comme le fera la normalisation de sonie des plateformes (jusqu'à la cible choisie dans LOUDNESS, jamais de remontée) ; la référence baisse d'autant. Un master poussé trop fort s'entend alors tel qu'il sera diffusé : pas plus fort, seulement plus écrasé. La baisse appliquée s'affiche sur le bouton. <b>Codec</b> : simulation de l'encodage MP3 128 kb/s (coupure vers 16 kHz) ou AAC 256 kb/s (19,5 kHz) : on entend le haut du spectre tel qu'il sortira, et la ligne <b>TP APRÈS CODEC</b> remplace TRUE PEAK : la coupure raide fait remonter les crêtes, souvent de 0,5 à 1 dB au-dessus du plafond. Si elles dépassent 0 dBTP, baissez le plafond du limiteur. Ce n'est pas un encodeur : le bruit de quantification du codec n'est pas reproduit."]],
               [28 * mm, W - 28 * mm]))
f.append(img(ecoutep, W))
f.append(P("Gain Match, Delta, Mono, Side, L, R, Référence, Solo et Plateforme ne servent qu'à l'écoute. <b>Sécurité à l'export</b> : pendant un rendu hors temps réel du DAW (Render de REAPER en « Full-speed Offline »), MasterMix les ignore de lui-même, elles ne peuvent pas abîmer le fichier ; en rendu « Online » (temps réel), coupez-les. Seul Power (bypass général) reste pris en compte. Les mesures portent sur la sortie, avant ces fonctions d'écoute. La référence est enregistrée avec le projet et revient à sa réouverture ; à l'ouverture d'un projet, les écoutes repartent au neutre.", "small"))

# ---------- 9. MIDI, fenêtre, presets ----------
f.append(P("8. MIDI et automation", "h1"))
f += bullets(["Sont automatisables : Power, les interrupteurs des modules, l'entrée, la console (modèle, drive, sortie, mix), la tonalité et l'air, la compression (opto, Vari-Mu, VCA, transformateur), la stéréo, la bande, le limiteur (gain, plafond, style, transitoires, true peak, dither) et les fonctions d'écoute. Les bandes de l'EQ et les réglages fins des moteurs se règlent à la souris et sont enregistrés avec le projet.",
              "<b>MIDI Learn</b> : clic droit sur un potard, un bouton ou une tuile &gt; <b>MIDI Learn</b>, puis bougez la commande MIDI. <b>Clear MIDI</b> retire l'assignation ; clic droit sur le fond &gt; MIDI &gt; <b>Clear all MIDI</b> les retire toutes. Aucun CC n'est assigné par défaut."])
f.append(P("9. Fenêtre, ligne d'état et presets", "h1"))
f += bullets(["<b>Plein écran</b> : clic droit sur le fond &gt; <b>Full Screen</b> affiche MasterMix au plus grand, centré sur fond noir, sur l'écran où se trouve sa fenêtre. Pour revenir : Échap, clic droit &gt; Exit Full Screen, double-clic dans une marge noire, ou un clic dans la fenêtre du DAW (voilée pendant ce temps). La taille de la fenêtre et la taille par défaut ne changent pas.",
              "La fenêtre s'ouvre à la taille par défaut (<b>60 %</b>) et ne peut pas être réduite en dessous. Clic droit sur le fond &gt; <b>Plugin size</b> : 60 %, 75 % ou 100 % ; le coin en bas à droite agrandit jusqu'à 150 %. <b>Glow intensity</b> : 25 à 100 %.",
              "La barre de presets et la <b>ligne d'état</b> partagent la même pastille : pendant un réglage, la valeur s'y affiche, puis la barre de presets revient 2,5 s après. Chaque potard affiche aussi sa valeur dans une pastille au bout de son anneau lumineux : elle apparaît dès qu'on clique sur le potard ou qu'il tourne (souris, molette, automation, MIDI), puis s'efface en fondu 2,5 s après.",
              "Presets : <b>Neutre</b> remet tout à zéro ; <b>Save preset...</b> et <b>Load preset...</b> enregistrent et rechargent tous les réglages (fichiers .mmxpreset, dossier Documents/Nine Hands DSP/MasterMix Presets) ; les flèches parcourent vos presets. MasterMix n'a pas de presets de genre : l'assistant part de votre mix.",
              "Clic droit sur le fond : Presets, Linear phase quality, Reference, Reset Loudness Meters, MIDI, Plugin size, Full Screen, Glow intensity."])

# ---------- 10. Conseils ----------
f.append(P("10. Conseils d'utilisation", "h1"))
f += bullets(["Laissez de la marge dans le mix (crêtes vers −6 dBFS, pas de limiteur sur le bus master du mix) : l'assistant le signale si ce n'est pas le cas.",
              "Démarrez par l'assistant, appliquez, puis affinez à l'oreille en <b>Gain Match</b> et avec un morceau de <b>référence</b> du même style.",
              "Peu de traitement vaut mieux que beaucoup : des corrections d'EQ de 1 à 3 dB, 1 à 3 dB de compression lente, et un limiteur qui travaille moins de 4 dB en moyenne.",
              "Pour du metal en 7 ou 8 cordes : basses mono vers 120 - 150 Hz, multibande sur la bande grave si la corde grave fait varier le niveau, transformateur Steel pour l'assise, style de limiteur Punch ou Modern.",
              "Pour l'export final : true peak, plafond −1 dBTP, dither selon le format du fichier. En rendu hors temps réel, les fonctions d'écoute restées allumées sont ignorées ; sans aucune écoute en service, la sortie du limiteur (plafond, dither) passe telle quelle, au bit près.",
              "Un module coupé ne colore plus rien et ne consomme plus : il est remplacé par un retard exact de sa latence. La mise en route et la coupure d'un module se font en fondu, sans clic."])

# ---------- 11. Caractéristiques ----------
f.append(KeepTogether([P("11. Caractéristiques techniques", "h1"), table([
    ["Format", "VST3 (Windows 64 bits, macOS universel), stéréo"],
    ["Chaîne", "Entrée, 6 modules dans un ordre réglable (console, EQ, compression, multibande, stéréo, bande), limiteur, sortie ; latence compensée partout (bypass, delta, gain match)"],
    ["Moteurs d'origine", "PreMix, QMix (24 bandes, phase linéaire 4096 à 16384 points), CompMix (opto et multibande), LMix (true peak, 8 styles, 1x à 32x) : même code audio que les plugins seuls"],
    ["Étages MasterMix", "Vari-Mu à lampes, VCA discret, transformateurs Nickel / Iron / Steel, bande 15 / 30 ips (suréchantillonnage 4x, filtres demi-bande RIF à phase linéaire), plateaux Baxandall du premier ordre, imageur M/S à filtre elliptique 12 / 24 dB/oct"],
    ["Assistant", "Spectre moyen Mid + Side (FFT 8192), 1/6 et 1/24 d'octave, EBU R128 / BS.1770-4, LRA (EBU Tech 3342), PLR, transitoires, corrélation par bande ; deux passes (mix, master)"],
    ["Mesures", "Sonie momentanée, court terme, intégrée, LRA, true peak, PLR ; goniomètre, corrélation, Side / Mid"],
    ["Sortie", "Plafond true peak garanti, dither TPDF 16 / 24 bits avec mise en forme du bruit"],
    ["MIDI", "MIDI Learn, aucun CC par défaut"],
    ["Fenêtre", "60 / 75 / 100 %, jusqu'à 150 %, jamais sous 60 %, plein écran ; anti-gel v2 sous Windows"]],
    [30 * mm, W - 30 * mm], header=False)]))

def deco(c, doc):
    c.saveState()
    c.setFillColor(DARK); c.rect(0, A4[1] - 6 * mm, A4[0], 6 * mm, stroke=0, fill=1)
    c.setFillColor(ACC); c.rect(0, A4[1] - 6.8 * mm, A4[0], 0.8 * mm, stroke=0, fill=1)
    c.setFont("Pop", 7.5); c.setFillColor(GREY)
    c.drawString(18 * mm, 10 * mm, "MasterMix (NINE HANDS | DSP) · v" + VERSION)
    c.drawRightString(A4[0] - 18 * mm, 10 * mm, str(doc.page))
    c.restoreState()

COVER_NAME = "MASTERMIX"; COVER_SUB = "Suite de mastering"
PEDAL_H, PEDAL_MAXW, PEDAL_TOP = 82 * mm, 115 * mm, 84 * mm
LANG_TOP = 18 * mm
NAME_TOP, NAME_PT = 194 * mm, 30
SUB_TOP, SUB_PT = 208 * mm, 10
LOGO_W, LOGO_BOTTOM = 38 * mm, 22 * mm
BAND_H = 3 * mm
def cover_bg(c, doc):
    c.saveState(); c.setFillColor(colors.black); c.rect(0, 0, A4[0], A4[1], stroke=0, fill=1)
    c.setFillColor(ACC); c.rect(0, 0, A4[0], BAND_H, stroke=0, fill=1)
    def line(text, top, font, size, cs, col):
        w = pdfmetrics.stringWidth(text, font, size) + cs * (len(text) - 1)
        t = c.beginText((A4[0] - w) / 2, A4[1] - top - size * 0.8); t.setFont(font, size); t.setCharSpace(cs)
        t.setFillColor(col); t.textOut(text); c.drawText(t)
    line("FRANÇAIS", LANG_TOP, "PopM", 8.5, 0, ACC_L)
    ci = Image.open(cover); iw, ih = ci.size
    kk = min(PEDAL_H / COVER_CH, PEDAL_MAXW / COVER_CW)
    dw, dh = iw * kk, ih * kk
    y0 = A4[1] - (PEDAL_TOP + (PEDAL_H - COVER_CH * kk) / 2) + COVER_PAD * kk
    c.drawImage(cover, (A4[0] - dw) / 2, y0 - dh, dw, dh)
    line(COVER_NAME, NAME_TOP - NAME_PT * 0.02, "Title", NAME_PT, NAME_PT * 0.5, colors.white)
    line(COVER_SUB, SUB_TOP, "Pop", SUB_PT, 1.5, colors.HexColor("#BDC4B8"))
    lw, lh = Image.open(LOGO_PNG).size
    c.drawImage(LOGO_PNG, (A4[0] - LOGO_W) / 2, LOGO_BOTTOM, LOGO_W, LOGO_W * lh / lw, mask="auto")
    c.restoreState()

doc = BaseDocTemplate(OUT, pagesize=A4, leftMargin=18 * mm, rightMargin=18 * mm, topMargin=16 * mm, bottomMargin=18 * mm,
                      title="MASTERMIX - Notice v" + VERSION, author="NINE HANDS | DSP")
doc.addPageTemplates([PageTemplate(id="cover", frames=[Frame(doc.leftMargin, doc.bottomMargin, doc.width, doc.height, id="fc")], onPage=cover_bg),
                      PageTemplate(id="p", frames=[Frame(doc.leftMargin, doc.bottomMargin, doc.width, doc.height, id="f")], onPage=deco)])
doc.build(f)
print(OUT)
