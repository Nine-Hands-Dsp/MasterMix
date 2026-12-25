#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "MmMenu.h"
#include "WindowMinSize.h"
#include "NineHandsDefaultSize.h"
#include "NhRackKnob.h"

class MasterMixEditor;

namespace MmUi
{
    using namespace juce;
    constexpr int kW = 960, kH = 540;            // taille par défaut, annoncée « 60 % »
    constexpr int kMaxW = 2400, kMaxH = 1350;    // 150 % (100 % = 1600 x 900)

    // thème Graphite (famille QMix / LMix / CompMix / PreMix), accent violet
    namespace col
    {
        const Colour bg (0xff0c0f13), panelTop (0xff12161c), panelBottom (0xff0d1014), panelBorder (0xff1f2630), screen (0xff07090c),
                     grid (0xff141a21), gridMajor (0xff1d242d), label (0xff5d6675), text (0xffe9eef4), dim (0xff8d96a4),
                     accent (0xffa78bfa), segBg (0xff0a0d10), segBorder (0xff2a313b), track (0xff1d232c), marker (0xfff4f7fb),
                     capLight (0xff3d444e), capDark (0xff15191e), crownLight (0xff5b636e), crownDark (0xff14181d),
                     eq (0xff4fc3f7), console (0xffffa630), comp (0xff2f8fff), multi (0xff8a6cff), stereo (0xff2ed573),
                     sat (0xffff9f43), limit (0xffff5a5f), green (0xff2ed573), amber (0xfffeca57), red (0xffff5a5f);
        Colour forModule (int m);
    }

    //------------------------------------------------------------------ potard vectoriel (lumière en haut à gauche, 45°)
    // couronne crantée, chapeau, marqueur et ombre tournent ensemble, toujours nets
    class Knob : public Component
    {
    public:
        Knob (MasterMixEditor& e, String labelText, Colour c);
        ~Knob() override;
        void attach (RangedAudioParameter* p, bool bipolar = false);
        void paint (Graphics&) override;
        void mouseDown (const MouseEvent&) override;
        void mouseDrag (const MouseEvent&) override;
        void mouseUp (const MouseEvent&) override;
        void mouseDoubleClick (const MouseEvent&) override;
        void mouseWheelMove (const MouseEvent&, const MouseWheelDetails&) override;
        void tick();
        Point<float> centre() const;
        float ringRadius() const;
        String valueText() const;
        nhrack::PillOverlay::Pill pill() const;
        float pillFont() const;
        float pillAlpha() const;
        void touchPill();
        RangedAudioParameter* param = nullptr;
        String label;
        Colour colour;
        bool bipolar = false;
        float valueFont = 7.8f;
        float ringScale = 1.0f;          // < 1 : laisse de la place à la pastille quand les potards sont serrés
        std::function<String (float)> format;
        std::function<bool()> enabledFn;
    private:
        MasterMixEditor& ed;
        std::unique_ptr<ParameterAttachment> att;
        float norm = 0.0f, dragStart = 0.0f, shownAngle = 0.0f, prevAngle = 0.0f;
        Image face;               // face d'alu anodisé précalculée (timer)
        int facePx = 0;
        double lastActive = -100.0;   // dernière action (clic, molette, valeur qui bouge)
        float lastNorm = -1.0f;
        bool dragging = false;
        float angleOf (float v) const;
    };

    //------------------------------------------------------------------ pastille cliquable
    class Chip : public Component
    {
    public:
        Chip (MasterMixEditor& e, String t, Colour c) : text (std::move (t)), colour (c), ed (e) {}
        void paint (Graphics&) override;
        void mouseDown (const MouseEvent&) override;
        String text;
        Colour colour;
        std::function<bool()> isOn;
        std::function<void()> onClick, onRight;
        std::function<String()> textFn;
        float fontSize = 8.6f;
        bool lastOn = false;
    private:
        MasterMixEditor& ed;
    };

    //------------------------------------------------------------------ chaîne des modules (sélection, marche / arrêt, glisser pour réordonner)
    class ChainStrip : public Component
    {
    public:
        explicit ChainStrip (MasterMixEditor& e) : ed (e) {}
        void paint (Graphics&) override;
        void mouseDown (const MouseEvent&) override;
        void mouseDrag (const MouseEvent&) override;
        void mouseUp (const MouseEvent&) override;
        void tick();
        static constexpr int kTiles = 10;                 // ANALYSE, IN, 6 modules mobiles, LIMIT, OUT
        int moduleAt (int tile) const;                     // -1 = analyse
        Rectangle<float> tileRect (int tile) const;
        int lastSolo = -1000;
    private:
        MasterMixEditor& ed;
        int dragFrom = -1, dragOver = -1; bool dragging = false;
        float lastGr[MasterMixProcessor::numModules] {};
        String subtitle (int m) const;
        float meterOf (int m) const;
    };

    //------------------------------------------------------------------ page d'un module (dans l'écran central)
    class Page : public Component
    {
    public:
        Page (MasterMixEditor& e, int m);
        void resized() override;
        void paint (Graphics&) override;
        virtual void paintVisual (Graphics&, float) {}
        virtual void tick();
        Knob* knob (RangedAudioParameter* p, const String& label, Rectangle<float> r, std::function<String (float)> fmt, Colour c = Colour(), bool bip = false);
        Chip* chip (const String& text, Rectangle<float> r, std::function<bool()> on, std::function<void()> click, Colour c = Colour());
        void label (const String& t, Rectangle<float> r) { labels.push_back ({ t, r }); }
        int module;
        bool animated = false;
    protected:
        MasterMixEditor& ed;
        std::vector<std::unique_ptr<Knob>> knobs;
        std::vector<std::unique_ptr<Chip>> chips;
        struct Item { Component* c; Rectangle<float> r; };
        std::vector<Item> items;
        struct Label { String t; Rectangle<float> r; };
        std::vector<Label> labels;
        Colour mc;
        float s() const;
    };

    //------------------------------------------------------------------ fenêtres spéciales de l'écran
    class EqPage;
    class AnalysisPage;

    //------------------------------------------------------------------ colonne de mesures (sonie, image stéréo)
    class Meters : public Component
    {
    public:
        explicit Meters (MasterMixEditor& e) : ed (e) {}
        void paint (Graphics&) override;
        void mouseDown (const MouseEvent&) override;
        void tick();
        Rectangle<float> targetRect() const;
        double integrated = -200, lra = 0;
    private:
        MasterMixEditor& ed;
        uint32_t histI[lmix::Loudness::kBins] {}, histS[lmix::Loudness::kBins] {};
        int slow = 0;
        float shownCorr = 1;
    };
}

//==============================================================================
class MasterMixEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    // fullScreenChild : interface affichée dans la fenêtre plein écran (elle ne touche ni à la taille de la fenêtre du DAW ni à la taille par défaut)
    explicit MasterMixEditor (MasterMixProcessor&, bool fullScreenChild = false);
    ~MasterMixEditor() override;
    // plein écran : l'interface au plus grand, centrée sur fond noir, dans une fenêtre à part ; Échap pour en sortir
    void paintOverChildren (juce::Graphics&) override;
    void enterFullScreen();
    void leaveFullScreen();
    bool isFullScreenChild() const { return fsChild; }
    static juce::Rectangle<int> fitCentred (juce::Rectangle<int> area);
    std::function<void()> onLeaveFullScreen;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void parentHierarchyChanged() override;
    void visibilityChanged() override;

    MasterMixProcessor& proc;
    MmMenu::Fonts fonts;
    MmMenu::MenuLnf menuLnf;
    juce::Typeface::Ptr mono;
    juce::Font font (int weight, float h) const;   // 0 regular, 1 medium, 2 bold, 3 chiffres
    float sc() const { return (float) getWidth() / (float) MmUi::kW; }
    float glow() const { return 0.25f * (float) (juce::jlimit (0, 3, proc.glowIdx.load()) + 1); }

    void showStatus (const juce::String& s);
    void loadReferenceFile() { loadReference(); }
    void openInfoDialog();                                 // fiche : n°, titre, artiste, album, label, ingénieur, puis enregistrement
    void saveReportPdf();                                  // rapport + sauvegarde du mastering, fenêtre « Enregistrer sous »
    void loadMasterPdf();                                  // choisir un PDF de MasterMix puis ce qu'il faut remettre
    void openLoadDialog (const juce::File& pdf);
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int, int) override;
    std::unique_ptr<juce::Component> loadDialog;
    juce::String moduleName (int m) const;
    void showMainMenu();
    void showParamMidiMenu (juce::RangedAudioParameter* p, const juce::String& title, juce::Component* knob = nullptr);
    void beginValueEntry (juce::RangedAudioParameter* p, juce::Rectangle<int> knobArea);
    std::unique_ptr<juce::TextEditor> valueBox;
    void showChoiceMenu (juce::RangedAudioParameter* p, const juce::String& title, juce::Colour c);
    juce::PopupMenu::Options menuAt() const;
    void askRepaint (juce::Rectangle<int> r);
    void selectModule (int m);
    void toggleParam (const char* id);
    juce::RangedAudioParameter* mp (const char* id) const { return proc.apvts.getParameter (id); }
    static juce::RangedAudioParameter* subParam (juce::AudioProcessor& p, const juce::String& id);

    // historique partagé par les pages (100 points / s, 12 s)
    static constexpr int kRing = MasterMixProcessor::kHistRate * 12;
    std::vector<MasterMixProcessor::HistPoint> ring = std::vector<MasterMixProcessor::HistPoint> ((size_t) kRing, { -120, -120, 0, 0, 0, 0 });
    int ringPos = 0;
    std::vector<std::pair<float, float>> scope = std::vector<std::pair<float, float>> (2048);
    int scopePos = 0;
    float lvIn[2] {}, lvOut[2] {};

    nhrack::PillOverlay pills;                        // pastilles de valeur, au-dessus de tout (déclaré avant les potards)
    MmUi::ChainStrip chain;
    MmUi::Meters meters;
    std::vector<std::unique_ptr<MmUi::Page>> pages;   // une par module + analyse (dernière)
    MmUi::Page* pageFor (int m) const;
    MmUi::Knob inKnob, ceilKnob;
    std::vector<std::unique_ptr<MmUi::Knob>> macros;
    std::vector<std::unique_ptr<MmUi::Chip>> chips;  // chips de la façade (entrée, sortie, écoute, A/B)
    static constexpr int kAnalysis = MasterMixProcessor::numModules;   // indice de la page d'analyse

private:
    friend int main (int, char**);                       // outil de captures (tools/render)
    void timerCallback() override;
    static int scaleWidth (int idx);               // largeur de la fenetre a chaque taille du menu
    void useSoftwareRenderer();
    void trackHostWindow();
    void prevNextPreset (int dir);
    void loadPresetFile (const juce::File&);
    void savePreset();
    void loadPreset();
    void loadReference();
    void buildPages();
    void layoutChip (MmUi::Chip* c, juce::Rectangle<float> r);
    std::vector<std::pair<MmUi::Chip*, juce::Rectangle<float>>> chipRects;

    std::unique_ptr<juce::Drawable> logo;
    NineHandsSize::HostLock hostLock;
    NineHandsSize::SizeKeeper sizeKeeper;
    const bool fsChild;
    struct FullScreenWindow; std::unique_ptr<FullScreenWindow> fullScreen;
    int lastPresetSerial = 0;
    void* lastPeer = nullptr;
    double lastRendererCheck = 0, lastPaint = 0, pendingSince = 0;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::String status;

    juce::String lastStatusDrawn;      // texte affiché au dernier dessin (redessin quand il change)
    double statusTime = -10.0;
    float statusAlpha = 0.0f;
    juce::Rectangle<float> pill() const, pillPrev() const, pillNext() const, powerRect() const;
    std::vector<float> lastVals;
    float powerGlow = 1.0f;
    int lastGlow = -1, lastLatency = -1, lastSelected = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MasterMixEditor)
};
