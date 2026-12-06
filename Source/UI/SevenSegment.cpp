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

void SevenSegment::drawDigit (juce::Graphics& g, juce::Rectangle<float> cell, uint8_t mask, bool dot, float scale)
{
    // segment geometry in a 48 x 72 digit box (panel px), slanted like the hardware
    const float w = cell.getWidth(), h = cell.getHeight();
    const float t = w * 0.17f;          // thickness
    const float gap = t * 0.12f;
    const float x0 = cell.getX(), y0 = cell.getY();
    const float slant = 0.12f;          // horizontal shift per unit height

    auto P = [&] (float x, float y) {
        // y measured from top; slant to the right at the top
        return juce::Point<float> (x0 + x + (h - y) * slant - h * slant * 0.5f, y0 + y);
    };
    const float L = t * 0.5f, R = w - t * 0.5f - h * slant * 0.5f * 0.0f;
    const float top = t * 0.5f, mid = h * 0.5f, bot = h - t * 0.5f;
    const float wR = R;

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
        hseg (top, L, wR),        // a
        vseg (wR, top, mid),      // b
        vseg (wR, mid, bot),      // c
        hseg (bot, L, wR),        // d
        vseg (L, mid, bot),       // e
        vseg (L, top, mid),       // f
        hseg (mid, L, wR),        // g
    };

    const juce::Colour unlit (0xff2a0b09);
    const juce::Colour lit (0xffff2a22);
    const juce::Colour core (0xffff8a70);

    for (int i = 0; i < 7; ++i)
    {
        if (mask & (1 << i)) continue;
        g.setColour (unlit);
        g.fillPath (segs[i]);
    }
    // glow
    for (int i = 0; i < 7; ++i)
    {
        if (! (mask & (1 << i))) continue;
        for (int k = 3; k >= 1; --k)
        {
            g.setColour (lit.withAlpha (0.09f));
            g.strokePath (segs[i], juce::PathStrokeType (t * 0.55f * (float) k));
        }
    }
    for (int i = 0; i < 7; ++i)
    {
        if (! (mask & (1 << i))) continue;
        g.setColour (lit);
        g.fillPath (segs[i]);
        g.setColour (core.withAlpha (0.35f));
        g.strokePath (segs[i], juce::PathStrokeType (std::max (0.6f, t * 0.12f)));
    }
    // decimal point
    auto dp = P (w + t * 0.35f, bot);
    juce::Rectangle<float> d (dp.x - t * 0.45f, dp.y - t * 0.45f, t * 0.9f, t * 0.9f);
    if (dot)
    {
        g.setColour (lit.withAlpha (0.2f));
        g.fillEllipse (d.expanded (t * 0.5f));
        g.setColour (lit);
    }
    else
        g.setColour (unlit);
    g.fillEllipse (d);
    juce::ignoreUnused (scale);
}
} // namespace uz
