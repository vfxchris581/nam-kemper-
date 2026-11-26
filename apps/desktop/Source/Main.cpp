#include <JuceHeader.h>

#include "AppState.h"
#include "npb/NamModel.h"
#include "Pages.h"
#include "Ui.h"

namespace
{
class Sidebar : public juce::Component
{
public:
  std::function<void(int)> onSelect;
  juce::StringArray items{"1  NAM Import",         "2  NAM Model Analyzer", "3  Conversion Engine",
                          "4  Kemper Compatibility", "5  Audio Calibration",  "6  A/B Sound Comparison",
                          "7  Profile Management",  "8  Export Center"};
  int selected = 0;

  void paint(juce::Graphics& g) override
  {
    using namespace ui::colours;
    g.fillAll(panel);
    g.setColour(accent);
    g.setFont(juce::Font(juce::FontOptions(17.0f, juce::Font::bold)));
    g.drawText("NAM PROFILING", 18, 16, getWidth() - 20, 22, juce::Justification::left);
    g.setColour(textDim);
    g.setFont(12.0f);
    g.drawText("BRIDGE for KEMPER PROFILER", 18, 38, getWidth() - 20, 16, juce::Justification::left);
    for (int i = 0; i < items.size(); ++i)
    {
      auto r = rowBounds(i);
      if (i == selected)
      {
        g.setColour(accent.withAlpha(0.18f));
        g.fillRect(r);
        g.setColour(accent);
        g.fillRect(r.removeFromLeft(3));
      }
      g.setColour(i == selected ? text : textDim);
      g.setFont(14.0f);
      g.drawText(items[i], rowBounds(i).withTrimmedLeft(18), juce::Justification::centredLeft);
    }
  }
  void mouseDown(const juce::MouseEvent& e) override
  {
    for (int i = 0; i < items.size(); ++i)
      if (rowBounds(i).contains(e.getPosition()))
      {
        selected = i;
        repaint();
        if (onSelect)
          onSelect(i);
      }
  }

private:
  juce::Rectangle<int> rowBounds(int i) const { return {0, 76 + i * 38, getWidth(), 38}; }
};

class MainComponent : public juce::Component, private juce::ChangeListener, private juce::Timer
{
public:
  MainComponent(juce::String screenshotDir = {})
  : mShotDir(std::move(screenshotDir))
  {
    setLookAndFeel(&mLnf);
    mPages.push_back(std::make_unique<ImportPage>(mState));
    mPages.push_back(std::make_unique<AnalyzerPage>(mState));
    mPages.push_back(std::make_unique<ConversionPage>(mState));
    mPages.push_back(std::make_unique<CompatibilityPage>(mState));
    mPages.push_back(std::make_unique<CalibrationPage>(mState));
    mPages.push_back(std::make_unique<ABPage>(mState));
    mPages.push_back(std::make_unique<LibraryPage>(mState));
    mPages.push_back(std::make_unique<ExportPage>(mState));
    for (auto& p : mPages)
      addChildComponent(*p);
    addAndMakeVisible(mSidebar);
    addAndMakeVisible(mStatus);
    mStatus.setColour(juce::Label::backgroundColourId, ui::colours::panel);
    mSidebar.onSelect = [this](int i) { show(i); };
    mState.addChangeListener(this);

    // reopen the last project
    // reopen the last project (or the most recent one in the library)
    const auto last = mState.settings().getValue("lastProject");
    try
    {
      if (last.isNotEmpty())
        mState.openProject(mState.library().load(last.toStdString()));
      else if (auto all = mState.library().list(); !all.empty())
        mState.openProject(all.front());
    }
    catch (...)
    {
    }
    show(mState.hasProject() ? 1 : 0);
    setSize(1320, 860);
    startTimerHz(4);
    if (mShotDir.isNotEmpty())
      runScreenshots();
  }

  // --screenshots <dir>: renders every page to PNG (docs and visual regression checks).
  void runScreenshots()
  {
    auto finish = [this] {
      juce::File dir(mShotDir);
      dir.createDirectory();
      for (int i = 0; i < (int)mPages.size(); ++i)
      {
        show(i);
        updateStatus();
        const auto img = createComponentSnapshot(getLocalBounds(), true, 1.0f);
        juce::FileOutputStream out(dir.getChildFile(juce::String(i + 1) + ".png"));
        out.setPosition(0);
        out.truncate();
        juce::PNGImageFormat().writeImageToStream(img, out);
      }
      juce::JUCEApplication::getInstance()->systemRequestedQuit();
    };
    if (!mState.hasProject())
    {
      juce::Timer::callAfterDelay(1500, finish);
      return;
    }
    // Real analysis of the open project so the analyzer page shows measured data.
    const std::string path = mState.project().namCopyPath;
    auto result = std::make_shared<npb::AnalysisReport>();
    mState.runJob("Analysing model",
                  [path, result] {
                    npb::NamAmp amp(path);
                    npb::AnalysisOptions opt;
                    opt.fs = amp.nativeSampleRate();
                    *result = npb::analyseProcessor(amp, opt);
                  },
                  [this, result, finish] {
                    mState.namAnalysis = *result;
                    mState.sendChangeMessage();
                    juce::Timer::callAfterDelay(800, finish);
                  });
  }

  ~MainComponent() override
  {
    stopTimer();
    mState.removeChangeListener(this);
    mPages.clear();
    setLookAndFeel(nullptr);
  }

  void resized() override
  {
    auto r = getLocalBounds();
    mStatus.setBounds(r.removeFromBottom(26));
    mSidebar.setBounds(r.removeFromLeft(240));
    for (auto& p : mPages)
      p->setBounds(r);
  }

private:
  void show(int i)
  {
    for (std::size_t k = 0; k < mPages.size(); ++k)
      mPages[k]->setVisible(static_cast<int>(k) == i);
    mPages[static_cast<std::size_t>(i)]->pageShown();
    mSidebar.selected = i;
    mSidebar.repaint();
  }
  void changeListenerCallback(juce::ChangeBroadcaster*) override { updateStatus(); }
  void timerCallback() override { updateStatus(); }
  void updateStatus()
  {
    juce::String s;
    if (mState.busy())
      s << "Working: " << mState.busyName() << "...   ";
    s << (mState.hasProject() ? "Project: " + juce::String(mState.project().name) + "   " : juce::String("No project   "));
    s << "Audio: " << (mState.audio().running() ? juce::String(mState.audio().sampleRate(), 0) + " Hz / " +
                                                    juce::String(mState.audio().bufferSize()) + " smp"
                                                : juce::String("stopped"))
      << "   " << mState.status();
    mStatus.setText(s, juce::dontSendNotification);
  }

  juce::String mShotDir;
  ui::LookAndFeel mLnf;
  AppState mState;
  Sidebar mSidebar;
  std::vector<std::unique_ptr<ui::Page>> mPages;
  juce::Label mStatus;
};

class MainWindow : public juce::DocumentWindow
{
public:
  MainWindow(const juce::String& name, const juce::String& screenshotDir)
  : DocumentWindow(name, ui::colours::background, DocumentWindow::allButtons)
  {
    setUsingNativeTitleBar(true);
    setContentOwned(new MainComponent(screenshotDir), true);
    setResizable(true, true);
    setResizeLimits(1100, 720, 4000, 3000);
    centreWithSize(getWidth(), getHeight());
    setVisible(true);
  }
  void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
};
} // namespace

class NamProfilingBridgeApp : public juce::JUCEApplication
{
public:
  const juce::String getApplicationName() override { return "NAM Profiling Bridge"; }
  const juce::String getApplicationVersion() override { return NPB_VERSION; }
  bool moreThanOneInstanceAllowed() override { return false; }
  void initialise(const juce::String& cmd) override
  {
    const auto args = juce::StringArray::fromTokens(cmd, true);
    juce::String shots;
    const int i = args.indexOf("--screenshots");
    if (i >= 0 && i + 1 < args.size())
      shots = args[i + 1].unquoted();
    mWindow = std::make_unique<MainWindow>(getApplicationName(), shots);
  }
  void shutdown() override { mWindow.reset(); }
  void systemRequestedQuit() override { quit(); }

private:
  std::unique_ptr<MainWindow> mWindow;
};

START_JUCE_APPLICATION(NamProfilingBridgeApp)
