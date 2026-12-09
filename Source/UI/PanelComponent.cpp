#include "PanelComponent.h"

#include <BinaryData.h>

#include "SevenSegment.h"

using namespace uz;

PanelComponent::PanelComponent (Device& d) : dev (d)
{
    loadAssets();
    shownFrame.fill (-1);
    setSize ((int) panelW, (int) panelH);
    setWantsKeyboardFocus (true);
    setOpaque (true);
    startTimerHz (40);
}

PanelComponent::~PanelComponent()
{
    for (int i = 0; i < kNumBtns; ++i)
        if (latched[(size_t) i]) dev.release ((Btn) i);
}

void PanelComponent::loadAssets()
{
    imgOff = juce::ImageCache::getFromMemory (BinaryData::panel_off_png, BinaryData::panel_off_pngSize);
    imgOn = juce::ImageCache::getFromMemory (BinaryData::panel_on_png, BinaryData::panel_on_pngSize);
    imgKnob = juce::ImageCache::getFromMemory (BinaryData::knob_strip_png, BinaryData::knob_strip_pngSize);

    auto json = juce::JSON::parse (juce::String::fromUTF8 (BinaryData::layout_json, BinaryData::layout_jsonSize));
    if (auto* panel = json["panel"].getArray(); panel && panel->size() == 2)
    {
        panelW = (float) (*panel)[0];
        panelH = (float) (*panel)[1];
    }
    imgScale = imgOff.isValid() ? (float) imgOff.getWidth() / panelW : 2.0f;

    if (auto* obj = json["buttons"].getDynamicObject())
        for (auto& prop : obj->getProperties())
        {
            KeyInfo k;
            k.id = btnFromId (prop.name.toString());
            if (k.id == Btn::Count) continue;
            auto r = prop.value["rect"];
            k.rect = juce::Rectangle<float>::leftTopRightBottom ((float) r[0], (float) r[1], (float) r[2], (float) r[3]);
            k.style = prop.value["style"].toString();
            k.lit = (bool) prop.value["lit"];
            keys.push_back (k);
        }

    static const char* knobIds[] = { "volume", "ctrl1", "ctrl2", "ctrl3" };
    for (int i = 0; i < 4; ++i)
    {
        auto kv = json["knobs"][knobIds[i]];
        KnobInfo k;
        k.knob = i; // KVolume, KCtrl1..3
        k.centre = { (float) kv["center"][0], (float) kv["center"][1] };
        k.radius = (float) kv["radius"];
        knobs.push_back (k);
    }
    auto ks = json["knob_strip"];
    knobFrames = (int) ks.getProperty ("frames", 101);
    knobCols = (int) ks.getProperty ("cols", 10);
    knobCell = (float) (double) ks.getProperty ("cell", 150);

    auto d = json["display"];
    if (auto* dr = d["rect"].getArray(); dr != nullptr && dr->size() == 4)
        displayRect = juce::Rectangle<float>::leftTopRightBottom ((float) (*dr)[0], (float) (*dr)[1], (float) (*dr)[2], (float) (*dr)[3]);
    if (auto* digits = d["digits"].getArray())
        for (auto& r : *digits)
            digitRects.push_back (juce::Rectangle<float>::leftTopRightBottom ((float) r[0], (float) r[1], (float) r[2], (float) r[3]));
    auto pl = json["peak_led"];
    peakPos = { (float) pl[0], (float) pl[1] };
    peakR = (float) pl[2];
}

void PanelComponent::resized()
{
    repaint();
}

// =========================================================================
bool PanelComponent::ledVisible (Led l, juce::uint32 now) const
{
    switch (l)
    {
        case Led::Off: return false;
        case Led::On: return true;
        case Led::Blink: return (now / 250) % 2 == 0;
        case Led::BlinkFast: return (now / 100) % 2 == 0;
        case Led::BlinkLong: return (now % 600) < 450;
        case Led::BlinkShort: return (now % 600) < 150;
    }
    return false;
}

void PanelComponent::drawKey (juce::Graphics& g, const KeyInfo& k, bool lit, bool down)
{
    auto& src = lit ? imgOn : imgOff;
    auto r = k.rect.expanded (2.0f);
    auto dst = toScreen (r);
    if (down)
    {
        // the key travels down: redraw the well first, then the key shifted
        g.drawImage (imgOff, dst.getX(), dst.getY(), dst.getWidth(), dst.getHeight(),
                     r.getX() * imgScale, r.getY() * imgScale, r.getWidth() * imgScale, r.getHeight() * imgScale);
        auto shifted = dst.translated (0, 1.6f * scale());
        g.saveState();
        g.reduceClipRegion (dst.getSmallestIntegerContainer());
        g.drawImage (src, shifted.getX(), shifted.getY(), shifted.getWidth(), shifted.getHeight(),
                     r.getX() * imgScale, r.getY() * imgScale, r.getWidth() * imgScale, r.getHeight() * imgScale);
        g.setColour (juce::Colours::black.withAlpha (0.16f));
        g.fillRoundedRectangle (toScreen (k.rect).translated (0, 1.6f * scale()), 3.0f * scale());
        g.restoreState();
        return;
    }
    if (! lit) return; // background already shows the unlit key
    g.drawImage (src, dst.getX(), dst.getY(), dst.getWidth(), dst.getHeight(),
                 r.getX() * imgScale, r.getY() * imgScale, r.getWidth() * imgScale, r.getHeight() * imgScale);
}

void PanelComponent::drawKnob (juce::Graphics& g, const KnobInfo& k)
{
    if (! imgKnob.isValid()) return;
    const float v = dev.getKnob (k.knob);
    const int f = juce::jlimit (0, knobFrames - 1, (int) std::lround (v * (float) (knobFrames - 1)));
    const int cellPx = imgKnob.getWidth() / knobCols;
    const int sx = (f % knobCols) * cellPx, sy = (f / knobCols) * cellPx;
    auto dst = toScreen (juce::Rectangle<float> (knobCell, knobCell).withCentre (k.centre));
    g.drawImage (imgKnob, dst.getX(), dst.getY(), dst.getWidth(), dst.getHeight(), sx, sy, cellPx, cellPx);
}

void PanelComponent::drawDisplay (juce::Graphics& g)
{
    const auto d = dev.getDisplay();
    const auto now = juce::Time::getMillisecondCounter();
    const bool dotsOn = ! d.dotsBlink || (now / 220) % 2 == 0;
    const bool textOn = ! d.textBlink || (now / 300) % 2 == 0;
    if (! displayRect.isEmpty())
        SevenSegment::drawWindow (g, toScreen (displayRect), scale());
    for (size_t i = 0; i < digitRects.size() && i < 3; ++i)
    {
        uint8_t mask = textOn ? SevenSegment::maskFor (d.text[i]) : (uint8_t) 0;
        bool dot = d.dot[i] && dotsOn;
        SevenSegment::drawDigit (g, toScreen (digitRects[i]), mask, dot, scale());
    }
    // PEAK LED
    auto c = peakPos * scale();
    float r = peakR * scale();
    if (dev.getPeak())
    {
        g.setColour (juce::Colour (0x55ff2020));
        g.fillEllipse (c.x - r * 3, c.y - r * 3, r * 6, r * 6);
        g.setColour (juce::Colour (0xffff3a2a));
        g.fillEllipse (c.x - r, c.y - r, r * 2, r * 2);
        g.setColour (juce::Colour (0xffffc0a0));
        g.fillEllipse (c.x - r * 0.4f, c.y - r * 0.5f, r * 0.8f, r * 0.8f);
    }
}

void PanelComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff17171a));
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    if (imgOff.isValid())
        g.drawImage (imgOff, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);

    const auto now = juce::Time::getMillisecondCounter();
    const auto clip = g.getClipBounds();
    for (auto& k : keys)
    {
        auto bounds = dirty (k.rect);
        if (! clip.intersects (bounds)) continue;
        const bool lit = k.lit && ledVisible (dev.getLed (k.id), now);
        const bool down = dev.isPressed (k.id);
        drawKey (g, k, lit, down);
    }
    for (auto& k : knobs)
        if (clip.intersects (dirty (juce::Rectangle<float> (knobCell, knobCell).withCentre (k.centre))))
            drawKnob (g, k);
    drawDisplay (g);

    if (learnMode)
    {
        // MIDI Learn: amber frame around the panel, the chosen control outlined
        const float sc = scale();
        g.setColour (juce::Colour (0xffffb020).withAlpha (0.85f));
        g.drawRect (getLocalBounds().toFloat().reduced (1.5f), 3.0f);
        auto banner = getLocalBounds().toFloat().removeFromBottom (30.0f * std::max (0.6f, sc)).reduced (8.0f, 4.0f);
        g.setColour (juce::Colours::black.withAlpha (0.72f));
        g.fillRoundedRectangle (banner, 6.0f);
        g.setColour (juce::Colour (0xffffc040));
        g.setFont (juce::FontOptions (banner.getHeight() * 0.55f, juce::Font::bold));
        g.drawText (learnBtn == uz::Btn::Count && learnKnob < 0
                        ? juce::String::fromUTF8 ("MIDI LEARN: klikni tipku, pad ili gumb na panelu")
                        : juce::String::fromUTF8 ("MIDI LEARN: sada pritisni tipku / okreni gumb na kontroleru"),
                    banner, juce::Justification::centred);
        auto t = learnTargetRect();
        if (! t.isEmpty())
        {
            g.setColour (juce::Colour (0xffffb020));
            g.drawRoundedRectangle (toScreen (t).expanded (3.0f), 6.0f, 3.0f);
        }
    }
}

juce::Rectangle<float> PanelComponent::learnTargetRect() const
{
    if (learnBtn != uz::Btn::Count)
        for (auto& k : keys)
            if (k.id == learnBtn) return k.rect;
    if (learnKnob >= 0)
        for (auto& k : knobs)
            if (k.knob == learnKnob) return juce::Rectangle<float> (k.radius * 2.2f, k.radius * 2.2f).withCentre (k.centre + juce::Point<float> (0, -6));
    return {};
}

void PanelComponent::setLearnMode (bool on)
{
    learnMode = on;
    learnBtn = uz::Btn::Count;
    learnKnob = -1;
    repaint();
}

void PanelComponent::clearLearnTarget()
{
    learnBtn = uz::Btn::Count;
    learnKnob = -1;
    repaint();
}

// =========================================================================
void PanelComponent::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounter();
    for (auto& k : keys)
    {
        const size_t i = (size_t) k.id;
        const bool lit = k.lit && ledVisible (dev.getLed (k.id), now);
        const bool down = dev.isPressed (k.id);
        if (lit != shownLit[i] || down != shownDown[i])
        {
            shownLit[i] = lit;
            shownDown[i] = down;
            repaint (dirty (k.rect));
        }
    }
    for (auto& k : knobs)
    {
        int f = (int) std::lround (dev.getKnob (k.knob) * (float) (knobFrames - 1));
        if (f != shownFrame[(size_t) k.knob])
        {
            shownFrame[(size_t) k.knob] = f;
            repaint (dirty (juce::Rectangle<float> (knobCell, knobCell).withCentre (k.centre)));
        }
    }
    const auto d = dev.getDisplay();
    const bool dotsOn = ! d.dotsBlink || (now / 220) % 2 == 0;
    const bool textOn = ! d.textBlink || (now / 300) % 2 == 0;
    juce::String ds;
    for (int i = 0; i < 3; ++i) ds << (textOn ? d.text[i] : ' ') << ((d.dot[i] && dotsOn) ? "." : "_");
    const bool pk = dev.getPeak();
    if (ds != shownDisplay || pk != shownPeak)
    {
        shownDisplay = ds;
        shownPeak = pk;
        juce::Rectangle<float> area (digitRects.empty() ? juce::Rectangle<float>() : digitRects.front());
        for (auto& r : digitRects) area = area.getUnion (r);
        if (! displayRect.isEmpty()) area = area.getUnion (displayRect);
        repaint (dirty (area.expanded (14)));
        repaint (dirty (juce::Rectangle<float> (peakR * 8, peakR * 8).withCentre (peakPos)));
    }
}

// =========================================================================
int PanelComponent::knobAt (juce::Point<float> p) const
{
    for (auto& k : knobs)
        if (p.getDistanceFrom (k.centre + juce::Point<float> (0, -6)) < k.radius * 1.05f) return k.knob;
    return -1;
}

const PanelComponent::KeyInfo* PanelComponent::keyAt (juce::Point<float> p) const
{
    for (auto& k : keys)
        if (k.rect.expanded (1.5f).contains (p)) return &k;
    return nullptr;
}

void PanelComponent::pressKey (Btn b) { dev.press (b); }
void PanelComponent::releaseKey (Btn b) { dev.release (b); }

void PanelComponent::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    const auto p = e.position / scale();
    if (powerRect.contains (p) && e.mods.isLeftButtonDown())
    {
        dev.togglePower();
        repaint();
        return;
    }
    if (learnMode)
    {
        if (int k = knobAt (p); k >= 0)
        {
            learnKnob = k;
            learnBtn = uz::Btn::Count;
            if (onLearnKnob) onLearnKnob (k);
        }
        else if (auto* key = keyAt (p))
        {
            learnBtn = key->id;
            learnKnob = -1;
            if (onLearnButton) onLearnButton (key->id);
        }
        repaint();
        return;
    }
    if (int k = knobAt (p); k >= 0)
    {
        dragKnob = k;
        dragValue = dev.getKnob (k);
        dragLast = e.position;
        // the pointer may travel past the screen edge during long, fine drags
        e.source.enableUnboundedMouseMovement (true, false);
        return;
    }
    if (auto* key = keyAt (p))
    {
        const size_t i = (size_t) key->id;
        const bool latchClick = e.mods.isPopupMenu() || e.mods.isCommandDown() || e.mods.isCtrlDown();
        if (latched[i])
        {
            latched[i] = false;
            releaseKey (key->id);
            return;
        }
        if (latchClick)
        {
            latched[i] = true;
            pressKey (key->id);
            return;
        }
        mouseKeys[e.source.getIndex()] = key->id;
        pressKey (key->id);
    }
}

void PanelComponent::mouseDrag (const juce::MouseEvent& e)
{
    if (dragKnob >= 0)
    {
        // incremental, so pressing/releasing Shift mid-drag never makes the value jump.
        // normal: full turn over ~450 panel px; Shift: ten times finer (~4500 px)
        const float sens = e.mods.isShiftDown() ? 0.00022f : 0.0022f;
        const auto d = (e.position - dragLast) / scale();
        dragLast = e.position;
        dragValue = juce::jlimit (0.0f, 1.0f, dragValue + (-d.y + d.x * 0.3f) * sens);
        dev.setKnob (dragKnob, dragValue);
    }
}

void PanelComponent::mouseUp (const juce::MouseEvent& e)
{
    if (dragKnob >= 0) e.source.enableUnboundedMouseMovement (false);
    dragKnob = -1;
    auto it = mouseKeys.find (e.source.getIndex());
    if (it != mouseKeys.end())
    {
        releaseKey (it->second);
        mouseKeys.erase (it);
    }
}

void PanelComponent::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (int k = knobAt (e.position / scale()); k >= 0) dev.setKnob (k, 0.5f);
}

void PanelComponent::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int k = knobAt (e.position / scale());
    if (k < 0) return;
    // one wheel notch = one small step (1/160 of the range, i.e. 1 BPM on the tempo knob);
    // with Shift ten times smaller. Shift+wheel arrives as horizontal on some systems.
    const float delta = std::abs (w.deltaY) > 0.0f ? w.deltaY : -w.deltaX;
    if (std::abs (delta) < 1.0e-6f) return;
    int steps;
    if (w.isSmooth)
    {
        // trackpads: accumulate the continuous scroll into notch-sized steps
        wheelAccum += delta;
        steps = (int) (wheelAccum / 0.12f);
        if (steps == 0) return;
        wheelAccum -= (float) steps * 0.12f;
    }
    else
        steps = delta > 0.0f ? 1 : -1; // a mouse wheel: exactly one step per notch
    const float step = e.mods.isShiftDown() ? 1.0f / 1600.0f : 1.0f / 160.0f;
    dev.setKnob (k, juce::jlimit (0.0f, 1.0f, dev.getKnob (k) + (float) steps * step));
}

void PanelComponent::mouseMove (const juce::MouseEvent& e)
{
    const auto p = e.position / scale();
    if (knobAt (p) >= 0) setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    else if (keyAt (p) || powerRect.contains (p)) setMouseCursor (juce::MouseCursor::PointingHandCursor);
    else setMouseCursor (juce::MouseCursor::NormalCursor);
}

// =========================================================================
static Btn keyForCode (int code)
{
    if (code >= '1' && code <= '8') return (Btn) ((int) Btn::Pad1 + (code - '1'));
    if (code == juce::KeyPress::deleteKey) return Btn::TapTempo;   // Delete = TAP TEMPO (hold + effect = Effect Grab)
    if (code == juce::KeyPress::insertKey) return Btn::Mark;       // Insert = MARK (hold + pad works too)
    switch (juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) code))
    {
        case 'h': return Btn::Hold;
        case 'e': return Btn::ExtSource;
        default: return Btn::Count;
    }
}

bool PanelComponent::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey)
    {
        dev.press (Btn::Cancel);
        dev.release (Btn::Cancel);
        return true;
    }
    return keyForCode (k.getKeyCode()) != Btn::Count;
}

bool PanelComponent::keyStateChanged (bool)
{
    bool used = false;
    for (int code : { (int) '1', (int) '2', (int) '3', (int) '4', (int) '5', (int) '6', (int) '7', (int) '8',
                      (int) 'H', (int) 'E', juce::KeyPress::deleteKey, juce::KeyPress::insertKey })
    {
        Btn b = keyForCode (code);
        const bool letter = code == 'H' || code == 'E';
        const bool down = juce::KeyPress::isKeyCurrentlyDown (code)
                          || (letter && juce::KeyPress::isKeyCurrentlyDown (juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) code)));
        const bool was = keyboardDown.count (code) > 0;
        if (down && ! was) { keyboardDown[code] = b; pressKey (b); used = true; }
        else if (! down && was) { keyboardDown.erase (code); releaseKey (b); used = true; }
    }
    return used;
}

// =========================================================================
bool PanelComponent::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (f.endsWithIgnoreCase (".wav") || f.endsWithIgnoreCase (".aif") || f.endsWithIgnoreCase (".aiff")
            || f.endsWithIgnoreCase (".flac"))
            return true;
    return false;
}

void PanelComponent::filesDropped (const juce::StringArray& files, int x, int y)
{
    auto* key = keyAt (juce::Point<float> ((float) x, (float) y) / scale());
    int pad = 0;
    if (key && (int) key->id >= (int) Btn::Pad1 && (int) key->id <= (int) Btn::Pad8) pad = (int) key->id - (int) Btn::Pad1;
    const int bank = dev.getSampleBank();
    for (auto& f : files)
    {
        if (pad > 7) break;
        if (dev.importAudioFile (juce::File (f), bank, pad)) ++pad;
    }
}
