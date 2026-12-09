#include "ArrangerWindow.h"

using namespace uz;

namespace
{
const juce::Colour bgDark (0xff1e2126), panelBg (0xff2a2e35), textCol (0xffdfe3e8), dimText (0xff8b939e),
    accent (0xffff8a2a), groupA (0xff3a3e45), groupB (0xff4a3438);
constexpr int kMinSteps = 64;
constexpr int kMaxSteps = Device::kMaxSongSteps;

juce::String patternName (int p) { return "P" + juce::String (p + 1); }
juce::String padName (int p)
{
    return juce::String::charToString ((juce::juce_wchar) ('A' + p / 8)) + "-" + juce::String (p % 8 + 1);
}

// one colour per bank (like channel colours), lighter towards pad 8
juce::Colour patternColour (int p)
{
    static const float hues[] = { 0.07f, 0.33f, 0.58f, 0.80f };   // A orange, B green, C blue, D violet
    const float h = hues[juce::jlimit (0, 3, p / 8)];
    return juce::Colour::fromHSV (h, 0.70f, 0.62f + 0.04f * (float) (p % 8), 1.0f);
}

juce::String timeText (double s)
{
    const int t = (int) std::lround (s);
    return juce::String (t / 60) + ":" + juce::String (t % 60).paddedLeft ('0', 2);
}
} // namespace

// =============================================================================================
// a pattern chip in the palette (the "brush")
// =============================================================================================
class PatternChip : public juce::Button
{
public:
    explicit PatternChip (int p) : juce::Button (patternName (p)), index (p) {}
    bool used = false, selected = false;

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        auto c = used ? patternColour (index) : juce::Colour (0xff34383f);
        if (! selected && used) c = c.darker (0.35f);
        if (over && used) c = c.brighter (0.15f);
        if (down) c = c.darker (0.2f);
        g.setColour (c);
        g.fillRoundedRectangle (r, 3.5f);
        if (selected)
        {
            g.setColour (juce::Colours::white);
            g.drawRoundedRectangle (r.reduced (1.0f), 3.5f, 2.0f);
        }
        g.setColour (used ? juce::Colours::black.withAlpha (0.85f) : dimText.darker (0.5f));
        g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        g.drawText (getName(), getLocalBounds(), juce::Justification::centred, false);
    }

private:
    int index;
};

// =============================================================================================
// the row of steps
// =============================================================================================
class StepRow : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit StepRow (Device& d) : dev (d) {}

    std::vector<int> steps;                  // -1 = empty
    std::array<int, kNumSlots> bars {};      // 0 = pattern not recorded
    int brush = -1;
    int playing = -1;
    float progress = 0.0f;
    std::function<void()> onEdited, onBrushPicked;
    std::function<void (int)> onPlayFrom;

    static constexpr int stepW = 34, gap = 3, groupGap = 7, top = 18, stepH = 58;

    int stepX (int i) const { return 8 + i * (stepW + gap) + (i / 4) * groupGap; }
    int widthFor (int n) const { return stepX (n) + 8; }

    int stepAt (int x) const
    {
        for (int i = 0; i < (int) steps.size(); ++i)
            if (x >= stepX (i) - gap && x < stepX (i) + stepW + gap) return i;
        return -1;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (bgDark);
        g.setFont (juce::FontOptions (11.0f));
        for (int i = 0; i < (int) steps.size(); ++i)
        {
            const auto r = juce::Rectangle<float> ((float) stepX (i), (float) top, (float) stepW, (float) stepH);
            if (i % 4 == 0)
            {
                g.setColour (dimText);
                g.drawText (juce::String (i + 1), (int) r.getX(), 2, 40, 14, juce::Justification::left);
            }
            const int p = steps[(size_t) i];
            const bool valid = p >= 0 && bars[(size_t) p] > 0;
            juce::Colour base = (i / 4) % 2 == 0 ? groupA : groupB;
            if (p >= 0) base = valid ? patternColour (p) : juce::Colour (0xff555a62);

            // a step key: bevelled, lit when filled
            g.setGradientFill (juce::ColourGradient (base.brighter (p >= 0 ? 0.25f : 0.12f), r.getX(), r.getY(),
                                                     base.darker (0.35f), r.getX(), r.getBottom(), false));
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
            g.setColour (juce::Colours::white.withAlpha (p >= 0 ? 0.30f : 0.08f));
            g.drawLine (r.getX() + 4, r.getY() + 1.5f, r.getRight() - 4, r.getY() + 1.5f, 1.0f);

            if (p >= 0)
            {
                g.setColour (valid ? juce::Colours::black.withAlpha (0.85f) : juce::Colours::white.withAlpha (0.6f));
                g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
                g.drawText (patternName (p), r.withHeight (26).translated (0, 6), juce::Justification::centred);
                g.setFont (juce::FontOptions (10.5f));
                g.drawText (valid ? juce::String (bars[(size_t) p]) + "t" : juce::String ("?"),
                            r.withTrimmedTop (32).withHeight (16), juce::Justification::centred);
                g.setFont (juce::FontOptions (11.0f));
            }
            if (i == playing)
            {
                g.setColour (juce::Colours::white);
                g.drawRoundedRectangle (r.expanded (1.5f), 5.0f, 2.0f);
                auto bar = juce::Rectangle<float> (r.getX() + 3, r.getBottom() - 7, (r.getWidth() - 6) * progress, 4);
                g.setColour (accent);
                g.fillRoundedRectangle (bar, 2.0f);
            }
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = stepAt (e.x);
        if (i < 0) return;
        if (e.mods.isShiftDown() && steps[(size_t) i] >= 0)
        {
            brush = steps[(size_t) i];               // Shift + click: take the step's pattern
            if (onBrushPicked) onBrushPicked();
            return;
        }
        erasing = e.mods.isPopupMenu();              // right click (or Ctrl + click on a Mac)
        apply (i);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.mods.isShiftDown()) return;
        apply (stepAt (e.x));
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int i = stepAt (e.x);
        if (i >= 0 && ! e.mods.isPopupMenu() && onPlayFrom) onPlayFrom (i);
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        // wheel over a filled step: next / previous recorded pattern
        const int i = stepAt (e.x);
        if (i < 0 || steps[(size_t) i] < 0 || std::abs (w.deltaY) < 1.0e-4f)
        {
            Component::mouseWheelMove (e, w);   // scrolls the row
            return;
        }
        const int dir = w.deltaY > 0 ? -1 : 1;
        int p = steps[(size_t) i];
        for (int k = 0; k < kNumSlots; ++k)
        {
            p = (p + dir + kNumSlots) % kNumSlots;
            if (bars[(size_t) p] > 0) break;
        }
        if (bars[(size_t) p] > 0 && p != steps[(size_t) i])
        {
            steps[(size_t) i] = p;
            changed();
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int i = stepAt (e.x);
        juce::String tip;
        if (i >= 0)
        {
            const int p = steps[(size_t) i];
            tip = "Korak " + juce::String (i + 1) + ": ";
            if (p < 0) tip << juce::String::fromUTF8 ("prazno (1 takt tišine)");
            else if (bars[(size_t) p] > 0) tip << patternName (p) + " = pattern " + padName (p) + ", " + juce::String (bars[(size_t) p]) + " takt(a)";
            else tip << patternName (p) + juce::String::fromUTF8 (" - pattern ne postoji (preskače se)");
        }
        setTooltip (tip);
    }

private:
    Device& dev;
    bool erasing = false;

    void apply (int i)
    {
        if (i < 0 || i >= (int) steps.size()) return;
        const int v = erasing ? -1 : brush;
        if (! erasing && (brush < 0 || bars[(size_t) brush] == 0)) return;
        if (steps[(size_t) i] == v) return;
        steps[(size_t) i] = v;
        changed();
    }

    void changed()
    {
        repaint();
        if (onEdited) onEdited();
    }
};

// =============================================================================================
// the window content
// =============================================================================================
class ArrangerComponent : public juce::Component, private juce::Timer
{
public:
    ArrangerComponent (Device& d, ExportSettings& es) : dev (d), exportSettings (es), row (d)
    {
        title.setText (juce::String::fromUTF8 ("PATTERN ARANŽER"), juce::dontSendNotification);
        title.setFont (juce::FontOptions (16.0f, juce::Font::bold));
        title.setColour (juce::Label::textColourId, accent);
        addAndMakeVisible (title);

        play.setClickingTogglesState (false);
        play.onClick = [this] { togglePlay(); };
        play.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff3b4048));
        play.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2f8f4e));
        play.setTooltip ("PLAY / STOP (razmaknica)");
        addAndMakeVisible (play);

        loop.setButtonText ("LOOP");
        loop.setClickingTogglesState (true);
        loop.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff3b4048));
        loop.setColour (juce::TextButton::buttonOnColourId, accent.darker (0.2f));
        loop.setToggleState (dev.getSongLoop(), juce::dontSendNotification);
        loop.onClick = [this] { dev.setSongLoop (loop.getToggleState()); if (onSettingsChanged) onSettingsChanged(); };
        loop.setTooltip (juce::String::fromUTF8 ("Pjesma se ponavlja od početka"));
        addAndMakeVisible (loop);

        for (auto* l : { &tempo, &length, &position })
        {
            l->setFont (juce::FontOptions (13.0f));
            l->setColour (juce::Label::textColourId, textCol);
            addAndMakeVisible (*l);
        }

        clear.setButtonText (juce::String::fromUTF8 ("Očisti"));
        clear.onClick = [this]
        {
            auto opts = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
                            .withTitle (juce::String::fromUTF8 ("Pattern aranžer"))
                            .withMessage (juce::String::fromUTF8 ("Obrisati sve korake pjesme?"))
                            .withButton (juce::String::fromUTF8 ("Obriši"), 1)
                            .withButton ("Odustani", 0)
                            .withAssociatedComponent (this);
            confirmBox = juce::AlertWindow::showScopedAsync (opts, [safe = juce::Component::SafePointer<ArrangerComponent> (this)] (int r)
            {
                if (safe == nullptr || r == 0) return;
                std::fill (safe->row.steps.begin(), safe->row.steps.end(), -1);
                safe->edited();
            });
        };
        addAndMakeVisible (clear);

        exportButton.setButtonText ("Export song...");
        exportButton.setColour (juce::TextButton::buttonColourId, accent.darker (0.35f));
        exportButton.onClick = [this] { showExportDialog(); };
        addAndMakeVisible (exportButton);

        paletteLabel.setText ("Pattern:", juce::dontSendNotification);
        paletteLabel.setColour (juce::Label::textColourId, dimText);
        addAndMakeVisible (paletteLabel);
        for (int p = 0; p < kNumSlots; ++p)
        {
            auto* b = palette.add (new PatternChip (p));
            b->onClick = [this, p] { row.brush = p; updatePalette(); };
            addAndMakeVisible (b);
        }

        row.onEdited = [this] { edited(); };
        row.onBrushPicked = [this] { updatePalette(); };
        row.onPlayFrom = [this] (int i) { dev.playSong (i); };
        viewport.setViewedComponent (&row, false);
        viewport.setScrollBarsShown (false, true);
        viewport.setScrollBarThickness (12);
        addAndMakeVisible (viewport);

        hint.setText (juce::String::fromUTF8 (
                          "Odaberi pattern gore (P1 = A-1 ... P32 = D-8), pa lijevim klikom / povlačenjem slaži korake. "
                          "Desni klik briše korak. Korak traje koliko i njegov pattern; prazan korak = 1 takt tišine. "
                          "Dvoklik = sviraj od tog koraka, kotačić na koraku = drugi pattern, Shift + klik = uzmi pattern koraka."),
                      juce::dontSendNotification);
        hint.setFont (juce::FontOptions (12.0f));
        hint.setColour (juce::Label::textColourId, dimText);
        hint.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (hint);

        syncFromDevice (true);
        for (int p = 0; p < kNumSlots && row.brush < 0; ++p)
            if (row.bars[(size_t) p] > 0) row.brush = p;
        updatePalette();
        setWantsKeyboardFocus (true);
        setSize (1120, 262);
        startTimerHz (30);
    }

    ~ArrangerComponent() override { stopTimer(); }

    std::function<void()> onSettingsChanged;

    void paint (juce::Graphics& g) override
    {
        g.fillAll (panelBg);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRect (getLocalBounds().removeFromTop (52));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 0);
        auto bar = r.removeFromTop (52).reduced (0, 10);
        title.setBounds (bar.removeFromLeft (170));
        play.setBounds (bar.removeFromLeft (110));
        bar.removeFromLeft (8);
        loop.setBounds (bar.removeFromLeft (80));
        bar.removeFromLeft (16);
        exportButton.setBounds (bar.removeFromRight (140));
        bar.removeFromRight (8);
        clear.setBounds (bar.removeFromRight (80));
        bar.removeFromRight (12);
        tempo.setBounds (bar.removeFromLeft (110));
        length.setBounds (bar.removeFromLeft (130));
        position.setBounds (bar);

        r.removeFromTop (8);
        auto pal = r.removeFromTop (28);
        paletteLabel.setBounds (pal.removeFromLeft (62));
        const int w = std::max (24, std::min (32, (pal.getWidth() - 3 * 10) / kNumSlots - 2));
        for (int p = 0; p < kNumSlots; ++p)
        {
            if (p > 0 && p % 8 == 0) pal.removeFromLeft (10);
            palette[p]->setBounds (pal.removeFromLeft (w));
            pal.removeFromLeft (2);
        }
        r.removeFromTop (8);
        viewport.setBounds (r.removeFromTop (StepRow::top + StepRow::stepH + 8 + 12));
        row.setSize (row.widthFor ((int) row.steps.size()), StepRow::top + StepRow::stepH + 8);
        r.removeFromTop (6);
        hint.setBounds (r.reduced (0, 2));
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::spaceKey) { togglePlay(); return true; }
        return false;
    }

private:
    Device& dev;
    ExportSettings& exportSettings;
    StepRow row;
    juce::Viewport viewport;
    juce::Label title, tempo, length, position, paletteLabel, hint;
    juce::TextButton play, loop, clear, exportButton;
    juce::OwnedArray<PatternChip> palette;
    std::unique_ptr<juce::DialogWindow> exportWindow;
    std::unique_ptr<juce::FileChooser> exportChooser;
    juce::File exportDir;
    juce::ScopedMessageBox confirmBox;
    std::vector<int> lastDeviceSong;
    bool shownPlaying = false;

    class ExportJob;
    std::unique_ptr<ExportJob> job;

    void togglePlay()
    {
        if (dev.isSongPlaying()) dev.stopSong();
        else if (! dev.playSong (0))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, juce::String::fromUTF8 ("Pattern aranžer"),
                juce::String::fromUTF8 ("Nema se što svirati: stavi barem jedan snimljeni pattern u korake "
                                        "(i uključi uređaj / završi snimanje na uređaju)."));
    }

    void edited()
    {
        // grow the row while the song gets longer (always 16 free steps at the end)
        int last = -1;
        for (int i = 0; i < (int) row.steps.size(); ++i)
            if (row.steps[(size_t) i] >= 0) last = i;
        const int want = juce::jlimit (kMinSteps, kMaxSteps, ((last + 1 + 16 + 15) / 16) * 16);
        if (want != (int) row.steps.size())
        {
            row.steps.resize ((size_t) want, -1);
            resized();
        }
        std::vector<int> song (row.steps.begin(), row.steps.begin() + (last + 1));
        dev.setSong (song);
        lastDeviceSong = song;
        updateInfo();
        if (onSettingsChanged) onSettingsChanged();
    }

    void syncFromDevice (bool force)
    {
        bool barsChanged = false;
        for (int p = 0; p < kNumSlots; ++p)
        {
            const int b = dev.getPatternBars (p);
            if (b != row.bars[(size_t) p]) { row.bars[(size_t) p] = b; barsChanged = true; }
        }
        auto song = dev.getSong();
        if (force || song != lastDeviceSong)
        {
            // a project was opened (or the song changed elsewhere)
            lastDeviceSong = song;
            row.steps = song;
            int last = (int) song.size() - 1;
            row.steps.resize ((size_t) juce::jlimit (kMinSteps, kMaxSteps, ((last + 1 + 16 + 15) / 16) * 16), -1);
            loop.setToggleState (dev.getSongLoop(), juce::dontSendNotification);
            resized();
            row.repaint();
        }
        if (barsChanged)
        {
            if (row.brush >= 0 && row.bars[(size_t) row.brush] == 0) row.brush = -1;
            for (int p = 0; p < kNumSlots && row.brush < 0; ++p)
                if (row.bars[(size_t) p] > 0) row.brush = p;
            updatePalette();
            row.repaint();
        }
        if (force || barsChanged) updateInfo();
    }

    void updatePalette()
    {
        for (int p = 0; p < kNumSlots; ++p)
        {
            auto* b = palette[p];
            const bool used = row.bars[(size_t) p] > 0;
            b->setEnabled (used);
            b->used = used;
            b->selected = p == row.brush;
            b->repaint();
            b->setTooltip (patternName (p) + " = pattern " + padName (p)
                           + (used ? ", " + juce::String (row.bars[(size_t) p]) + " takt(a)" : juce::String::fromUTF8 (" (prazan - snimi ga na uređaju)")));
        }
        if (row.brush >= 0)
            paletteLabel.setText (patternName (row.brush) + ":", juce::dontSendNotification);
        else
            paletteLabel.setText ("Pattern:", juce::dontSendNotification);
        row.repaint();
    }

    void updateInfo()
    {
        tempo.setText (juce::String (dev.getPatternTempo(), 1) + " BPM", juce::dontSendNotification);
        const double secs = dev.getSongSeconds();
        length.setText (juce::String::fromUTF8 ("Trajanje ") + timeText (secs), juce::dontSendNotification);
        exportButton.setEnabled (secs > 0.0);
    }

    void timerCallback() override
    {
        syncFromDevice (false);
        const int step = dev.getSongStep();
        const float prog = dev.getSongStepProgress();
        const bool playing = step >= 0;
        if (playing != shownPlaying)
        {
            shownPlaying = playing;
            play.setToggleState (playing, juce::dontSendNotification);
            if (! playing) position.setText ({}, juce::dontSendNotification);
        }
        play.setButtonText (playing ? juce::String::fromUTF8 ("■  STOP") : juce::String::fromUTF8 ("▶  PLAY"));
        if (step != row.playing || std::abs (prog - row.progress) > 0.005f)
        {
            if (step >= 0 && step != row.playing)
            {
                // keep the playing step in view
                const int x = row.stepX (step);
                if (x < viewport.getViewPositionX() || x + StepRow::stepW > viewport.getViewPositionX() + viewport.getViewWidth())
                    viewport.setViewPosition (std::max (0, x - 40), 0);
            }
            row.playing = step;
            row.progress = prog;
            row.repaint();
            if (playing)
                position.setText ("Korak " + juce::String (step + 1) + juce::String::fromUTF8 ("  ·  ")
                                      + (row.steps[(size_t) juce::jlimit (0, (int) row.steps.size() - 1, step)] >= 0
                                             ? patternName (row.steps[(size_t) step]) : juce::String::fromUTF8 ("tišina")),
                                  juce::dontSendNotification);
        }
        static int tick = 0;
        if (++tick % 15 == 0) updateInfo();   // tempo may change on the unit
    }

    void showExportDialog();
    void startExport (const ExportSettings& s);
};

// ---- export: dialog -> file chooser -> render in a background thread with a progress bar ----
class ArrangerComponent::ExportJob : public juce::ThreadWithProgressWindow
{
public:
    ExportJob (Device& d, ExportSettings s, juce::File f, std::function<void (juce::Result, juce::File)> done)
        : juce::ThreadWithProgressWindow ("Export song", true, true), dev (d), settings (std::move (s)),
          file (std::move (f)), onDone (std::move (done))
    {
        setStatusMessage (juce::String::fromUTF8 ("Izvozim ") + file.getFileName() + " ...");
    }

    void run() override
    {
        result = exportSong (dev, settings, file, [this] (double p)
        {
            setProgress (p);
            return ! threadShouldExit();
        });
    }

    void threadComplete (bool cancelled) override
    {
        if (cancelled || result.getErrorMessage() == "cancel")
        {
            file.deleteFile();
            result = juce::Result::fail ("cancel");
        }
        if (onDone) onDone (result, file);
    }

private:
    Device& dev;
    ExportSettings settings;
    juce::File file;
    juce::Result result { juce::Result::ok() };
    std::function<void (juce::Result, juce::File)> onDone;
};

void ArrangerComponent::showExportDialog()
{
    if (dev.getSongSeconds() <= 0.0)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Export song",
            juce::String::fromUTF8 ("Aranžman je prazan: stavi barem jedan snimljeni pattern u korake."));
        return;
    }
    auto* dlg = new ExportDialog (dev, exportSettings);
    dlg->onCancel = [this]
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<ArrangerComponent> (this)]
        {
            if (safe != nullptr) safe->exportWindow = nullptr;
        });
    };
    dlg->onExport = [this] (const ExportSettings& s)
    {
        exportSettings = s;
        if (onSettingsChanged) onSettingsChanged();
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<ArrangerComponent> (this), s]
        {
            if (safe == nullptr) return;
            safe->exportWindow = nullptr;
            safe->startExport (s);
        });
    };
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (dlg);
    o.dialogTitle = "Export song";
    o.dialogBackgroundColour = panelBg;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.componentToCentreAround = this;
    exportWindow.reset (o.create());
    exportWindow->setAlwaysOnTop (true);
    exportWindow->setVisible (true);
    exportWindow->enterModalState (true, nullptr, false);
}

void ArrangerComponent::startExport (const ExportSettings& s)
{
    const bool mp3 = s.format == ExportSettings::Mp3;
    const juce::String ext = mp3 ? ".mp3" : ".wav";
    auto name = juce::File::createLegalFileName (s.title.isNotEmpty() ? s.title : juce::String ("UZ-303 pjesma"));
    if (exportDir == juce::File()) exportDir = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    exportChooser = std::make_unique<juce::FileChooser> ("Export song (" + ext.substring (1).toUpperCase() + ")",
                                                         exportDir.getChildFile (name + ext), "*" + ext);
    exportChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                    | juce::FileBrowserComponent::warnAboutOverwriting,
                                [safe = juce::Component::SafePointer<ArrangerComponent> (this), s, ext] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (safe == nullptr || f == juce::File()) return;
        f = f.withFileExtension (ext);
        safe->exportDir = f.getParentDirectory();
        safe->job = std::make_unique<ExportJob> (safe->dev, s, f, [safe] (juce::Result r, juce::File file)
        {
            if (r.wasOk())
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Export song",
                    juce::String::fromUTF8 ("Pjesma je spremljena:\n") + file.getFullPathName()
                        + "\n(" + juce::String (file.getSize() / (1024.0 * 1024.0), 1) + " MB)");
            else if (r.getErrorMessage() != "cancel")
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Export song",
                    juce::String::fromUTF8 ("Izvoz nije uspio:\n") + r.getErrorMessage());
            juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->job = nullptr; });
        });
        safe->job->launchThread();
    });
}

// =============================================================================================
// export dialog
// =============================================================================================
ExportDialog::ExportDialog (Device& d, ExportSettings& s) : device (d), settings (s)
{
    auto combo = [this] (juce::ComboBox& c, const juce::String& lbl, std::initializer_list<juce::String> items)
    {
        int id = 1;
        for (auto& i : items) c.addItem (i, id++);
        c.onChange = [this] { updateInfo(); };
        addAndMakeVisible (c);
        label (c, lbl);
    };
    auto text = [this] (juce::TextEditor& t, const juce::String& lbl, const juce::String& value)
    {
        t.setText (value, false);
        t.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff1b1e22));
        addAndMakeVisible (t);
        label (t, lbl);
    };

    combo (format, "Format", { "WAV (bez gubitaka)", "MP3" });
    combo (rate, "Frekvencija", {});
    combo (channels, "Kanali", { "Stereo", "Mono" });
    combo (bits, "Dubina (WAV)", { "16 bit", "24 bit", "32 bit float" });
    combo (mp3Mode, juce::String::fromUTF8 ("Bitrate način"), { "CBR (konstantni)", "VBR (promjenjivi)" });
    combo (bitrate, "Bitrate", { "96 kbps", "128 kbps", "160 kbps", "192 kbps", "224 kbps", "256 kbps", "320 kbps" });
    combo (vbrQuality, juce::String::fromUTF8 ("VBR kvaliteta"),
           { "V0 (~245 kbps, najbolja)", "V1 (~225 kbps)", "V2 (~190 kbps)", "V3 (~175 kbps)", "V4 (~165 kbps)",
             "V5 (~130 kbps)", "V6 (~115 kbps)", "V7 (~100 kbps)", "V8 (~85 kbps)", "V9 (~65 kbps)" });
    combo (stereoMode, "Stereo (MP3)", { "Joint stereo", "Stereo" });
    combo (encQuality, "Enkoder", { juce::String::fromUTF8 ("Najbolji (q0, sporo)"), juce::String::fromUTF8 ("Visok (q2, preporučeno)"),
                                    "Normalan (q5)", "Brz (q7)" });
    combo (repeats, "Ponavljanja", {});
    for (int i = 1; i <= 16; ++i) repeats.addItem (juce::String (i) + "x", i);
    combo (tail, "Rep na kraju", { "bez", "1 s", "2 s", "4 s", "8 s", "15 s" });

    dither.setButtonText ("Dither (za 16 bit)");
    normalize.setButtonText ("Normaliziraj na -0.3 dBFS");
    for (auto* t : { &dither, &normalize })
    {
        t->setColour (juce::ToggleButton::textColourId, textCol);
        t->onClick = [this] { updateInfo(); };
        addAndMakeVisible (*t);
    }

    text (title, "Naziv pjesme", s.title.isNotEmpty() ? s.title : juce::String ("UZ-303 pjesma"));
    text (artist, juce::String::fromUTF8 ("Izvođač"), s.artist);
    text (album, "Album", s.album);
    text (year, "Godina", s.year.isNotEmpty() ? s.year : juce::String (juce::Time::getCurrentTime().getYear()));
    text (comment, "Komentar", s.comment);
    year.setInputRestrictions (4, "0123456789");

    info.setColour (juce::Label::textColourId, accent);
    info.setFont (juce::FontOptions (13.0f));
    addAndMakeVisible (info);

    exportButton.setButtonText ("Export...");
    exportButton.setColour (juce::TextButton::buttonColourId, accent.darker (0.3f));
    exportButton.onClick = [this] { if (onExport) onExport (collect()); };
    cancelButton.setButtonText ("Odustani");
    cancelButton.onClick = [this]
    {
        if (onCancel) onCancel();
        else if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->exitModalState (0);
    };
    addAndMakeVisible (exportButton);
    addAndMakeVisible (cancelButton);

    // current settings
    format.setSelectedId (s.format == ExportSettings::Mp3 ? 2 : 1, juce::dontSendNotification);
    channels.setSelectedId (s.channels == 1 ? 2 : 1, juce::dontSendNotification);
    bits.setSelectedId (s.bitDepth == 16 ? 1 : (s.bitDepth == 32 ? 3 : 2), juce::dontSendNotification);
    mp3Mode.setSelectedId (s.vbr ? 2 : 1, juce::dontSendNotification);
    {
        static const int rates[] = { 96, 128, 160, 192, 224, 256, 320 };
        int id = 7;
        for (int i = 0; i < 7; ++i) if (rates[i] == s.bitrate) id = i + 1;
        bitrate.setSelectedId (id, juce::dontSendNotification);
    }
    vbrQuality.setSelectedId (s.vbrQuality + 1, juce::dontSendNotification);
    stereoMode.setSelectedId (s.jointStereo ? 1 : 2, juce::dontSendNotification);
    encQuality.setSelectedId (s.encoderQuality <= 0 ? 1 : s.encoderQuality <= 2 ? 2 : s.encoderQuality <= 5 ? 3 : 4, juce::dontSendNotification);
    repeats.setSelectedId (s.repeats, juce::dontSendNotification);
    {
        static const double tails[] = { 0, 1, 2, 4, 8, 15 };
        int id = 4;
        for (int i = 0; i < 6; ++i) if (std::abs (tails[i] - s.tailSeconds) < 0.01) id = i + 1;
        tail.setSelectedId (id, juce::dontSendNotification);
    }
    dither.setToggleState (s.dither, juce::dontSendNotification);
    normalize.setToggleState (s.normalize, juce::dontSendNotification);
    format.onChange = [this] { formatChanged(); };
    formatChanged();
    setSize (560, 640);
}

juce::Label* ExportDialog::label (juce::Component& c, const juce::String& text)
{
    auto* l = labels.add (new juce::Label ({}, text));
    l->setColour (juce::Label::textColourId, dimText);
    l->setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (l);
    labelFor[&c] = l;
    return l;
}

void ExportDialog::formatChanged()
{
    const bool mp3 = format.getSelectedId() == 2;
    const double cur = settings.sampleRate;
    rate.clear (juce::dontSendNotification);
    const std::vector<int> rates = mp3 ? std::vector<int> { 32000, 44100, 48000 }
                                       : std::vector<int> { 22050, 32000, 44100, 48000, 88200, 96000 };
    int sel = 0;
    for (int i = 0; i < (int) rates.size(); ++i)
    {
        rate.addItem (juce::String (rates[(size_t) i]) + " Hz", rates[(size_t) i]);
        if (std::abs (rates[(size_t) i] - cur) < 1.0) sel = rates[(size_t) i];
    }
    if (rate.getSelectedId() == 0) rate.setSelectedId (sel != 0 ? sel : 44100, juce::dontSendNotification);
    for (auto* c : { (juce::Component*) &bits, (juce::Component*) &dither })
        c->setVisible (! mp3);
    for (auto* c : { (juce::Component*) &mp3Mode, (juce::Component*) &bitrate, (juce::Component*) &vbrQuality,
                     (juce::Component*) &stereoMode, (juce::Component*) &encQuality })
        c->setVisible (mp3);
    for (auto& [c, l] : labelFor) l->setVisible (c->isVisible());
    resized();
    updateInfo();
}

ExportSettings ExportDialog::collect() const
{
    ExportSettings s = settings;
    s.format = format.getSelectedId() == 2 ? ExportSettings::Mp3 : ExportSettings::Wav;
    s.sampleRate = (double) std::max (8000, rate.getSelectedId());
    s.channels = channels.getSelectedId() == 2 ? 1 : 2;
    s.bitDepth = bits.getSelectedId() == 1 ? 16 : (bits.getSelectedId() == 3 ? 32 : 24);
    s.dither = dither.getToggleState();
    s.vbr = mp3Mode.getSelectedId() == 2;
    static const int rates[] = { 96, 128, 160, 192, 224, 256, 320 };
    s.bitrate = rates[juce::jlimit (0, 6, bitrate.getSelectedId() - 1)];
    s.vbrQuality = juce::jlimit (0, 9, vbrQuality.getSelectedId() - 1);
    s.jointStereo = stereoMode.getSelectedId() != 2;
    static const int q[] = { 0, 2, 5, 7 };
    s.encoderQuality = q[juce::jlimit (0, 3, encQuality.getSelectedId() - 1)];
    s.repeats = juce::jlimit (1, 16, repeats.getSelectedId());
    static const double tails[] = { 0, 1, 2, 4, 8, 15 };
    s.tailSeconds = tails[juce::jlimit (0, 5, tail.getSelectedId() - 1)];
    s.normalize = normalize.getToggleState();
    s.normalizeDb = -0.3;
    s.title = title.getText().trim();
    s.artist = artist.getText().trim();
    s.album = album.getText().trim();
    s.year = year.getText().trim();
    s.comment = comment.getText().trim();
    return s;
}

void ExportDialog::updateInfo()
{
    const auto s = collect();
    const double secs = device.getSongSeconds() * s.repeats + s.tailSeconds * 0.5;
    double bytes;
    if (s.format == ExportSettings::Mp3)
    {
        static const double vbrKbps[] = { 245, 225, 190, 175, 165, 130, 115, 100, 85, 65 };
        double kbps = s.vbr ? vbrKbps[s.vbrQuality] : s.bitrate;
        if (s.channels == 1) kbps *= s.vbr ? 0.6 : 1.0;
        bytes = secs * kbps * 1000.0 / 8.0;
    }
    else
        bytes = secs * s.sampleRate * s.channels * (s.bitDepth / 8.0);
    dither.setEnabled (s.bitDepth == 16);
    bitrate.setEnabled (! s.vbr);
    vbrQuality.setEnabled (s.vbr);
    info.setText (juce::String::fromUTF8 ("Trajanje oko ") + timeText (secs) + juce::String::fromUTF8 ("  ·  veličina oko ")
                      + juce::String (bytes / (1024.0 * 1024.0), 1) + " MB",
                  juce::dontSendNotification);
}

void ExportDialog::paint (juce::Graphics& g)
{
    g.fillAll (panelBg);
}

void ExportDialog::resized()
{
    auto r = getLocalBounds().reduced (16);
    auto buttons = r.removeFromBottom (34);
    cancelButton.setBounds (buttons.removeFromRight (110));
    buttons.removeFromRight (10);
    exportButton.setBounds (buttons.removeFromRight (140));
    r.removeFromBottom (8);
    info.setBounds (r.removeFromBottom (24));

    auto row = [&] (juce::Component& c, int h = 26)
    {
        if (! c.isVisible()) return;
        auto line = r.removeFromTop (h);
        if (auto it = labelFor.find (&c); it != labelFor.end())
            it->second->setBounds (line.removeFromLeft (150));
        else
            line.removeFromLeft (150);
        line.removeFromLeft (8);
        c.setBounds (line);
        r.removeFromTop (5);
    };
    row (format);
    row (rate);
    row (channels);
    row (bits);
    row (dither, 22);
    row (mp3Mode);
    row (bitrate);
    row (vbrQuality);
    row (stereoMode);
    row (encQuality);
    row (repeats);
    row (tail);
    row (normalize, 22);
    r.removeFromTop (4);
    row (title);
    row (artist);
    row (album);
    row (year);
    row (comment);
}

// =============================================================================================
ArrangerWindow::ArrangerWindow (Device& d, ExportSettings& es)
    : juce::DocumentWindow (juce::String::fromUTF8 ("Pattern aranžer - Mr Recko UZ-303"), panelBg,
                            juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton)
{
    comp = new ArrangerComponent (d, es);
    comp->onSettingsChanged = [this] { if (onSettingsChanged) onSettingsChanged(); };
    setUsingNativeTitleBar (true);
    setContentOwned (comp, true);
    setResizable (true, false);
    setResizeLimits (760, 262, 2400, 420);
}

ArrangerWindow::~ArrangerWindow() = default;

void ArrangerWindow::closeButtonPressed()
{
    if (onClose) onClose();
}
