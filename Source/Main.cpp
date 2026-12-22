#include <juce_gui_extra/juce_gui_extra.h>
#include "MainComponent.h"
#include "Version.h"
#if JUCE_WINDOWS
 #include <windows.h>
#endif

class SelfTester : public juce::Timer
{
public:
    SelfTester (vpe::MainComponent* c, juce::File o) : comp (c), out (std::move (o)) { startTimer (300); }
    void timerCallback() override
    {
        if (! comp) { stopTimer(); return; }
        if (comp->selftestExportFinished())
        {
            stopTimer();
            fprintf (stderr, "[VPE] SELFTEST export=%s file=%s\n", comp->selftestExportSucceeded() ? "ok" : "fail", out.getFullPathName().toRawUTF8());
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
            return;
        }
        if (! started && comp->selftestAnalysisReady() && comp->project().snapshot()->notes.size() > 0)
        { started = true; comp->selftestEditAndExport (out); }
    }
    vpe::MainComponent* comp; juce::File out; bool started = false;
};

class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow (const juce::String& file, const juce::String& shotPath, const juce::String& selftestPath = {}, bool closeDialogTest = false)
        : DocumentWindow (vpe::titleWithVersion(), juce::Colour (0xff17191d), allButtons)
    {
        setUsingNativeTitleBar (true);
        setResizeLimits (1240, 700, 8192, 8192);
        setContentOwned (new vpe::MainComponent (file), true);
        setSize (1400, 900);
        setVisible (true);
        // start maximised (screenshot / self-test modes keep a fixed size so the output is reproducible)
        if (shotPath.isEmpty() && selftestPath.isEmpty())
        {
           #if JUCE_WINDOWS
            if (auto* peer = getPeer())
                if (auto* hwnd = peer->getNativeHandle())
                {
                    ::ShowWindow ((HWND) hwnd, SW_MAXIMIZE);
                    return;
                }
           #endif
            if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
                setBounds (d->userArea);
        }
        if (closeDialogTest)
        {
            // hidden GUI regression test: ask to close 30 s after launch, so the
            // "unsaved changes" alert (保存 / 不保存 / 取消) can be clicked by xdotool
            juce::Component::SafePointer<MainWindow> safe (this);
            juce::Timer::callAfterDelay (30000, [safe] { if (safe) safe->closeButtonPressed(); });
        }
        if (selftestPath.isNotEmpty()) tester = std::make_unique<SelfTester> (dynamic_cast<vpe::MainComponent*> (getContentComponent()), juce::File (selftestPath));
        if (shotPath.isNotEmpty())
        {
            juce::Component::SafePointer<MainWindow> safe (this);
            juce::Timer::callAfterDelay (4000, [safe, shotPath]
            {
                if (! safe) return;
                if (auto* c = safe->getContentComponent())
                {
                    auto img = c->createComponentSnapshot (c->getLocalBounds(), true);
                    juce::File f (shotPath);
                    f.deleteFile();
                    juce::FileOutputStream os (f);
                    juce::PNGImageFormat png;
                    png.writeImageToStream (img, os);
                    os.flush();
                }
                juce::JUCEApplication::getInstance()->systemRequestedQuit();
            });
        }
    }
    void closeButtonPressed() override
    {
        auto* c = dynamic_cast<vpe::MainComponent*> (getContentComponent());
        if (! c) { juce::JUCEApplication::getInstance()->systemRequestedQuit(); return; }
        juce::Component::SafePointer<MainWindow> safe (this);
        c->requestClose ([safe]
        {
            if (safe) juce::JUCEApplication::getInstance()->systemRequestedQuit();
        });
    }
    std::unique_ptr<SelfTester> tester;
};

class VPEApp : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return vpe::productNameUtf8(); }
    const juce::String getApplicationVersion() override { return vpe::versionString(); }
    void initialise (const juce::String&) override
    {
        const auto args = getCommandLineParameterArray();
        juce::String file, shot, selftest;
        bool closeDialogTest = false;
        for (int i = 0; i < args.size(); ++i)
        {
            if (args[i] == "--shot" && i + 1 < args.size()) shot = args[++i];
            else if (args[i] == "--selftest" && i + 1 < args.size()) selftest = args[++i];
            else if (args[i] == "--close-dialog-test") closeDialogTest = true;
            else if (! args[i].startsWith ("--")) file = args[i];
        }
        vpe::MainComponent::setSuppressAudioAlert (shot.isNotEmpty() || selftest.isNotEmpty());
        if (closeDialogTest) vpe::MainComponent::setSuppressAudioAlert (true);
        w = std::make_unique<MainWindow> (file, shot, selftest, closeDialogTest);
    }
    void shutdown() override { w.reset(); }
    void systemRequestedQuit() override { quit(); }
private:
    std::unique_ptr<MainWindow> w;
};

START_JUCE_APPLICATION (VPEApp)
