#include "MainComponent.h"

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
    idScaleBase = 100,
    idHelp = 200,
    idAbout
};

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
    startTimer (1000); // hot-plugged MIDI ports, PC capture status
    setInputSource (inputSource.load());

    setSize (sizeForScale (panelScale).x, sizeForScale (panelScale).y);
}

MainComponent::~MainComponent()
{
    saveState();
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
    enableAllMidiInputs();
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
    return { juce::String::fromUTF8 ("Uređaj"), "Prikaz", juce::String::fromUTF8 ("Pomoć") };
}

juce::PopupMenu MainComponent::getMenuForIndex (int index, const juce::String&)
{
    juce::PopupMenu m;
    if (index == 0)
    {
        m.addItem (idAudioSettings, juce::String::fromUTF8 ("Audio i MIDI postavke..."));
        m.addSeparator();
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
#if ! JUCE_MAC
        m.addSeparator();
        m.addItem (idQuit, "Izlaz");
#endif
    }
    else if (index == 1)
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
    switch (id)
    {
        case idAudioSettings: showAudioSettings(); break;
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
                juce::String::fromUTF8 ("Emulacija sampler/efekt jedinice iz 2001.\n"
                                        "Verzija 1.0\n\n"
                                        "Interna memorija i postavke spremaju se automatski pri izlasku u:\n")
                    + stateDir().getFullPathName());
            break;
        default: break;
    }
}

void MainComponent::showAudioSettings()
{
    auto* sel = new juce::AudioDeviceSelectorComponent (deviceManager, 0, 2, 0, 2, true, false, true, false);
    sel->setSize (520, 460);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (sel);
    o.dialogTitle = juce::String::fromUTF8 ("Audio i MIDI postavke");
    o.dialogBackgroundColour = juce::Colour (0xff2a2a2e);
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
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
            "MIDI\n"
            "  Note 36-67 (kanal 1) sviraju padove.\n"
            "  MIDI Sync (drži TIME/BPM pri uključivanju, CTRL 1, TIME/BPM):\n"
            "  Aut = tempo po MIDI clocku, Start/Stop pokreću/zaustavljaju pattern\n"
            "        (odaberi ga s REMAIN + pad uz upaljen PATTERN SELECT);\n"
            "  tMp = samo tempo, pattern pokrećeš padom, CANCEL ga zaustavlja;\n"
            "  oFF = MIDI clock se ne prima."));
}
