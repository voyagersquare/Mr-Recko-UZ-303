#include <juce_gui_basics/juce_gui_basics.h>

#include "MainComponent.h"

class MainWindow : public juce::DocumentWindow
{
public:
    explicit MainWindow (const juce::String& name)
        : DocumentWindow (name, juce::Colour (0xff17171a), DocumentWindow::minimiseButton | DocumentWindow::closeButton)
    {
        setUsingNativeTitleBar (true);
        auto* mc = new MainComponent();

        // first start / small screens: make the unit fit on the display
        if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        {
            const auto full = mc->sizeForScale (1.0f);
            const float fit = (float) (d->userBounds.getHeight() - 70) / (float) full.y;
            if (mc->getPanelScale() > fit) mc->setPanelScale (std::max (0.4f, fit));
        }

        setContentOwned (mc, true);
        setResizable (true, true);
        const auto full = mc->sizeForScale (1.0f);
        setResizeLimits ((int) (full.x * 0.4f), (int) (full.y * 0.4f), (int) (full.x * 1.6f), (int) (full.y * 1.6f));
        if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) full.x / (double) full.y);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
        mc->grabKeyboardFocus();
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
};

class UZ303Application : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Mr Recko UZ-303"; }
    const juce::String getApplicationVersion() override { return "1.0.0"; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise (const juce::String&) override { window = std::make_unique<MainWindow> (getApplicationName()); }
    void shutdown() override { window = nullptr; }
    void systemRequestedQuit() override { quit(); }
    void anotherInstanceStarted (const juce::String&) override
    {
        if (window) window->toFront (true);
    }

private:
    std::unique_ptr<MainWindow> window;
};

START_JUCE_APPLICATION (UZ303Application)
