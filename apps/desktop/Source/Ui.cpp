#include "Ui.h"

namespace ui
{
LookAndFeel::LookAndFeel()
{
  using namespace colours;
  setColour(juce::ResizableWindow::backgroundColourId, background);
  setColour(juce::TextButton::buttonColourId, panelLight);
  setColour(juce::TextButton::textColourOffId, text);
  setColour(juce::TextButton::buttonOnColourId, accent);
  setColour(juce::TextButton::textColourOnId, juce::Colours::black);
  setColour(juce::Label::textColourId, text);
  setColour(juce::TextEditor::backgroundColourId, panel);
  setColour(juce::TextEditor::textColourId, text);
  setColour(juce::TextEditor::outlineColourId, panelLight);
  setColour(juce::TextEditor::focusedOutlineColourId, accent);
  setColour(juce::ComboBox::backgroundColourId, panelLight);
  setColour(juce::ComboBox::textColourId, text);
  setColour(juce::ComboBox::outlineColourId, panelLight);
  setColour(juce::PopupMenu::backgroundColourId, panel);
  setColour(juce::PopupMenu::textColourId, text);
  setColour(juce::PopupMenu::highlightedBackgroundColourId, accent);
  setColour(juce::Slider::thumbColourId, accent);
  setColour(juce::Slider::trackColourId, accent.withAlpha(0.6f));
  setColour(juce::Slider::textBoxTextColourId, text);
  setColour(juce::Slider::textBoxOutlineColourId, panelLight);
  setColour(juce::ListBox::backgroundColourId, panel);
  setColour(juce::ToggleButton::textColourId, text);
  setColour(juce::ToggleButton::tickColourId, accent);
  setColour(juce::ProgressBar::foregroundColourId, accent);
  setColour(juce::ProgressBar::backgroundColourId, panelLight);
  setColour(juce::TableHeaderComponent::backgroundColourId, panelLight);
  setColour(juce::TableHeaderComponent::textColourId, text);
}

void Meter::setLevel(float peakDb, float rmsDb, bool clipped)
{
  mPeak = peakDb;
  mRms = rmsDb;
  mClip = mClip || clipped;
  repaint();
}

void Meter::paint(juce::Graphics& g)
{
  auto r = getLocalBounds().toFloat();
  g.setColour(colours::panelLight);
  g.fillRoundedRectangle(r, 3.0f);
  auto toX = [&](float db) { return r.getX() + r.getWidth() * juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f); };
  auto bar = r.reduced(2.0f);
  g.setColour(colours::good.withAlpha(0.55f));
  g.fillRect(bar.withRight(toX(mRms)));
  g.setColour(mPeak > -1.0f ? colours::bad : (mPeak > -6.0f ? colours::warn : colours::good));
  g.fillRect(juce::Rectangle<float>(toX(mPeak) - 2.0f, bar.getY(), 2.0f, bar.getHeight()));
  g.setColour(colours::textDim);
  g.setFont(10.0f);
  for (int db : {-48, -36, -24, -12, -6, 0})
    g.drawVerticalLine(static_cast<int>(toX(static_cast<float>(db))), bar.getY(), bar.getBottom());
  g.setColour(colours::text);
  g.drawText(juce::String(mPeak, 1) + " dBFS", getLocalBounds().reduced(6, 0), juce::Justification::centredRight);
  if (mClip)
  {
    g.setColour(colours::bad);
    g.fillRoundedRectangle(r.removeFromLeft(34.0f).reduced(2.0f), 2.0f);
    g.setColour(juce::Colours::white);
    g.drawText("CLIP", getLocalBounds().removeFromLeft(34), juce::Justification::centred);
  }
}

void Plot::setSeries(std::vector<Series> s)
{
  mSeries = std::move(s);
  repaint();
}

void Plot::setRange(double xMin, double xMax, double yMin, double yMax, bool logX)
{
  mXMin = xMin;
  mXMax = xMax;
  mYMin = yMin;
  mYMax = yMax;
  mLogX = logX;
  repaint();
}

void Plot::setLabels(juce::String x, juce::String y)
{
  mXLabel = std::move(x);
  mYLabel = std::move(y);
}

void Plot::paint(juce::Graphics& g)
{
  auto r = getLocalBounds().toFloat();
  g.setColour(colours::panel);
  g.fillRoundedRectangle(r, 4.0f);
  auto area = r.reduced(8.0f);
  auto header = area.removeFromTop(16.0f); // axis label + legend row
  area.removeFromLeft(34.0f);
  area.removeFromBottom(18.0f);
  auto xpos = [&](double x) {
    const double t = mLogX ? (std::log10(x) - std::log10(mXMin)) / (std::log10(mXMax) - std::log10(mXMin))
                           : (x - mXMin) / (mXMax - mXMin);
    return area.getX() + static_cast<float>(t) * area.getWidth();
  };
  auto ypos = [&](double y) {
    return area.getY() + static_cast<float>((mYMax - juce::jlimit(mYMin, mYMax, y)) / (mYMax - mYMin)) * area.getHeight();
  };
  g.setFont(10.0f);
  if (mLogX)
    for (double f : {50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0})
    {
      if (f < mXMin || f > mXMax)
        continue;
      g.setColour(colours::panelLight);
      g.drawVerticalLine(static_cast<int>(xpos(f)), area.getY(), area.getBottom());
      g.setColour(colours::textDim);
      g.drawText(f >= 1000 ? juce::String(f / 1000.0, 0) + "k" : juce::String(f, 0),
                 juce::Rectangle<float>(xpos(f) - 20, area.getBottom() + 2, 40, 14), juce::Justification::centred);
    }
  else
    for (int i = 0; i <= 6; ++i)
    {
      const double x = mXMin + (mXMax - mXMin) * i / 6.0;
      g.setColour(colours::panelLight);
      g.drawVerticalLine(static_cast<int>(xpos(x)), area.getY(), area.getBottom());
      g.setColour(colours::textDim);
      g.drawText(juce::String(x, 0), juce::Rectangle<float>(xpos(x) - 20, area.getBottom() + 2, 40, 14),
                 juce::Justification::centred);
    }
  for (int i = 0; i <= 4; ++i)
  {
    const double y = mYMin + (mYMax - mYMin) * i / 4.0;
    g.setColour(colours::panelLight);
    g.drawHorizontalLine(static_cast<int>(ypos(y)), area.getX(), area.getRight());
    g.setColour(colours::textDim);
    g.drawText(juce::String(y, 0), juce::Rectangle<float>(r.getX() + 2, ypos(y) - 7, 36, 14), juce::Justification::centredRight);
  }
  g.drawText(mYLabel, header.withWidth(80.0f), juce::Justification::left);

  float legendX = header.getX() + 90; // after the y-axis label
  for (const auto& s : mSeries)
  {
    juce::Path p;
    bool started = false;
    for (std::size_t i = 0; i < std::min(s.x.size(), s.y.size()); ++i)
    {
      if (s.x[i] < mXMin || s.x[i] > mXMax || !std::isfinite(s.y[i]))
        continue;
      const juce::Point<float> pt(xpos(s.x[i]), ypos(s.y[i]));
      if (!started)
        p.startNewSubPath(pt);
      else
        p.lineTo(pt);
      started = true;
    }
    g.setColour(s.colour);
    g.strokePath(p, juce::PathStrokeType(2.0f));
    g.drawText(s.name, juce::Rectangle<float>(legendX, header.getY(), 140, 14), juce::Justification::left);
    legendX += 150;
  }
}

void CheckList::setChecks(std::vector<npb::Check> c)
{
  mChecks = std::move(c);
  repaint();
}

void CheckList::paint(juce::Graphics& g)
{
  int y = 2;
  for (const auto& c : mChecks)
  {
    juce::Colour col = c.state == npb::CheckState::Pass   ? colours::good
                       : c.state == npb::CheckState::Warn ? colours::warn
                       : c.state == npb::CheckState::Fail ? colours::bad
                                                          : colours::textDim;
    g.setColour(col);
    g.fillEllipse(4.0f, y + 5.0f, 10.0f, 10.0f);
    g.setColour(colours::text);
    g.setFont(13.0f);
    g.drawText(c.label, 22, y, 210, 20, juce::Justification::centredLeft);
    g.setColour(colours::textDim);
    g.drawText(c.detail, 236, y, getWidth() - 240, 20, juce::Justification::centredLeft);
    y += 22;
  }
}

Page::Page(juce::String t, juce::String s)
: mTitle(std::move(t))
, mSubtitle(std::move(s))
{
}

void Page::paint(juce::Graphics& g)
{
  g.fillAll(colours::background);
  g.setColour(colours::text);
  g.setFont(juce::Font(juce::FontOptions(22.0f, juce::Font::bold)));
  g.drawText(mTitle, 24, 14, getWidth() - 48, 30, juce::Justification::centredLeft);
  g.setColour(colours::textDim);
  g.setFont(13.0f);
  g.drawText(mSubtitle, 24, 42, getWidth() - 48, 18, juce::Justification::centredLeft);
}

juce::Rectangle<int> Page::content() const { return getLocalBounds().withTrimmedTop(70).reduced(24, 8); }

std::unique_ptr<juce::TextEditor> makeReadout(juce::String initial)
{
  auto t = std::make_unique<juce::TextEditor>();
  t->setMultiLine(true, true);
  t->setReadOnly(true);
  t->setScrollbarsShown(true);
  t->setCaretVisible(false);
  t->setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 13.0f, juce::Font::plain)));
  t->setText(initial, false);
  return t;
}

void styleButton(juce::TextButton& b, bool primary)
{
  if (primary)
  {
    b.setColour(juce::TextButton::buttonColourId, colours::accent);
    b.setColour(juce::TextButton::textColourOffId, juce::Colours::black);
  }
}

juce::String fmt(double v, int decimals) { return juce::String(v, decimals); }
} // namespace ui
