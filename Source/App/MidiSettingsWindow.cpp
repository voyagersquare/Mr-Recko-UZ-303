#include "MidiSettingsWindow.h"

namespace
{
const juce::Colour bg (0xff232327), text (0xffe6e6e6), dim (0xff9a9aa0), accent (0xffffb020);
constexpr int rowH = 34;
}

MidiSettingsComponent::MidiSettingsComponent (juce::AudioDeviceManager& d, uz::MidiMapper& m)
    : dm (d), mapper (m)
{
    title.setText (juce::String::fromUTF8 ("MIDI ulazi i kontroleri"), juce::dontSendNotification);
    title.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    title.setColour (juce::Label::textColourId, text);
    addAndMakeVisible (title);

    auto head = [this] (juce::Label& l, const juce::String& t)
    {
        l.setText (t, juce::dontSendNotification);
        l.setFont (juce::FontOptions (12.5f));
        l.setColour (juce::Label::textColourId, dim);
        addAndMakeVisible (l);
    };
    head (headIn, juce::String::fromUTF8 ("Uključen / MIDI ulaz"));
    head (headProfile, "Profil kontrolera");
    head (headLearned, juce::String::fromUTF8 ("Naučeno"));

    noDevices.setText (juce::String::fromUTF8 ("Nije pronađen nijedan MIDI ulaz. Spoji kontroler - pojavit će se ovdje sam od sebe."),
                       juce::dontSendNotification);
    noDevices.setColour (juce::Label::textColourId, dim);
    noDevices.setJustificationType (juce::Justification::centred);
    list.addChildComponent (noDevices);

    viewport.setViewedComponent (&list, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    learn.setButtonText ("MIDI Learn");
    learn.setColour (juce::ToggleButton::textColourId, accent);
    learn.setColour (juce::ToggleButton::tickColourId, accent);
    learn.onClick = [this] { if (onLearnModeChanged) onLearnModeChanged (learn.getToggleState()); };
    addAndMakeVisible (learn);

    hint.setText (juce::String::fromUTF8 (
                      "Uključi MIDI Learn, klikni tipku, pad ili gumb na panelu UZ-303, pa pritisni tipku / pad "
                      "ili okreni gumb / fader na kontroleru. Naučeno ima prednost pred profilom. Enkoderi "
                      "(beskonačni gumbi) prepoznaju se sami kad ih okrećeš nakon učenja."),
                  juce::dontSendNotification);
    hint.setFont (juce::FontOptions (12.5f));
    hint.setColour (juce::Label::textColourId, dim);
    hint.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (hint);

    status.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    status.setColour (juce::Label::textColourId, accent);
    addAndMakeVisible (status);

    velocity.setButtonText (juce::String::fromUTF8 ("Dinamika padova (jačina udarca s kontrolera)"));
    velocity.setColour (juce::ToggleButton::textColourId, text);
    velocity.setToggleState (mapper.getVelocity(), juce::dontSendNotification);
    velocity.onClick = [this]
    {
        mapper.setVelocity (velocity.getToggleState());
        if (onChanged) onChanged();
    };
    addAndMakeVisible (velocity);

    rebuild();
    setSize (720, 470);
    startTimer (1000);
}

MidiSettingsComponent::~MidiSettingsComponent()
{
    stopTimer();
}

void MidiSettingsComponent::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.drawRect (viewport.getBounds().expanded (1));
}

void MidiSettingsComponent::resized()
{
    auto r = getLocalBounds().reduced (14);
    title.setBounds (r.removeFromTop (26));
    r.removeFromTop (4);
    {
        // same columns as the rows below
        auto h = r.removeFromTop (18).reduced (6, 0);
        headIn.setBounds (h.removeFromLeft (270));
        h.removeFromRight (126);
        headLearned.setBounds (h.removeFromRight (62));
        headProfile.setBounds (h);
    }
    auto bottom = r.removeFromBottom (128);
    viewport.setBounds (r);

    bottom.removeFromTop (10);
    velocity.setBounds (bottom.removeFromTop (24));
    bottom.removeFromTop (4);
    learn.setBounds (bottom.removeFromTop (26).removeFromLeft (160));
    status.setBounds (bottom.removeFromTop (20));
    hint.setBounds (bottom);

    const int w = viewport.getMaximumVisibleWidth();
    list.setSize (w, std::max ((int) rows.size() * rowH, viewport.getHeight() - 2));
    noDevices.setBounds (0, 0, w, 60);
    int y = 0;
    for (auto& row : rows)
    {
        juce::Rectangle<int> rr (0, y, w, rowH);
        rr = rr.reduced (6, 4);
        row->enabled->setBounds (rr.removeFromLeft (270));
        row->clear->setBounds (rr.removeFromRight (120));
        rr.removeFromRight (6);
        row->learned->setBounds (rr.removeFromRight (56));
        rr.removeFromRight (6);
        row->profile->setBounds (rr);
        y += rowH;
    }
}

juce::String MidiSettingsComponent::signature() const
{
    juce::String s;
    for (auto& d : juce::MidiInput::getAvailableDevices())
        s << d.identifier << (dm.isMidiInputDeviceEnabled (d.identifier) ? "+" : "-") << ";";
    return s;
}

void MidiSettingsComponent::rebuild()
{
    shownSignature = signature();
    for (auto& r : rows)
    {
        list.removeChildComponent (r->enabled.get());
        list.removeChildComponent (r->profile.get());
        list.removeChildComponent (r->learned.get());
        list.removeChildComponent (r->clear.get());
    }
    rows.clear();

    const auto& profiles = uz::MidiMapper::profiles();
    for (auto& d : juce::MidiInput::getAvailableDevices())
    {
        auto row = std::make_unique<Row>();
        row->identifier = d.identifier;
        row->name = d.name;

        row->enabled = std::make_unique<juce::ToggleButton> (d.name);
        row->enabled->setColour (juce::ToggleButton::textColourId, text);
        row->enabled->setToggleState (dm.isMidiInputDeviceEnabled (d.identifier), juce::dontSendNotification);
        const auto id = d.identifier;
        auto* tb = row->enabled.get();
        tb->onClick = [this, id, tb]
        {
            dm.setMidiInputDeviceEnabled (id, tb->getToggleState());
            shownSignature = signature();
            if (onChanged) onChanged();
        };

        row->profile = std::make_unique<juce::ComboBox>();
        const auto autoId = mapper.autoProfileFor (d.name);
        juce::String autoName;
        for (auto& p : profiles)
            if (p.id == autoId) autoName = p.name;
        row->profile->addItem ("Automatski: " + autoName, 1);
        for (int i = 0; i < (int) profiles.size(); ++i)
            row->profile->addItem (profiles[(size_t) i].name, i + 2);
        const auto ov = mapper.getOverride (d.name);
        int sel = 1;
        for (int i = 0; i < (int) profiles.size(); ++i)
            if (profiles[(size_t) i].id == ov) sel = i + 2;
        row->profile->setSelectedId (sel, juce::dontSendNotification);
        const auto name = d.name;
        auto* cb = row->profile.get();
        cb->onChange = [this, name, cb]
        {
            const int idx = cb->getSelectedId() - 2;
            const auto& pl = uz::MidiMapper::profiles();
            mapper.setOverride (name, idx >= 0 && idx < (int) pl.size() ? pl[(size_t) idx].id : juce::String());
            if (onChanged) onChanged();
        };

        row->learned = std::make_unique<juce::Label>();
        row->learned->setColour (juce::Label::textColourId, accent);
        row->learned->setJustificationType (juce::Justification::centred);
        row->learned->setText (juce::String (mapper.learnedCount (d.name)), juce::dontSendNotification);

        row->clear = std::make_unique<juce::TextButton> (juce::String::fromUTF8 ("Obriši naučeno"));
        auto* lb = row->learned.get();
        row->clear->onClick = [this, name, lb]
        {
            mapper.clearLearned (name);
            lb->setText ("0", juce::dontSendNotification);
            if (onChanged) onChanged();
        };

        list.addAndMakeVisible (*row->enabled);
        list.addAndMakeVisible (*row->profile);
        list.addAndMakeVisible (*row->learned);
        list.addAndMakeVisible (*row->clear);
        rows.push_back (std::move (row));
    }
    noDevices.setVisible (rows.empty());
    resized();
}

void MidiSettingsComponent::timerCallback()
{
    if (signature() != shownSignature)
    {
        rebuild();
        return;
    }
    for (auto& r : rows)
        r->learned->setText (juce::String (mapper.learnedCount (r->name)), juce::dontSendNotification);
}

void MidiSettingsComponent::setLearnActive (bool on)
{
    learn.setToggleState (on, juce::dontSendNotification);
    if (! on) status.setText ({}, juce::dontSendNotification);
}

void MidiSettingsComponent::setLearnStatus (const juce::String& t)
{
    status.setText (t, juce::dontSendNotification);
    timerCallback();
}

// =============================================================================================
MidiSettingsWindow::MidiSettingsWindow (juce::AudioDeviceManager& d, uz::MidiMapper& m)
    : juce::DocumentWindow (juce::String::fromUTF8 ("MIDI postavke"), bg, juce::DocumentWindow::closeButton)
{
    comp = new MidiSettingsComponent (d, m);
    setUsingNativeTitleBar (true);
    setContentOwned (comp, true);
    setResizable (true, false);
    setResizeLimits (620, 380, 1400, 1200);
    setAlwaysOnTop (true);   // stays next to the panel while learning
}

void MidiSettingsWindow::closeButtonPressed()
{
    if (onClose) onClose();
}
