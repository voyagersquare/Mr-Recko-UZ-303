#include "MainComponent.h"

#include <set>

using namespace uz;

namespace
{
enum MenuIds
{
    idAudioSettings = 1,
    idImport,
    idCardFolder,
    idOpenCard,
    idPower,
    idQuit,
    idSrcCard,
    idSrcPc,
    idSrcBoth,
    idMarkSnap,
    idMidiSettings,
    idOpen,
    idSave,
    idSaveAs,
    idSaveSample,
    idClearRecent,
    idMidiLearn,
    idArranger,
    idScaleBase = 100,
    idHelp = 200,
    idAbout,
    idRecentBase = 300
};

const char* kProjectExt = ".uz303";

const float scales[] = { 0.5f, 0.65f, 0.8f, 1.0f, 1.25f, 1.5f };
} // namespace

MainComponent::MainComponent()
{
    addAndMakeVisible (panel);

#if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu (this);
#else
    menuBar = std::make_unique<juce::MenuBarComponent> (this);
    addAndMakeVisible (*menuBar);
#endif

    // ---- restore memory + settings --------------------------------------------
    std::unique_ptr<juce::XmlElement> audioState;
    {
        auto mem = stateDir().getChildFile ("internal-memory.uz303");
        if (mem.existsAsFile())
        {
            juce::FileInputStream in (mem);
            if (in.openedOk())
            {
                auto t = juce::ValueTree::readFromStream (in);
                if (t.isValid()) device.loadInternal (t);
            }
        }
        if (auto xml = juce::XmlDocument::parse (stateDir().getChildFile ("settings.xml")))
        {
            panelScale = (float) xml->getDoubleAttribute ("scale", panelScale);
            inputSource = juce::jlimit (0, 2, xml->getIntAttribute ("inputSource", SourceCard));
            device.setMarkSnap (xml->getBoolAttribute ("markSnap", true));
            if (auto* a = xml->getChildByName ("DEVICESETUP")) audioState = std::make_unique<juce::XmlElement> (*a);
            for (auto* m : xml->getChildWithTagNameIterator ("KNOWNMIDI"))
                openedMidiInputs.add (m->getStringAttribute ("id"));
            recentProjects.setMaxNumberOfItems (10);
            recentProjects.restoreFromString (xml->getStringAttribute ("recentProjects"));
            if (auto* mm = xml->getChildByName ("MIDIMAP")) mapper.fromTree (juce::ValueTree::fromXml (*mm));
            if (auto* ex = xml->getChildByName ("EXPORT")) exportSettings = uz::ExportSettings::fromTree (juce::ValueTree::fromXml (*ex));
            const auto last = xml->getStringAttribute ("project");
            if (last.isNotEmpty() && juce::File::isAbsolutePath (last) && juce::File (last).existsAsFile())
                currentProject = juce::File (last);
        }
    }

    // ---- audio + MIDI ---------------------------------------------------------------
    auto err = deviceManager.initialise (2, 2, audioState.get(), true);
    if (err.isNotEmpty() && audioState != nullptr)
        deviceManager.initialise (2, 2, nullptr, true);
    deviceManager.addAudioCallback (this);
    deviceManager.addMidiInputDeviceCallback ({}, this);
    deviceManager.addChangeListener (this);
    enableAllMidiInputs();

    // MIDI Learn: the panel picks the control, the next note / CC from a controller binds to it
    panel.onLearnButton = [this] (Btn b)
    {
        mapper.startLearnButton (b);
        if (midiWindow) midiWindow->content().setLearnStatus (juce::String::fromUTF8 ("Čekam kontroler za: ") + MidiMapper::targetName (b));
    };
    panel.onLearnKnob = [this] (int k)
    {
        mapper.startLearnKnob (k);
        if (midiWindow) midiWindow->content().setLearnStatus (juce::String::fromUTF8 ("Čekam gumb / fader za: ") + MidiMapper::knobName (k));
    };
    // (the safe pointer is made here, on the message thread; onLearned runs on the MIDI thread)
    mapper.onLearned = [safeThis = juce::Component::SafePointer<MainComponent> (this)] (const juce::String& msg)
    {
        juce::MessageManager::callAsync ([safe = safeThis, msg]
        {
            if (safe == nullptr) return;   // app closed meanwhile
            safe->panel.clearLearnTarget();
            if (safe->midiWindow) safe->midiWindow->content().setLearnStatus (juce::String::fromUTF8 ("Naučeno: ") + msg);
            safe->saveState();
        });
    };

    updateLedOutputs();
    startTimer (50); // controller LEDs; every second: hot-plugged MIDI ports, PC capture status
    setInputSource (inputSource.load());

    setSize (sizeForScale (panelScale).x, sizeForScale (panelScale).y);
}

MainComponent::~MainComponent()
{
    saveState();
    mapper.onLearned = nullptr;
    midiWindow = nullptr;
    audioWindow = nullptr;
    arrangerWindow = nullptr;
    for (auto& o : ledOuts)   // controller LEDs off on exit
        if (o.second != nullptr)
        {
            std::vector<juce::MidiMessage> msgs;
            mapper.collectFeedback (o.first, msgs, true, true);
            for (auto& m : msgs) o.second->sendMessageNow (m);
        }
    ledOuts.clear();
    pcCapture.stop();
    deviceManager.removeChangeListener (this);
    deviceManager.removeMidiInputDeviceCallback ({}, this);
    deviceManager.removeAudioCallback (this);
    deviceManager.closeAudioDevice();
#if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu (nullptr);
#endif
}

juce::File MainComponent::stateDir() const
{
    auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Mr Recko UZ-303");
    d.createDirectory();
    return d;
}

void MainComponent::saveState()
{
    {
        auto t = device.saveInternal();
        juce::TemporaryFile tmp (stateDir().getChildFile ("internal-memory.uz303"));
        {
            juce::FileOutputStream out (tmp.getFile());
            if (out.openedOk()) t.writeToStream (out);
        }
        tmp.overwriteTargetFileWithTemporary();
    }
    juce::XmlElement xml ("UZ303SETTINGS");
    xml.setAttribute ("scale", (double) panelScale);
    xml.setAttribute ("inputSource", inputSource.load());
    xml.setAttribute ("markSnap", device.getMarkSnap());
    if (auto a = deviceManager.createStateXml()) xml.addChildElement (a.release());
    for (auto& id : openedMidiInputs) xml.createNewChildElement ("KNOWNMIDI")->setAttribute ("id", id);
    xml.setAttribute ("recentProjects", recentProjects.toString());
    xml.setAttribute ("project", currentProject.getFullPathName());
    if (auto mm = mapper.toTree().createXml()) xml.addChildElement (mm.release());
    if (auto ex = exportSettings.toTree().createXml()) xml.addChildElement (ex.release());
    xml.writeTo (stateDir().getChildFile ("settings.xml"));
}

// =========================================================================
juce::Point<int> MainComponent::sizeForScale (float s) const
{
    return { juce::roundToInt (panel.getPanelWidth() * s),
             juce::roundToInt (panel.getPanelHeight() * s) + (menuBar ? menuHeight : 0) };
}

void MainComponent::setPanelScale (float s)
{
    panelScale = s;
    auto sz = sizeForScale (s);
    setSize (sz.x, sz.y);
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff17171a));
}

void MainComponent::resized()
{
    auto area = getLocalBounds();
    if (menuBar) menuBar->setBounds (area.removeFromTop (menuHeight));
    const float s = std::min ((float) area.getWidth() / panel.getPanelWidth(), (float) area.getHeight() / panel.getPanelHeight());
    if (s <= 0) return;
    panelScale = s;
    panel.setBounds (juce::Rectangle<int> (juce::roundToInt (panel.getPanelWidth() * s), juce::roundToInt (panel.getPanelHeight() * s))
                         .withCentre (area.getCentre()));
}

// =========================================================================
void MainComponent::audioDeviceAboutToStart (juce::AudioIODevice* d)
{
    const double sr = d->getCurrentSampleRate();
    const int bs = d->getCurrentBufferSizeSamples();
    work.setSize (2, std::max (bs, 2048));
    midiBlock.ensureSize (4096);
    midiCollector.reset (sr);
    device.prepare (sr, bs);
    // render -> speaker: one buffer plus what the driver reports (MARK uses this to find
    // the spot that was actually heard when it was pressed)
    device.setOutputLatency (d->getOutputLatencyInSamples() + bs);
    const bool rateChanged = std::abs (currentRate.exchange (sr) - sr) > 0.5;
    if (rateChanged && inputSource.load() != SourceCard)
        juce::MessageManager::callAsync ([this] { setInputSource (inputSource.load()); });
}

void MainComponent::audioDeviceStopped() {}

void MainComponent::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                                      int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    if (numSamples > work.getNumSamples()) work.setSize (2, numSamples, false, false, true);
    juce::AudioBuffer<float> buf (work.getArrayOfWritePointers(), 2, numSamples);

    // LINE IN / MIC: mono input feeds both channels
    for (int ch = 0; ch < 2; ++ch)
    {
        const float* src = nullptr;
        if (numIn > 0) src = in[std::min (ch, numIn - 1)];
        if (src != nullptr) buf.copyFrom (ch, 0, src, numSamples);
        else buf.clear (ch, 0, numSamples);
    }

    // ... or / and whatever the computer is playing
    const int src = inputSource.load();
    if (src != SourceCard)
        pcCapture.read (buf.getWritePointer (0), buf.getWritePointer (1), numSamples, src == SourceBoth);

    midiBlock.clear();
    midiCollector.removeNextBlockOfMessages (midiBlock, numSamples);

    // MIDI clock: tempo whenever clock arrives, transport between Start/Continue and Stop
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    const double sinceTick = nowMs - lastClockMs.load();
    const bool clockPresent = clockBpm.load() > 0.0 && sinceTick < 400.0;
    bool running = clockRunning.load() && sinceTick < 1000.0; // cable pulled / master gone
    double ppq = clockPpq.load();
    if (clockPresent)
    {
        // between two clock ticks: interpolate (a tick is only 1/24 of a beat)
        const double tickMs = 60000.0 / (clockBpm.load() * 24.0);
        ppq += juce::jlimit (0.0, 1.0, sinceTick / tickMs) / 24.0;
    }
    device.processBlock (buf, midiBlock, running, clockPresent ? clockBpm.load() : 0.0, ppq);

    for (int ch = 0; ch < numOut; ++ch)
        if (out[ch] != nullptr)
            juce::FloatVectorOperations::copy (out[ch], buf.getReadPointer (std::min (ch, 1)), numSamples);
}

void MainComponent::handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& m)
{
    const bool clockMsg = m.isMidiClock() || m.isMidiStart() || m.isMidiContinue() || m.isMidiStop()
                          || m.isSongPositionPointer();
    if (clockMsg)
    {
        const juce::ScopedLock sl (clockLock);
        const double now = juce::Time::getMillisecondCounterHiRes();
        // follow one master only: a second port sending clock would double the tempo
        if (clockSource != nullptr && source != clockSource && now - lastClockMs.load() < 2000.0) return;
        clockSource = source;

        if (m.isMidiClock())
        {
            const double last = lastClockMs.exchange (now);
            if (now - last > 250.0) tickCount = 0;           // clock (re)started: forget old ticks
            tickTimes[(size_t) (tickCount % kTickWindow)] = now;
            ++tickCount;
            // tempo over the last two beats: steady even with jittery MIDI drivers
            const int span = (int) std::min<int64_t> (tickCount - 1, kTickWindow - 1);
            if (span >= 6)
            {
                const double first = tickTimes[(size_t) ((tickCount - 1 - span) % kTickWindow)];
                const double bpm = 60000.0 * span / (24.0 * (now - first));
                clockBpm = juce::jlimit (20.0, 300.0, bpm);
            }
            // song position counts every tick: patterns started from a pad lock to it too
            clockTicks += 1.0;
            clockPpq = clockTicks / 24.0;
            return;
        }
        if (m.isMidiStart())
        {
            clockTicks = 0;
            clockPpq = 0.0;
            lastClockMs = now;
            clockRunning = true;
            return;
        }
        if (m.isMidiContinue()) { lastClockMs = now; clockRunning = true; return; }
        if (m.isMidiStop()) { clockRunning = false; return; }
        // song position pointer (sixteenths)
        clockTicks = m.getSongPositionPointerMidiBeat() * 6.0;
        clockPpq = clockTicks / 24.0;
        return;
    }
    if (m.isActiveSense() || m.isSysEx()) return;
    // controller profiles / MIDI Learn first; whatever they don't use is the unit's MIDI IN
    if (source != nullptr && mapper.handle (source->getName(), m)) return;
    midiCollector.addMessageToQueue (m);
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*) {}

void MainComponent::enableAllMidiInputs()
{
    for (auto& d : juce::MidiInput::getAvailableDevices())
    {
        if (openedMidiInputs.contains (d.identifier)) continue; // user decides in the settings
        openedMidiInputs.add (d.identifier);
        deviceManager.setMidiInputDeviceEnabled (d.identifier, true);
    }
}

void MainComponent::timerCallback()
{
    sendLedFeedback (false);
    if (++timerTicks % 20 != 0) return;
    if (timerTicks % 100 == 0) sendLedFeedback (true);   // controller replugged / reset: refresh
    enableAllMidiInputs();
    updateLedOutputs();
    if (pcCapture.getState() == SystemAudioCapture::State::Failed && ! pcErrorShown)
    {
        pcErrorShown = true;
        const auto msg = juce::String::fromUTF8 (pcCapture.getError().c_str());
        setInputSource (SourceCard);
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                juce::String::fromUTF8 ("Zvuk s računala"), msg);
    }
}

void MainComponent::setInputSource (int source)
{
    if (source != SourceCard && ! SystemAudioCapture::isSupportedPlatform()) source = SourceCard;
    inputSource = source;
    // the computer's own audio is already audible: don't monitor it a second time
    device.setInputMonitor (source == SourceCard);
    if (source == SourceCard)
    {
        pcCapture.stop();
        return;
    }
    pcErrorShown = false;
    double sr = currentRate.load();
    if (sr <= 0)
        if (auto* d = deviceManager.getCurrentAudioDevice()) sr = d->getCurrentSampleRate();
    pcCapture.start (sr > 0 ? sr : 48000.0);
}

// =========================================================================
juce::StringArray MainComponent::getMenuBarNames()
{
    return { "File", juce::String::fromUTF8 ("Uređaj"), "Prikaz", juce::String::fromUTF8 ("Pomoć") };
}

juce::PopupMenu MainComponent::getMenuForIndex (int index, const juce::String&)
{
    juce::PopupMenu m;
    if (index == 0)
    {
        auto item = [&] (int id, const juce::String& text, const juce::String& key = {}, bool enabled = true)
        {
            juce::PopupMenu::Item it (text);
            it.itemID = id;
            it.isEnabled = enabled;
            if (key.isNotEmpty()) it.shortcutKeyDescription = key;
            m.addItem (it);
        };
        item (idOpen, juce::String::fromUTF8 ("Open... (otvori projekt)"), "Ctrl+O");
        juce::PopupMenu recent;
        recentProjects.removeNonExistentFiles();
        recentProjects.createPopupMenuItems (recent, idRecentBase, true, true);
        if (recentProjects.getNumFiles() > 0)
        {
            recent.addSeparator();
            recent.addItem (idClearRecent, juce::String::fromUTF8 ("Očisti popis"));
        }
        m.addSubMenu ("Open recent project", recent, recentProjects.getNumFiles() > 0);
        m.addSeparator();
        item (idSave, "Save project" + (currentProject != juce::File() ? " (" + currentProject.getFileName() + ")" : juce::String()), "Ctrl+S");
        item (idSaveAs, "Save project as...", "Ctrl+Shift+S");
        item (idSaveSample, juce::String::fromUTF8 ("Save as... (trenutni pad kao WAV)"), "Ctrl+E");
        m.addSeparator();
        item (idArranger, juce::String::fromUTF8 ("Open arranger window... (pattern aranžer, Export song)"), "Ctrl+R");
        m.addSeparator();
        item (idAudioSettings, "Audio settings...");
        item (idMidiSettings, juce::String::fromUTF8 ("MIDI settings... (kontroleri, MIDI Learn)"));
        m.addItem (idMidiLearn, "MIDI Learn", true, panel.isLearnMode());
#if ! JUCE_MAC
        m.addSeparator();
        item (idQuit, "Izlaz", "Alt+F4");
#endif
    }
    else if (index == 1)
    {
        const bool pcOk = SystemAudioCapture::isSupportedPlatform();
        const int src = inputSource.load();
        m.addSectionHeader (juce::String::fromUTF8 ("Ulaz za sempliranje (LINE IN / MIC)"));
        m.addItem (idSrcCard, juce::String::fromUTF8 ("Ulaz zvučne kartice"), true, src == SourceCard);
        m.addItem (idSrcPc, juce::String::fromUTF8 ("Zvuk s računala (sve što svira na PC-u)")
                                + (pcOk ? "" : " - samo Windows"), pcOk, src == SourcePc);
        m.addItem (idSrcBoth, juce::String::fromUTF8 ("Zvučna kartica + zvuk s računala"), pcOk, src == SourceBoth);
        m.addSeparator();
        m.addItem (idMarkSnap, juce::String::fromUTF8 ("MARK: precizno poravnanje na udarac / prolaz kroz nulu"),
                   true, device.getMarkSnap());
        m.addSeparator();
        m.addItem (idImport, juce::String::fromUTF8 ("Uvezi zvukove (WAV/AIFF) u trenutnu banku..."));
        m.addItem (idCardFolder, juce::String::fromUTF8 ("Mapa memorijske kartice..."));
        m.addItem (idOpenCard, juce::String::fromUTF8 ("Otvori mapu kartice"));
        m.addSeparator();
        m.addItem (idPower, "POWER (uklj. / isklj.)", true, device.isPowered());
    }
    else if (index == 2)
    {
        for (int i = 0; i < (int) std::size (scales); ++i)
            m.addItem (idScaleBase + i, juce::String (juce::roundToInt (scales[i] * 100)) + " %", true,
                       std::abs (panelScale - scales[i]) < 0.02f);
    }
    else
    {
        m.addItem (idHelp, "Upute za rukovanje");
        m.addItem (idAbout, "O programu");
    }
    return m;
}

void MainComponent::menuItemSelected (int id, int)
{
    if (id >= idScaleBase && id < idScaleBase + (int) std::size (scales))
    {
        auto s = scales[id - idScaleBase];
        if (auto* area = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds()))
            s = std::min (s, (float) (area->userBounds.getHeight() - 60 - (menuBar ? menuHeight : 0)) / panel.getPanelHeight());
        setPanelScale (s);
        return;
    }
    if (id >= idRecentBase && id < idRecentBase + 50)
    {
        openProject (recentProjects.getFile (id - idRecentBase));
        return;
    }
    switch (id)
    {
        case idOpen: openProjectDialog(); break;
        case idSave: saveProject(); break;
        case idSaveAs: saveProjectAs(); break;
        case idSaveSample: saveSampleAs(); break;
        case idClearRecent: recentProjects.clear(); saveState(); break;
        case idAudioSettings: showAudioSettings(); break;
        case idMidiSettings: showMidiSettings(); break;
        case idMidiLearn: setLearnMode (! panel.isLearnMode()); break;
        case idArranger: showArranger(); break;
        case idSrcCard: setInputSource (SourceCard); break;
        case idSrcPc: setInputSource (SourcePc); break;
        case idSrcBoth: setInputSource (SourceBoth); break;
        case idMarkSnap: device.setMarkSnap (! device.getMarkSnap()); break;
        case idImport: importFiles(); break;
        case idCardFolder: chooseCardFolder(); break;
        case idOpenCard:
        {
            auto f = device.getCardFolder();
            f.createDirectory();
            f.startAsProcess();
            break;
        }
        case idPower: device.togglePower(); break;
        case idQuit: juce::JUCEApplication::getInstance()->systemRequestedQuit(); break;
        case idHelp: showHelp(); break;
        case idAbout:
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Mr. Recko UZ-303",
                juce::String::fromUTF8 ("Emulacija sampler/efekt jedinice iz 2001.\nVerzija ")
                    + juce::JUCEApplication::getInstance()->getApplicationVersion()
                    + juce::String::fromUTF8 ("\n\nInterna memorija i postavke spremaju se automatski pri izlasku u:\n")
                    + stateDir().getFullPathName());
            break;
        default: break;
    }
}

bool MainComponent::keyPressed (const juce::KeyPress& k)
{
    const auto mods = k.getModifiers();
    if (! mods.isCommandDown()) return false;
    const auto c = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) k.getKeyCode());
    if (c == 'o') { openProjectDialog(); return true; }
    if (c == 's') { if (mods.isShiftDown()) saveProjectAs(); else saveProject(); return true; }
    if (c == 'e') { saveSampleAs(); return true; }
    if (c == 'r') { showArranger(); return true; }
    return false;
}

// =========================================================================
namespace
{
// a window that just closes itself (settings dialogs that are not modal)
class ToolWindow : public juce::DocumentWindow
{
public:
    ToolWindow (const juce::String& title, juce::Component* content, std::function<void()> closed)
        : juce::DocumentWindow (title, juce::Colour (0xff2a2a2e), juce::DocumentWindow::closeButton), onClosed (std::move (closed))
    {
        setUsingNativeTitleBar (true);
        setContentOwned (content, true);
        setResizable (false, false);
    }
    void closeButtonPressed() override
    {
        if (onClosed) juce::MessageManager::callAsync (onClosed);
    }
    std::function<void()> onClosed;
};
} // namespace

void MainComponent::showAudioSettings()
{
    if (audioWindow != nullptr)
    {
        audioWindow->toFront (true);
        return;
    }
    // audio only: MIDI inputs and controllers have their own window
    auto* sel = new juce::AudioDeviceSelectorComponent (deviceManager, 0, 2, 0, 2, false, false, true, false);
    sel->setSize (540, 420);
    audioWindow = std::make_unique<ToolWindow> ("Audio settings", sel, [this] { audioWindow = nullptr; saveState(); });
    audioWindow->centreAroundComponent (this, audioWindow->getWidth(), audioWindow->getHeight());
    audioWindow->setVisible (true);
}

void MainComponent::showMidiSettings()
{
    if (midiWindow == nullptr)
    {
        midiWindow = std::make_unique<MidiSettingsWindow> (deviceManager, mapper);
        midiWindow->onClose = [this]
        {
            juce::MessageManager::callAsync ([this]
            {
                setLearnMode (false);
                midiWindow = nullptr;
                saveState();
            });
        };
        midiWindow->content().onLearnModeChanged = [this] (bool on) { setLearnMode (on); };
        midiWindow->content().onChanged = [this] { updateLedOutputs(); saveState(); };
        midiWindow->content().setLearnActive (panel.isLearnMode());
        // next to the unit when there is room, so the panel stays clickable for MIDI Learn
        const auto b = getScreenBounds();
        auto area = b;
        if (auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (b)) area = d->userBounds.toNearestInt();
        int x = b.getRight() + 8;
        if (x + midiWindow->getWidth() > area.getRight()) x = b.getX() - midiWindow->getWidth() - 8;
        if (x < area.getX()) x = area.getRight() - midiWindow->getWidth();
        midiWindow->setTopLeftPosition (x, std::max (area.getY(), b.getY() + 40));
        midiWindow->setVisible (true);
    }
    midiWindow->toFront (true);
}

void MainComponent::showArranger()
{
    if (arrangerWindow == nullptr)
    {
        arrangerWindow = std::make_unique<ArrangerWindow> (device, exportSettings);
        arrangerWindow->onClose = [this]
        {
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
            {
                if (safe == nullptr) return;
                safe->arrangerWindow = nullptr;
                safe->saveState();
            });
        };
        arrangerWindow->onSettingsChanged = [this] { saveState(); };
        // under the unit when there is room
        const auto b = getScreenBounds();
        auto area = b;
        if (auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (b)) area = d->userBounds.toNearestInt();
        const int w = std::min (arrangerWindow->getWidth(), area.getWidth());
        int x = juce::jlimit (area.getX(), std::max (area.getX(), area.getRight() - w), b.getCentreX() - w / 2);
        int y = b.getBottom() + 8;
        if (y + arrangerWindow->getHeight() > area.getBottom()) y = area.getBottom() - arrangerWindow->getHeight() - 8;
        arrangerWindow->setBounds (x, y, w, arrangerWindow->getHeight());
        arrangerWindow->setVisible (true);
    }
    arrangerWindow->toFront (true);
}

void MainComponent::setLearnMode (bool on)
{
    panel.setLearnMode (on);
    if (! on) mapper.stopLearn();
    if (midiWindow) midiWindow->content().setLearnActive (on);
    if (on && midiWindow == nullptr) showMidiSettings();
}

// ---- controller LEDs (MPC Studio MK2) ---------------------------------------
void MainComponent::updateLedOutputs()
{
    const auto outputs = juce::MidiOutput::getAvailableDevices();
    std::set<juce::String> wanted;
    for (auto& in : juce::MidiInput::getAvailableDevices())
    {
        if (! deviceManager.isMidiInputDeviceEnabled (in.identifier) || ! mapper.hasFeedback (in.name)) continue;
        wanted.insert (in.name);
        if (ledOuts.count (in.name) > 0 && ledOuts[in.name] != nullptr) continue;

        // the output with the same name, else one of the same controller ("Public" port first)
        const auto profile = mapper.profileFor (in.name);
        const juce::MidiDeviceInfo* best = nullptr;
        int bestScore = 0;
        for (auto& o : outputs)
        {
            int score = 0;
            if (o.name == in.name) score = 100;
            else if (mapper.autoProfileFor (o.name) == profile && profile != "sp303") score = 10;
            if (score > 0 && o.name.containsIgnoreCase ("public")) score += 5;
            if (score > 0 && o.name.containsIgnoreCase ("private")) score -= 5;
            if (score > bestScore) { bestScore = score; best = &o; }
        }
        if (best != nullptr)
        {
            ledOuts[in.name] = juce::MidiOutput::openDevice (best->identifier);
            if (ledOuts[in.name] != nullptr)
            {
                std::vector<juce::MidiMessage> msgs;
                mapper.collectFeedback (in.name, msgs, true);
                for (auto& msg : msgs) ledOuts[in.name]->sendMessageNow (msg);
            }
        }
    }
    for (auto it = ledOuts.begin(); it != ledOuts.end();)
        it = wanted.count (it->first) == 0 ? ledOuts.erase (it) : std::next (it);
}

void MainComponent::sendLedFeedback (bool force)
{
    for (auto& o : ledOuts)
    {
        if (o.second == nullptr) continue;
        std::vector<juce::MidiMessage> msgs;
        mapper.collectFeedback (o.first, msgs, force);
        for (auto& msg : msgs) o.second->sendMessageNow (msg);
    }
}

// ---- projects ---------------------------------------------------------------
juce::String MainComponent::getWindowTitle() const
{
    juce::String t ("Mr Recko UZ-303");
    if (currentProject != juce::File()) t << " - " << currentProject.getFileNameWithoutExtension();
    return t;
}

void MainComponent::projectChanged()
{
    if (currentProject != juce::File()) recentProjects.addFile (currentProject);
    if (onTitleChanged) onTitleChanged (getWindowTitle());
    menuItemsChanged();
    saveState();
}

void MainComponent::openProjectDialog()
{
    auto dir = currentProject != juce::File() ? currentProject.getParentDirectory()
                                              : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    chooser = std::make_unique<juce::FileChooser> ("Open project", dir, juce::String ("*") + kProjectExt);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f.existsAsFile()) openProject (f);
                          });
}

void MainComponent::openProject (const juce::File& f)
{
    auto fail = [&] (const juce::String& why)
    {
        recentProjects.removeFile (f);
        menuItemsChanged();
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Open project",
                                                f.getFullPathName() + "\n\n" + why);
    };
    juce::FileInputStream in (f);
    if (! in.openedOk()) { fail (juce::String::fromUTF8 ("Datoteka se ne može otvoriti.")); return; }
    juce::GZIPDecompressorInputStream gz (&in, false);
    auto tree = juce::ValueTree::readFromStream (gz);
    // a card folder per project, so projects never overwrite each other's banks C / D
    auto cardFolder = stateDir().getChildFile ("Projects")
                          .getChildFile (juce::File::createLegalFileName (f.getFileNameWithoutExtension()) + "-"
                                         + juce::String::toHexString (f.getFullPathName().hashCode()).paddedLeft ('0', 8) + "-card");
    stateDir().getChildFile ("Projects").createDirectory();
    if (! tree.isValid() || ! device.loadProject (tree, cardFolder))
    {
        fail (juce::String::fromUTF8 ("Ovo nije projekt Mr Recko UZ-303 ili je datoteka oštećena."));
        return;
    }
    currentProject = f;
    projectChanged();
    device.flashText ("LoA", 1.0);
}

bool MainComponent::saveProjectTo (const juce::File& f)
{
    auto tree = device.saveProject();
    juce::TemporaryFile tmp (f);
    {
        juce::FileOutputStream out (tmp.getFile());
        if (! out.openedOk()) return false;
        {
            juce::GZIPCompressorOutputStream gz (out, 6);
            tree.writeToStream (gz);
            gz.flush();
        }
        out.flush();
        if (out.getStatus().failed()) return false;
    }
    return tmp.overwriteTargetFileWithTemporary();
}

void MainComponent::saveProject()
{
    if (currentProject == juce::File()) { saveProjectAs(); return; }
    if (! saveProjectTo (currentProject))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Save project",
                                                juce::String::fromUTF8 ("Spremanje nije uspjelo:\n") + currentProject.getFullPathName());
        return;
    }
    projectChanged();
    device.flashText ("SAU", 0.8);
}

void MainComponent::saveProjectAs()
{
    auto start = currentProject != juce::File()
                     ? currentProject
                     : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (juce::String ("Projekt") + kProjectExt);
    chooser = std::make_unique<juce::FileChooser> ("Save project as", start, juce::String ("*") + kProjectExt);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              f = f.withFileExtension (kProjectExt);
                              currentProject = f;
                              saveProject();
                          });
}

void MainComponent::saveSampleAs()
{
    const int slot = device.getCurrentSlot();
    if (slot < 0 || device.getSamplePoints (slot).isEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Save as",
            juce::String::fromUTF8 ("Trenutni pad je prazan. Pritisni pad sa zvukom pa ponovi (File > Save as...)."));
        return;
    }
    const auto padName = juce::String::charToString ((juce::juce_wchar) ('A' + slot / 8)) + "-" + juce::String (slot % 8 + 1);
    auto dir = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    chooser = std::make_unique<juce::FileChooser> ("Save as (WAV) - pad " + padName,
                                                   dir.getChildFile ("UZ-303 " + padName + ".wav"), "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, slot] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              f = f.withFileExtension (".wav");
                              if (device.exportSample (slot, f)) device.flashText ("SAU", 0.8);
                              else
                                  juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Save as",
                                      juce::String::fromUTF8 ("Spremanje WAV datoteke nije uspjelo:\n") + f.getFullPathName());
                          });
}

void MainComponent::chooseCardFolder()
{
    chooser = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("Mapa memorijske kartice (banke C i D)"),
                                                   device.getCardFolder());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc) {
                              auto f = fc.getResult();
                              if (f.isDirectory()) device.setCardFolder (f);
                          });
}

void MainComponent::importFiles()
{
    chooser = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("Uvezi zvukove na padove 1-8 trenutne banke"),
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   "*.wav;*.aif;*.aiff;*.flac");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& fc) {
                              int pad = 0;
                              const int bank = device.getSampleBank();
                              for (auto& f : fc.getResults())
                              {
                                  if (pad > 7) break;
                                  if (device.importAudioFile (f, bank, pad)) ++pad;
                              }
                          });
}

void MainComponent::showHelp()
{
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Upute za rukovanje",
        juce::String::fromUTF8 (
            "MIŠ\n"
            "  Lijevi klik: pritisak tipke (drži se dok držiš tipku miša).\n"
            "  Desni klik ili Ctrl + klik: tipka ostaje pritisnuta (zaključana),\n"
            "    ponovni klik je otpušta. Tako se rade kombinacije, npr.\n"
            "    REMAIN + pad (efekt na padu), CANCEL + REC, MFX + CTRL 3.\n"
            "  Gumbi: povuci gore/dolje; Shift + povlačenje = 10x finije.\n"
            "  Kotačić miša: jedan mali korak po zarezu (Shift = još finije).\n"
            "  Dvoklik na gumb = sredina.\n"
            "  Klik na natpis POWER ON na kućištu: uključi/isključi.\n"
            "  Povuci WAV/AIFF datoteke na pad: uvoz u trenutnu banku.\n\n"
            "TIPKOVNICA\n"
            "  1-8 padovi, H = HOLD, E = EXT SOURCE, Esc = CANCEL,\n"
            "  Delete = TAP TEMPO, Insert = MARK (drži + pad / efekt kao na uređaju)\n\n"
            "SEMPLIRANJE ZVUKA S RAČUNALA (Windows)\n"
            "  Uređaj > Zvuk s računala: sve što svira na PC-u (preglednik,\n"
            "  player, DAW...) dolazi na ulaz uređaja. Zatim REC, odaberi pad,\n"
            "  REC za početak i REC (ili pad) za kraj - kao s LINE IN ulazom.\n"
            "  CTRL 3 tijekom čekanja na snimanje mijenja ulaznu razinu.\n\n"
            "MARK (početna / završna točka)\n"
            "  Točka je ono mjesto koje si ČUO u trenutku pritiska (latencija\n"
            "  zvučne kartice se oduzima). Uz Uređaj > MARK: precizno poravnanje\n"
            "  početak sjeda točno na napad udarca, a kraj točno ispred sljedećeg\n"
            "  udarca (traži se +-60 ms oko pritiska); inače na prolaz kroz nulu.\n"
            "  Fino podešavanje: START/END/LEVEL + CTRL 1 / CTRL 2 (Shift = finije).\n\n"
            "FILE\n"
            "  Open / Open recent project / Save project (Ctrl+O, Ctrl+S):\n"
            "  projekt .uz303 = cijeli uređaj (banke A-D, patterni, kartica).\n"
            "  Save as... (Ctrl+E): trenutni pad kao WAV.\n\n"
            "PATTERN ARANŽER (File > Open arranger window, Ctrl+R)\n"
            "  Odaberi pattern (P1 = A-1 ... P32 = D-8), lijevi klik / povlačenje\n"
            "  slaže korake, desni klik briše. Prazan korak = 1 takt tišine.\n"
            "  PLAY / STOP (razmaknica), LOOP, Export song = WAV ili MP3.\n\n"
            "MIDI KONTROLERI (File > MIDI settings)\n"
            "  Profil se bira sam po imenu kontrolera (MPC Studio MK2, MPD26,\n"
            "  pad kontroleri 4x4 / 2x4) ili ručno. MIDI Learn: klikni kontrolu\n"
            "  na panelu, pa pritisni / okreni kontrolu na kontroleru.\n"
            "  MPC Studio MK2: < > biraju gumb, jog kotač / touch strip ga okreću.\n\n"
            "MIDI\n"
            "  Note 36-67 (kanal 1) sviraju padove (profil SP-303 original).\n"
            "  MIDI Sync (drži TIME/BPM pri uključivanju, CTRL 1, TIME/BPM):\n"
            "  Aut = tempo po MIDI clocku, Start/Stop pokreću/zaustavljaju pattern\n"
            "        (odaberi ga s REMAIN + pad uz upaljen PATTERN SELECT);\n"
            "  tMp = samo tempo, pattern pokrećeš padom, CANCEL ga zaustavlja;\n"
            "  oFF = MIDI clock se ne prima."));
}
