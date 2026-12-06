#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

#include "Engine/Device.h"

class UZ303Processor : public juce::AudioProcessor
{
public:
    UZ303Processor();
    ~UZ303Processor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Mr Recko UZ-303"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    uz::Device& getDevice() { return device; }
    float uiScale = 0.8f;

private:
    uz::Device device;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UZ303Processor)
};
