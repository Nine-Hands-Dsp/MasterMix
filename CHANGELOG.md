# MasterMix - historique des modifications

## 1.10.0 (25 déc. 2026)

### Moteurs
- EQ, console et limiteur mis à jour : QMix 1.7.3, PreMix 1.2.1, LMix 1.3.1 (CompMix inchangé).
- EQ : mode Phase Naturelle, qualité de phase linéaire en cinq niveaux avec la latence au menu, pentes de 6 à 96 dB/oct puis Brickwall.
- Bandes dynamiques : bouton Seuil Auto et seuil affiché en dB ; le bouton Dynamique allume la bande à -6 dB de plage, seuil automatique.
- Assistant : ses bandes dynamiques (sibilances, présence) utilisent le seuil automatique ; elles agissent sur les pointes quel que soit le niveau du mix.

### Compatibilité
- Les projets et presets d'avant se rouvrent avec les mêmes bandes d'EQ : écart mesuré sur un projet de 9 bandes, 0,25 dB au plus par tiers d'octave, 0,5 dB autour de la bande dynamique.
- Latence en phase linéaire, qualité moyenne : 8119 échantillons à 48 kHz sur le projet de test, au lieu de 7089.
- Vérifications : argument state de tools/render.

## 1.9.2 (25 déc. 2026)

- Plein écran : clic droit > Full Screen affiche MasterMix au plus grand, centré sur fond noir, sur l'écran où se trouve sa fenêtre. Échap, clic droit > Exit Full Screen, double-clic dans une marge noire ou clic dans la fenêtre du DAW pour revenir.
- La fenêtre du DAW, sa taille et la taille par défaut ne changent pas pendant ni après le plein écran.

## 1.9.1 (25 déc. 2026)
- Une taille de fenêtre changée à la main (menu Plugin Size ou coin tiré à la souris) vaut tant que la session est ouverte, même si la fenêtre est fermée puis rouverte. Elle n'est plus enregistrée : à la réouverture du projet, la fenêtre est à la taille par défaut.

## 1.9.0 (25 déc. 2026)
- La fenêtre s'ouvre tout de suite à la bonne taille : la taille par défaut choisie, jamais une autre avant.
- Une taille changée dans une fenêtre (menu Plugin Size ou coin tiré à la souris) est gardée, à la taille exacte, et enregistrée avec le projet.
- Default Size : une taille par défaut pour ce plugin (This Plugin) ou pour tous les plugins NINE HANDS | DSP (All My Plugins). Le dernier choix gagne : il s'applique à toutes les fenêtres, dans tous les projets.
- Un preset rappelé ou une annulation ne change jamais la taille d'une fenêtre.

## 1.8.0 (25 déc. 2026)

### Assistant
- Diagnostic en tête de l'analyse du mix : caractère du mix, nombre de corrections importantes et conseillées, instant du passage le plus fort de l'écoute, verdict « prêt pour le mastering » ou « à reprendre avant mastering ».
- Carte « À reprendre au mixage » quand le mastering ne peut que compenser : écrêtages, mix déjà limité, grave très en retrait, problème de phase, sibilances très fortes.
- Suggestions rangées dans l'ordre d'une séance, affiché sur chaque carte : fichier, équilibre, stéréo, dynamique, couleur, volume en dernier (elles étaient triées par gravité seule, le volume en tête).
- Dosage des corrections : bouton 100 % (50, 75, 100 ou 125 %) pour la force des EQ, de la glue, de la couleur et de la largeur ; le fichier et le volume ne sont pas dosés. Enregistré avec le projet.
- Bilan des corrections au contrôle du master : chaque correction appliquée est remesurée sur la sortie (tenue, améliorée, inchangée, allée trop loin) ; double-clic sur la carte pour le détail.
- Retouche proposée pour chaque zone du spectre qui n'a pas tenu (1,5 dB au plus par passe).
- Cartes dépliables : un clic affiche tout le texte d'une suggestion (les textes longs étaient coupés à trois lignes) ; double-clic pour ouvrir le module.
- Volume final : indique l'instant du passage le plus fort, là où juger le limiteur.
- Sibilances : la correction déclenchée par la zone 5 à 10 kHz est vérifiée sur cette zone.
- Vérifications : argument assist de tools/render.

## 1.7.1 (25 déc. 2026)
- Barre de presets : les flèches ◀ ▶ restent toujours affichées, même pendant un réglage, et un clic agit aussi à ce moment-là.
- Le menu des presets s'ouvre centré sur la barre.
- L'écran des presets n'est plus jamais vide.
- Taille par défaut de la fenêtre : elle est gardée dans tous les cas (projet rouvert, chaîne ou preset rappelé), et les fenêtres déjà ouvertes la suivent.
- Un preset chargé avec les flèches affiche tout de suite son nom.
- Potards toujours nets en rotation (plus de flou).
- Menus communs avec une majuscule à chaque mot.

## 1.7.0 (25 déc. 2026)

### Rendu
- Garde de crête vraie après le limiteur (avec True Peak) : la crête réelle, mesurée plus finement que la norme, dépassait le plafond de 0,13 à 0,33 dB selon le style sur le mix de test poussé de 9 dB ; elle le dépasse maintenant de 0,02 dB au plus (44,1, 48 et 96 kHz), à sonie égale. Latence : +2,3 ms.
- Dither déplacé après la garde, en toute fin de chaîne : la sortie reste exactement sur la grille 16 ou 24 bits (0 échantillon hors grille sur le test).

### Mesures
- Les mesures de sonie et de true peak repartent de zéro à chaque démarrage de la lecture (Reset On Play, décochable dans le menu de CIBLE) et d'un clic sur les valeurs.
- True peak affiché en rouge seulement au-dessus du plafond réglé (il l'était en permanence).
- Mesures vérifiées : sinus 997 Hz à -23 dBFS lu -23,00 LUFS, porte relative -23,02 LUFS, LRA 10,0 LU pour 10 attendus, true peak d'un sinus fs/4 déphasé lu 0,04 dBTP pour 0,0 (44,1, 48 et 96 kHz).

### Écoute
- Bouton Plateforme (ancien Codec) : Niveau De Lecture baisse l'écoute comme la normalisation de sonie, jusqu'à la cible choisie, référence comprise ; la baisse s'affiche sur le bouton. Test : master à -8,7 LUFS, cible -14 : -5,3 dB à l'écoute, rien à l'export.

### Ergonomie
- Saisie d'une valeur au clavier : clic droit sur un potard > Enter Value (Entrée valide, Échap annule, virgule ou point). Reset To Default au même menu ; Ctrl / Cmd + clic remet aussi la valeur par défaut.
- Cadres retirés autour des panneaux, des modules et des boutons éteints ; il n'en reste que sur l'élément actif et les écrans.
- Noms des réglages avec une majuscule à chaque mot (Gain Match, True Peak, Noise Shaping, Phase Linéaire, Mode Bus…).
- Vérifications : argument meter de tools/render.

## 1.6.1 (20 déc. 2026)
- Nom de fabricant « Nine Hands DSP » au lieu de « NINE HANDS | DSP » : REAPER range désormais le plugin dans le dossier « Nine Hands DSP » (il coupait l'ancien nom au « | » et affichait « NINE HANDS »). Les projets existants retrouvent le plugin normalement.

## 1.6.0 (18 déc. 2026)
- Courbe de correspondance vers la référence (Référence > Rapprocher le master de la référence) : inclinaison de la tonalité + jusqu'à 5 cloches larges, 60 % du chemin, 3 dB par bande au plus ; remplace les retouches par zone. Écart mesuré sur le mix de test : 1,58 dB -> 0,96 -> 0,63 dB en deux passes.
- Avant / Après : bouton de l'assistant qui fait entendre les réglages d'avant la dernière action mémorisée, puis revient aux réglages actuels. Un projet enregistré pendant l'écoute d'avant garde les réglages actuels.
- Livraison (Streaming, CD, Vinyle) : règle le plafond, le true peak, le dither et, pour le vinyle, le grave mono sous 150 Hz ; le plan de volume et le contrôle du master utilisent le plafond et la marge de la destination. Enregistrée avec le projet.
- Contrôle qualité avant livraison : 13 points (15 pour le vinyle) d'après le dernier contrôle du master ; résumé dans la liste, détail dans Rapport > Contrôle qualité, tableau dans la fiche PDF.
- Gain match par module : avec Gain match, un module coupé garde le niveau qu'il donnait (console à +5 dB coupée : -4,92 dB sans, 0,00 dB avec). Ignoré à l'export hors temps réel.
- Barre de l'assistant réorganisée pour loger Avant / Après et Livraison. Vérifications : argument pro de tools/render.

## 1.5.0 (18 déc. 2026)

### Bugs corrigés
- Analyse faussée dans le grave : une bande d'analyse plus étroite qu'une raie de la FFT (sous 50 Hz) recevait la raie entière, l'infra-grave était surestimé de 2 à 4 dB (« Infra-grave trop chargé » signalé à tort). Chaque raie compte maintenant au prorata de son recouvrement ; un bruit rose donne un spectre plat (zones à 0,0 dB, sub à -0,2 dB).
- Analyse en 88,2 / 96 / 176,4 / 192 kHz : la FFT gardait 8192 points, donc des raies de 12 ou 23 Hz ; le grave n'était plus jugé correctement. Sa taille suit maintenant la fréquence d'échantillonnage (résolution d'environ 6 Hz partout).
- Plan de volume : le master sortait jusqu'à 1,7 dB plus fort que la sonie annoncée. Le limiteur est maintenant rejoué derrière la chaîne réglée (EQ, tonalité, imageur, transformateur, bande, Vari-Mu et VCA rejoués bloc par bloc) avec un modèle à deux enveloppes du style de limiteur choisi. Écart mesuré : 0,0 dB (mix percussif, 48 et 96 kHz), -0,4 et -0,7 dB (mix denses).
- Clic à la coupure du module COMP (transformateur, VCA, Vari-Mu) et de la bande : le traitement s'arrêtait d'un coup. Fondu de 5 ms à la coupure et à la mise en route, y compris pour l'imageur et la tonalité.
- Modules coupés pas tout à fait neutres : le son traversait quand même deux suréchantillonnages 4x (0,4 échantillon d'écart à 10 kHz avec le chemin direct, visible au delta). Un étage coupé est remplacé par un retard exact : tous modules coupés, la sortie est l'entrée au bit près.
- Annuler, A / B, preset ou PDF rechargé remettaient aussi Power et les écoutes (gain match, delta, mono, référence) dans leur ancien état. Ils restent maintenant comme ils sont. À l'ouverture d'un projet, Power revient comme enregistré et les écoutes repartent au neutre.
- Référence : jouée à la mauvaise vitesse après un changement de fréquence d'échantillonnage du projet (elle est relue) ; perdue à la réouverture du projet (son chemin est enregistré, elle est relue en arrière-plan) ; conversion par interpolation de Lagrange qui retirait de l'aigu et repliait le haut du spectre en descendant de fréquence (sinus cardinal fenêtré + passe-bas : 1 kHz et 15 kHz au même niveau). Lecture, conversion et analyse en arrière-plan : l'interface ne se fige plus.
- Accès concurrent : l'analyse du mix était recopiée par le thread d'analyse pendant que l'interface et le rapport pouvaient la lire (risque de plantage). Elle est maintenant publiée par le thread de messages.
- « Tout appliquer » : la couleur pouvait défaire le transformateur Iron ou la console Vintage choisis juste avant pour un grave ou un bas médium en retrait.
- Mode album : médiane fausse avec un nombre pair de titres.
- Sortie : sans aucune écoute en service, la sortie du limiteur (plafond, dither) passe telle quelle, sans repasser par les fondus de l'écoute.

### Code retiré
- Machinerie de presets d'usine (valeurs, bandes, mode d'EQ, multibande) qui ne servait qu'au seul « Neutre » ; variables jamais lues (Transformer::drv, VcaComp::hpOn, ToneStage::count, tampon work, paramètre inutilisé de loadFullTree, lecture de uiSize aussitôt écrasée) ; calcul des résonances jusqu'à 20 MHz (480 bandes au lieu de 240) ; filtre de Butterworth écrit deux fois ; heuristique « 25 % du gain du Vari-Mu ».
- Dépôt : notice PDF et notice.yml retirés de GitHub (la notice reste en local), JUCE pris en zip ou en dossier local (plus de git), scripts build_windows.bat et build_macos.sh.

### Optimisation
- Un module coupé n'est plus calculé (console, opto, multibande, étages analogiques 4x, bande) : réglages d'usine 32,5 % -> 17,4 % d'un coeur (machine de test, 48 kHz), tous modules coupés 35,9 % -> 9,0 %. La multibande coupée coûtait à elle seule 11,5 %. Un moteur reste calculé 2 s après sa coupure : les bascules rapides restent instantanées.

### Assistant
- Nouveaux contrôles : mix qui penche à gauche ou à droite (à valider à l'oreille, hors « Tout appliquer »), master qui fond en mono (niveau perdu en mono), analyse trop courte (moins de 45 s), master plus fort que le plan.
- « Sur les plateformes » : après le contrôle du master, de combien les plateformes à -14 LUFS et Apple Music (-16 LUFS) baisseront ou remonteront le master. Information, pas une cible.
- Perte en mono et balance ajoutées aux mesures de la fiche PDF.

### Moteur audio
- Sécurité à l'export : pendant un rendu hors temps réel, gain match, delta, mono / side, référence, solo et codec sont ignorés ; un export ne peut plus être abîmé par une écoute restée allumée. L'analyse faite pendant un export ne perd plus de son.
- Vérifications ajoutées à tools/render : arguments safe (sûreté du moteur), plan (précision du plan de volume), bench (charge processeur).

## 1.4.4 (18 déc. 2026)
- Fusion de la version GitHub et de la version du NAS.
- Repris de GitHub : menu Plugin size > Default size (taille des nouvelles fenêtres), ligne d'état sans scintillement.
- Repris du NAS : vu-mètres sans scintillement (dernière valeur gardée entre deux paquets audio de REAPER), nom du preset affiché tout de suite au changement de preset, taille de fenêtre gardée pour la session seulement, compilation locale sans git (JUCE local ou archive zip).

## 1.4.3 (6 déc. 2026)
- Changement de preset (flèches, menu, A / B, MIDI) : le nom du preset s'affiche tout de suite, sans ligne d'état d'un réglage ni étoile « modifié » (plus de 2 réglages qui bougent dans la même image = changement de preset).

## 1.4.2 (6 déc. 2026)
- Ligne d'état : plus de clignotement en touchant un réglage. Son fondu repartait vers le bas dès qu'il atteignait 100 %, puis remontait (opacité 100 % / 89 % une image sur deux, nom du preset visible en transparence) ; il reste maintenant immobile une fois arrivé.
- Vu-mètres : plus de scintillement. REAPER envoie l'audio par paquets : quand aucun paquet n'arrivait entre deux images, les vu-mètres retombaient puis remontaient à l'image suivante. Ils gardent maintenant la dernière valeur reçue en attendant le paquet suivant (jusqu'à ~165 ms).

## 1.4.1 (30 nov. 2026)
- Clic droit dans les champs de texte : meme menu que les autres clics droits du plugin, meme taille de fenetre et de police (avant : menu JUCE agrandi par le zoom de l'interface ou sans le design du plugin).
- Taille de la fenetre : a chaque ouverture d'un projet, d'une chaine ou d'un preset, la fenetre s'ouvre a la taille par defaut choisie (clic droit > Plugin size > Default size). Une taille choisie pour une seule fenetre reste valable jusqu'a la fermeture de REAPER.

