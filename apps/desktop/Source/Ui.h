#pragma once
// Shared look & feel and widgets: meters, log-frequency plots, check lists, pages.
#include <JuceHeader.h>

#include "npb/Workflow.h"

namespace ui
{
namespace colours
{
const juce::Colour background{0xff15171b};
const juce::Colour panel{0xff1e2127};
const juce::Colour panelLight{0xff272b33};
const juce::Colour text{0xffe6e8eb};
const juce::Colour textDim{0xff9aa1ab};
const juce::Colour accent{0xffe0a43a};   // warm amber
const juce::Colour accentB{0xff4f9de0};  // blue (series B / Kemper)
const juce::Colour good{0xff4caf72};
const juce::Colour warn{0xffe0b23a};
const juce::Colour bad{0xffe05a4f};
} // namespace colours

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
  LookAndFeel();
  juce::Font getTextButtonFont(juce::TextButton&, int h) override { return juce::Font(juce::FontOptions(std::min(15.0f, h * 0.55f))); }
};

// Peak meter with clip latch (dBFS).
class Meter : public juce::Component
{
public:
  void setLevel(float peakDb, float rmsDb, bool clipped);
  void resetClip() { mClip = false; repaint(); }
  void paint(juce::Graphics&) override;

private:
  float mPeak = -120, mRms = -120;
  bool mClip = false;
};

// Curves over log frequency (or linear X when logX = false).
class Plot : public juce::Component
{
public:
  struct Series
  {
    juce::String name;
    std::vector<double> x, y;
    juce::Colour colour;
  };
  void setSeries(std::vector<Series> s);
  void setRange(double xMin, double xMax, double yMin, double yMax, bool logX);
  void setLabels(juce::String xLabel, juce::String yLabel);
  void paint(juce::Graphics&) override;

private:
  std::vector<Series> mSeries;
  double mXMin = 20, mXMax = 20000, mYMin = -24, mYMax = 24;
  bool mLogX = true;
  juce::String mXLabel{"Hz"}, mYLabel{"dB"};
};

class CheckList : public juce::Component
{
public:
  void setChecks(std::vector<npb::Check> c);
  void paint(juce::Graphics&) override;
  int preferredHeight() const { return static_cast<int>(mChecks.size()) * 22 + 4; }

private:
  std::vector<npb::Check> mChecks;
};

// Base for the eight main sections.
class Page : public juce::Component
{
public:
  explicit Page(juce::String title, juce::String subtitle);
  void paint(juce::Graphics&) override;
  // Area below the header for subclasses.
  juce::Rectangle<int> content() const;
  virtual void pageShown() {}

protected:
  juce::String mTitle, mSubtitle;
};

// Read-only multi-line text block.
std::unique_ptr<juce::TextEditor> makeReadout(juce::String initial = {});
void styleButton(juce::TextButton& b, bool primary = false);
juce::String fmt(double v, int decimals = 1);
} // namespace ui
