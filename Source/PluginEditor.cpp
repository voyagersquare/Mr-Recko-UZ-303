#include "PluginEditor.h"

#include <BinaryData.h>

#include "UI/SevenSegment.h"

using namespace uz;

UZ303Editor::UZ303Editor (UZ303Processor& p) : AudioProcessorEditor (&p), proc (p), dev (p.getDevice())
{
    loadAssets();
    shownFrame.fill (-1);

    setResizable (true, true);
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio (panelW / panelH);
        c->setSizeLimits ((int) (panelW * 0.45f), (int) (panelH * 0.45f), (int) (panelW * 1.5f), (int) (panelH * 1.5f));
    }
    setSize ((int) std::round (panelW * proc.uiScale), (int) std::round (panelH * proc.uiScale));
    setWantsKeyboardFocus (true);
    startTimerHz (40);
}

UZ303Editor::~UZ303Editor()
{
    for (int i = 0; i < kNumBtns; ++i)
        if (latched[(size_t) i]) dev.release ((Btn) i);
}

void UZ303Editor::loadAssets()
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
    if (auto* digits = d["digits"].getArray())
        for (auto& r : *digits)
            digitRects.push_back (juce::Rectangle<float>::leftTopRightBottom ((float) r[0], (float) r[1], (float) r[2], (float) r[3]));
    auto pl = json["peak_led"];
    peakPos = { (float) pl[0], (float) pl[1] };
    peakR = (float) pl[2];
}

void UZ303Editor::resized()
{
    proc.uiScale = scale();
}

// =========================================================================
bool UZ303Editor::ledVisible (Led l, juce::uint32 now) const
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

void UZ303Editor::drawKey (juce::Graphics& g, const KeyInfo& k, bool lit, bool down)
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

void UZ303Editor::drawKnob (juce::Graphics& g, const KnobInfo& k)
{
    if (! imgKnob.isValid()) return;
    const float v = dev.getKnob (k.knob);
    const int f = juce::jlimit (0, knobFrames - 1, (int) std::lround (v * (float) (knobFrames - 1)));
    const int cellPx = imgKnob.getWidth() / knobCols;
    const int sx = (f % knobCols) * cellPx, sy = (f / knobCols) * cellPx;
    auto dst = toScreen (juce::Rectangle<float> (knobCell, knobCell).withCentre (k.centre));
    g.drawImage (imgKnob, dst.getX(), dst.getY(), dst.getWidth(), dst.getHeight(), sx, sy, cellPx, cellPx);
}

void UZ303Editor::drawDisplay (juce::Graphics& g)
{
    const auto d = dev.getDisplay();
    const auto now = juce::Time::getMillisecondCounter();
    const bool dotsOn = ! d.dotsBlink || (now / 220) % 2 == 0;
    const bool textOn = ! d.textBlink || (now / 300) % 2 == 0;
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

void UZ303Editor::paint (juce::Graphics& g)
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
}

// =========================================================================
void UZ303Editor::timerCallback()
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
        repaint (dirty (area.expanded (14)));
        repaint (dirty (juce::Rectangle<float> (peakR * 8, peakR * 8).withCentre (peakPos)));
    }
}

// =========================================================================
int UZ303Editor::knobAt (juce::Point<float> p) const
{
    for (auto& k : knobs)
        if (p.getDistanceFrom (k.centre + juce::Point<float> (0, -6)) < k.radius * 1.05f) return k.knob;
    return -1;
}

const UZ303Editor::KeyInfo* UZ303Editor::keyAt (juce::Point<float> p) const
{
    for (auto& k : keys)
        if (k.rect.expanded (1.5f).contains (p)) return &k;
    return nullptr;
}

void UZ303Editor::pressKey (Btn b) { dev.press (b); }
void UZ303Editor::releaseKey (Btn b) { dev.release (b); }

void UZ303Editor::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    const auto p = e.position / scale();
    if (powerRect.contains (p) && e.mods.isLeftButtonDown())
    {
        dev.togglePower();
        repaint();
        return;
    }
    if (int k = knobAt (p); k >= 0)
    {
        dragKnob = k;
        dragStartValue = dev.getKnob (k);
        dragStart = e.position;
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

void UZ303Editor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragKnob >= 0)
    {
        const float sens = e.mods.isShiftDown() ? 0.0008f : 0.0045f;
        float v = dragStartValue + (dragStart.y - e.position.y) / scale() * sens * 1.0f
                  + (e.position.x - dragStart.x) / scale() * sens * 0.35f;
        dev.setKnob (dragKnob, juce::jlimit (0.0f, 1.0f, v));
    }
}

void UZ303Editor::mouseUp (const juce::MouseEvent& e)
{
    dragKnob = -1;
    auto it = mouseKeys.find (e.source.getIndex());
    if (it != mouseKeys.end())
    {
        releaseKey (it->second);
        mouseKeys.erase (it);
    }
}

void UZ303Editor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (int k = knobAt (e.position / scale()); k >= 0) dev.setKnob (k, 0.5f);
}

void UZ303Editor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (int k = knobAt (e.position / scale()); k >= 0)
        dev.setKnob (k, juce::jlimit (0.0f, 1.0f, dev.getKnob (k) + w.deltaY * 0.12f));
}

void UZ303Editor::mouseMove (const juce::MouseEvent& e)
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
    switch (juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) code))
    {
        case 'h': return Btn::Hold;
        case 'e': return Btn::ExtSource;
        default: return Btn::Count;
    }
}

bool UZ303Editor::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey)
    {
        dev.press (Btn::Cancel);
        dev.release (Btn::Cancel);
        return true;
    }
    return keyForCode (k.getKeyCode()) != Btn::Count;
}

bool UZ303Editor::keyStateChanged (bool)
{
    bool used = false;
    for (int code : { '1', '2', '3', '4', '5', '6', '7', '8', 'H', 'E' })
    {
        Btn b = keyForCode (code);
        const bool down = juce::KeyPress::isKeyCurrentlyDown (code) || juce::KeyPress::isKeyCurrentlyDown (juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) code));
        const bool was = keyboardDown.count (code) > 0;
        if (down && ! was) { keyboardDown[code] = b; pressKey (b); used = true; }
        else if (! down && was) { keyboardDown.erase (code); releaseKey (b); used = true; }
    }
    return used;
}

// =========================================================================
bool UZ303Editor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (f.endsWithIgnoreCase (".wav") || f.endsWithIgnoreCase (".aif") || f.endsWithIgnoreCase (".aiff")
            || f.endsWithIgnoreCase (".flac"))
            return true;
    return false;
}

void UZ303Editor::filesDropped (const juce::StringArray& files, int x, int y)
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
