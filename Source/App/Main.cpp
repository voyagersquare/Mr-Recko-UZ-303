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

        content = mc;
        mc->onTitleChanged = [this] (const juce::String& t) { setName (t); };
        setName (mc->getWindowTitle());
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

    // a project given on the command line (double click on a .uz303 file)
    void openFromCommandLine (const juce::String& commandLine)
    {
        for (auto arg : juce::StringArray::fromTokens (commandLine, true))
        {
            arg = arg.unquoted().trim();
            if (arg.isEmpty() || ! juce::File::isAbsolutePath (arg)) continue;
            juce::File f (arg);
            if (f.existsAsFile() && f.hasFileExtension (".uz303"))
            {
                content->openProject (f);
                return;
            }
        }
    }

private:
    MainComponent* content = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
};

class UZ303Application : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Mr Recko UZ-303"; }
    const juce::String getApplicationVersion() override { return UZ_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise (const juce::String& commandLine) override
    {
        window = std::make_unique<MainWindow> (getApplicationName());
        window->openFromCommandLine (commandLine);
    }
    void shutdown() override { window = nullptr; }
    void systemRequestedQuit() override { quit(); }
    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        if (! window) return;
        window->toFront (true);
        window->openFromCommandLine (commandLine);
    }

private:
    std::unique_ptr<MainWindow> window;
};

START_JUCE_APPLICATION (UZ303Application)
