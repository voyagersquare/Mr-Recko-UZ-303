#include "PluginProcessor.h"

#include "PluginEditor.h"

UZ303Processor::UZ303Processor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Line In", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Line Out", juce::AudioChannelSet::stereo(), true))
{
}

bool UZ303Processor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
    const auto in = layouts.getMainInputChannelSet();
    return in.isDisabled() || in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
}

void UZ303Processor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    device.prepare (sampleRate, samplesPerBlock);
}

void UZ303Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int inCh = getTotalNumInputChannels();
    const int outCh = getTotalNumOutputChannels();
    // mono input -> duplicate to the right channel
    if (inCh == 1 && outCh > 1) buffer.copyFrom (1, 0, buffer, 0, 0, buffer.getNumSamples());
    if (inCh == 0) buffer.clear();

    bool playing = false;
    double bpm = 0, ppq = 0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            playing = pos->getIsPlaying();
            if (auto b = pos->getBpm()) bpm = *b;
            if (auto p = pos->getPpqPosition()) ppq = *p;
        }
    device.processBlock (buffer, midi, playing, bpm, ppq);
}

juce::AudioProcessorEditor* UZ303Processor::createEditor() { return new UZ303Editor (*this); }

void UZ303Processor::getStateInformation (juce::MemoryBlock& destData)
{
    auto t = device.saveInternal();
    t.setProperty ("uiScale", uiScale, nullptr);
    juce::MemoryOutputStream mos (destData, false);
    t.writeToStream (mos);
}

void UZ303Processor::setStateInformation (const void* data, int sizeInBytes)
{
    auto t = juce::ValueTree::readFromData (data, (size_t) sizeInBytes);
    if (! t.isValid()) return;
    uiScale = t.getProperty ("uiScale", uiScale);
    device.loadInternal (t);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new UZ303Processor(); }
