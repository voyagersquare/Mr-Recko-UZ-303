#include "SevenSegment.h"

namespace uz
{
//   a
// f   b
//   g
// e   c
//   d
enum : uint8_t { A = 1, B = 2, C = 4, D = 8, E = 16, F = 32, G = 64 };

uint8_t SevenSegment::maskFor (char ch)
{
    switch (ch)
    {
        case '0': case 'O': return A | B | C | D | E | F;
        case '1': case 'I': return B | C;
        case '2': return A | B | G | E | D;
        case '3': return A | B | G | C | D;
        case '4': return F | G | B | C;
        case '5': case 'S': case 's': return A | F | G | C | D;
        case '6': return A | F | G | E | C | D;
        case '7': return A | B | C;
        case '8': return A | B | C | D | E | F | G;
        case '9': return A | B | C | D | F | G;
        case 'A': case 'a': return A | B | C | E | F | G;
        case 'b': case 'B': return F | E | D | C | G;
        case 'C': return A | F | E | D;
        case 'c': return G | E | D;
        case 'd': case 'D': return B | C | D | E | G;
        case 'E': case 'e': return A | F | G | E | D;
        case 'F': case 'f': return A | F | G | E;
        case 'G': case 'g': return A | F | E | D | C;
        case 'H': return F | E | G | B | C;
        case 'h': return F | E | G | C;
        case 'i': return C;
        case 'J': case 'j': return B | C | D | E;
        case 'L': case 'l': return F | E | D;
        case 'M': case 'm': return A | E | C | F | B;   // best effort
        case 'n': case 'N': return E | G | C;
        case 'o': return E | G | C | D;
        case 'P': case 'p': return A | B | F | G | E;
        case 'q': case 'Q': return A | B | F | G | C;
        case 'r': case 'R': return E | G;
        case 't': case 'T': return F | E | D | G;
        case 'U': case 'V': return F | E | D | C | B;
        case 'u': case 'v': return E | D | C;
        case 'y': case 'Y': return F | G | B | C | D;
        case '-': return G;
        case '_': return D;
        case '=': return G | D;
        default: return 0;
    }
}

void SevenSegment::drawWindow (juce::Graphics& g, juce::Rectangle<float> r, float scale)
{
    // smoked red filter window set into the black panel (manual fig. "BPM/VALUE")
    const float rad = 3.0f * scale;
    g.setColour (juce::Colours::black);
    g.fillRoundedRectangle (r.expanded (1.5f * scale), rad + 1.5f * scale);
    juce::ColourGradient base (juce::Colour (0xff160708), r.getX(), r.getY(),
                               juce::Colour (0xff0a0405), r.getX(), r.getBottom(), false);
    g.setGradientFill (base);
    g.fillRoundedRectangle (r, rad);
    // faint gloss on the filter glass
    juce::Path gloss;
    gloss.startNewSubPath (r.getX(), r.getY());
    gloss.lineTo (r.getRight(), r.getY());
    gloss.lineTo (r.getRight(), r.getY() + r.getHeight() * 0.22f);
    gloss.lineTo (r.getX(), r.getY() + r.getHeight() * 0.48f);
    gloss.closeSubPath();
    juce::ColourGradient gl (juce::Colours::white.withAlpha (0.055f), r.getX(), r.getY(),
                             juce::Colours::white.withAlpha (0.0f), r.getX(), r.getY() + r.getHeight() * 0.5f, false);
    g.saveState();
    g.reduceClipRegion (gloss);
    g.setGradientFill (gl);
    g.fillRoundedRectangle (r, rad);
    g.restoreState();
    // edges: dark top lip, light bottom lip
    g.setColour (juce::Colour (0xff000000));
    g.drawRoundedRectangle (r.reduced (0.5f * scale), rad, 1.0f * scale);
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.drawLine (r.getX() + rad, r.getBottom() + 0.8f * scale, r.getRight() - rad, r.getBottom() + 0.8f * scale, 0.8f * scale);
}

void SevenSegment::drawDigit (juce::Graphics& g, juce::Rectangle<float> cell, uint8_t mask, bool dot, float scale)
{
    // classic 0.56" style LED digit: slim segments, slight italic, decimal point at the lower right
    const float h = cell.getHeight() * 0.94f;
    const float w = cell.getWidth() * 0.78f;          // digit body; the rest of the cell holds the dot
    const float t = w * 0.175f;                       // segment thickness
    const float gap = t * 0.16f;
    const float x0 = cell.getX() + cell.getWidth() * 0.04f, y0 = cell.getY() + (cell.getHeight() - h) * 0.5f;
    const float slant = 0.07f;

    auto P = [&] (float x, float y) {
        return juce::Point<float> (x0 + x + (h - y) * slant, y0 + y);
    };
    const float L = t * 0.5f, R = w - t * 0.5f - h * slant;
    const float top = t * 0.5f, mid = h * 0.5f, bot = h - t * 0.5f;

    auto hseg = [&] (float y, float xa, float xb) {
        juce::Path p;
        p.startNewSubPath (P (xa + gap, y));
        p.lineTo (P (xa + gap + t * 0.5f, y - t * 0.5f));
        p.lineTo (P (xb - gap - t * 0.5f, y - t * 0.5f));
        p.lineTo (P (xb - gap, y));
        p.lineTo (P (xb - gap - t * 0.5f, y + t * 0.5f));
        p.lineTo (P (xa + gap + t * 0.5f, y + t * 0.5f));
        p.closeSubPath();
        return p;
    };
    auto vseg = [&] (float x, float ya, float yb) {
        juce::Path p;
        p.startNewSubPath (P (x, ya + gap));
        p.lineTo (P (x + t * 0.5f, ya + gap + t * 0.5f));
        p.lineTo (P (x + t * 0.5f, yb - gap - t * 0.5f));
        p.lineTo (P (x, yb - gap));
        p.lineTo (P (x - t * 0.5f, yb - gap - t * 0.5f));
        p.lineTo (P (x - t * 0.5f, ya + gap + t * 0.5f));
        p.closeSubPath();
        return p;
    };

    juce::Path segs[7] = {
        hseg (top, L, R),        // a
        vseg (R, top, mid),      // b
        vseg (R, mid, bot),      // c
        hseg (bot, L, R),        // d
        vseg (L, mid, bot),      // e
        vseg (L, top, mid),      // f
        hseg (mid, L, R),        // g
    };

    const juce::Colour unlit (0xff2a0c0b);
    const juce::Colour lit (0xffff2b1c);
    const juce::Colour core (0xffffa080);

    for (int i = 0; i < 7; ++i)
    {
        if (mask & (1 << i)) continue;
        g.setColour (unlit);
        g.fillPath (segs[i]);
    }
    // soft bloom behind the lit segments
    for (int i = 0; i < 7; ++i)
    {
        if (! (mask & (1 << i))) continue;
        for (int k = 3; k >= 1; --k)
        {
            g.setColour (lit.withAlpha (0.07f));
            g.strokePath (segs[i], juce::PathStrokeType (t * 0.5f * (float) k, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
    for (int i = 0; i < 7; ++i)
    {
        if (! (mask & (1 << i))) continue;
        g.setColour (lit);
        g.fillPath (segs[i]);
        g.setColour (core.withAlpha (0.30f));
        g.strokePath (segs[i], juce::PathStrokeType (std::max (0.5f, t * 0.10f)));
    }
    // decimal point (the "dots")
    const float dr = t * 0.5f;
    auto dp = P (w - h * slant + dr * 0.9f, bot);
    juce::Rectangle<float> d (dp.x - dr, dp.y - dr, dr * 2.0f, dr * 2.0f);
    if (dot)
    {
        g.setColour (lit.withAlpha (0.18f));
        g.fillEllipse (d.expanded (t * 0.45f));
        g.setColour (lit);
    }
    else
        g.setColour (unlit);
    g.fillEllipse (d);
    juce::ignoreUnused (scale);
}
} // namespace uz
