#pragma once
#include <juce_graphics/juce_graphics.h>

namespace uz
{
// 3-digit red LED display, drawn live on top of the rendered panel.
struct SevenSegment
{
    static uint8_t maskFor (char c);
    // rect = one digit cell (in component coordinates); lit/unlit/dot
    // the smoked filter window the digits sit behind (component coordinates)
    static void drawWindow (juce::Graphics& g, juce::Rectangle<float> r, float scale);
    static void drawDigit (juce::Graphics& g, juce::Rectangle<float> cell, uint8_t mask, bool dot, float scale);
};
} // namespace uz
