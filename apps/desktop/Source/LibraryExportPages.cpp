#include "Pages.h"

#include "npb/AudioFile.h"
#include "npb/Report.h"

using namespace ui;

// ================================================================= LibraryPage
LibraryPage::LibraryPage(AppState& s)
: Page("Profile Management", "All conversion projects: organise, name, annotate, verify integrity.")
, mS(s)
{
  mDetails = makeReadout();
  mTable.setModel(this);
  auto& h = mTable.getHeader();
  h.addColumn("Name", 1, 260);
  h.addColumn("Stage", 2, 90);
  h.addColumn("Category", 3, 120);
  h.addColumn("Architecture", 4, 110);
  h.addColumn("Rate", 5, 70);
  h.addColumn("Best match (dB)", 6, 110);
  h.addColumn("Kemper rig", 7, 160);
  mTable.setRowHeight(24);
  for (juce::Component* c : std::initializer_list<juce::Component*>{
         &mTable, &mOpen, &mRename, &mIntegrity, &mReveal, &mDelete, &mSaveNotes, &mNotes, &mTags, &mNotesL, &mTagsL,
         mDetails.get()})
    addAndMakeVisible(c);
  styleButton(mOpen, true);
  mNotes.setMultiLine(true);
  mNotes.setReturnKeyStartsNewLine(true);

  auto selected = [this]() -> npb::ConversionProject* {
    const int r = mTable.getSelectedRow();
    return (r >= 0 && r < (int)mRows.size()) ? &mRows[(size_t)r] : nullptr;
  };
  mOpen.onClick = [this, selected] {
    if (auto* p = selected())
      mS.openProject(*p);
  };
  mRename.onClick = [this, selected] {
    auto* p = selected();
    if (!p)
      return;
    auto* w = new juce::AlertWindow("Rename project", "New name:", juce::MessageBoxIconType::NoIcon);
    w->addTextEditor("name", p->name);
    w->addButton("Rename", 1);
    w->addButton("Cancel", 0);
    const auto id = p->id;
    w->enterModalState(true, juce::ModalCallbackFunction::create([this, w, id](int result) {
                         if (result == 1)
                         {
                           auto proj = mS.library().load(id);
                           proj.name = w->getTextEditorContents("name").toStdString();
                           mS.library().save(proj);
                           if (mS.hasProject() && mS.project().id == id)
                             mS.project().name = proj.name;
                           refresh();
                         }
                       }),
                       true);
  };
  mIntegrity.onClick = [this, selected] {
    if (auto* p = selected())
    {
      std::string msg;
      const bool ok = mS.library().verifyIntegrity(*p, &msg);
      mS.setStatus(juce::String(ok ? "OK: " : "PROBLEM: ") + msg);
    }
  };
  mReveal.onClick = [selected] {
    if (auto* p = selected())
      juce::File(p->folder).revealToUser();
  };
  mDelete.onClick = [this, selected] {
    auto* p = selected();
    if (!p)
      return;
    const auto id = p->id;
    juce::AlertWindow::showOkCancelBox(
      juce::MessageBoxIconType::WarningIcon, "Delete project",
      "Delete the project folder for '" + juce::String(p->name) +
        "'? Measurements and registered rig copies inside it are removed. The original .nam file is not touched.",
      "Delete", "Cancel", nullptr, juce::ModalCallbackFunction::create([this, id](int r) {
        if (r != 1)
          return;
        if (mS.hasProject() && mS.project().id == id)
          mS.closeProject();
        try
        {
          mS.library().remove(id);
        }
        catch (const std::exception& e)
        {
          mS.setStatus(e.what());
        }
        refresh();
      }));
  };
  mSaveNotes.onClick = [this, selected] {
    auto* p = selected();
    if (!p)
      return;
    auto proj = mS.library().load(p->id);
    proj.notes = mNotes.getText().toStdString();
    proj.tags.clear();
    for (auto t : juce::StringArray::fromTokens(mTags.getText(), ",", ""))
      if (t.trim().isNotEmpty())
        proj.tags.push_back(t.trim().toStdString());
    mS.library().save(proj);
    if (mS.hasProject() && mS.project().id == proj.id)
    {
      mS.project().notes = proj.notes;
      mS.project().tags = proj.tags;
    }
    refresh();
  };
  refresh();
}

LibraryPage::~LibraryPage() = default;

void LibraryPage::resized()
{
  auto r = content();
  auto bottom = r.removeFromBottom(220);
  auto buttons = r.removeFromBottom(36);
  for (auto* b : {&mOpen, &mRename, &mIntegrity, &mReveal, &mDelete})
    b->setBounds(buttons.removeFromLeft(140).reduced(2, 4));
  mTable.setBounds(r);
  auto left = bottom.removeFromLeft(bottom.getWidth() / 2);
  mTagsL.setBounds(left.removeFromTop(20));
  mTags.setBounds(left.removeFromTop(26));
  mNotesL.setBounds(left.removeFromTop(20));
  mSaveNotes.setBounds(left.removeFromBottom(30).withWidth(120));
  mNotes.setBounds(left.reduced(0, 2));
  bottom.removeFromLeft(10);
  mDetails->setBounds(bottom);
}

void LibraryPage::refresh()
{
  mRows = mS.library().list();
  mTable.updateContent();
  mTable.repaint();
  showDetails();
}

void LibraryPage::paintRowBackground(juce::Graphics& g, int, int, int, bool selected)
{
  g.fillAll(selected ? colours::accent.withAlpha(0.25f) : colours::panel);
}

void LibraryPage::paintCell(juce::Graphics& g, int row, int col, int w, int h, bool)
{
  if (row < 0 || row >= (int)mRows.size())
    return;
  const auto& p = mRows[(size_t)row];
  juce::String t;
  switch (col)
  {
    case 1: t = p.name; break;
    case 2: t = npb::toString(p.stage); break;
    case 3: t = p.info.inferredCategory(); break;
    case 4: t = p.info.architecture; break;
    case 5: t = juce::String(p.info.sampleRate / 1000.0, 1) + "k"; break;
    case 6:
    {
      double best = 1e9;
      for (const auto& v : p.verifications)
        best = std::min(best, v.bandMeanAbsDb);
      t = p.verifications.empty() ? "-" : juce::String(best, 2);
      break;
    }
    case 7: t = p.kemperRigs.empty() ? "-" : juce::String(p.kemperRigs.back().rigName); break;
    default: break;
  }
  g.setColour(colours::text);
  g.setFont(13.0f);
  g.drawText(t, 6, 0, w - 8, h, juce::Justification::centredLeft);
}

void LibraryPage::selectedRowsChanged(int) { showDetails(); }

void LibraryPage::cellDoubleClicked(int row, int, const juce::MouseEvent&)
{
  if (row >= 0 && row < (int)mRows.size())
    mS.openProject(mRows[(size_t)row]);
}

void LibraryPage::showDetails()
{
  const int r = mTable.getSelectedRow();
  if (r < 0 || r >= (int)mRows.size())
  {
    mDetails->setText(juce::String((int)mRows.size()) + " projects in " + mS.library().root(), false);
    mNotes.clear();
    mTags.clear();
    return;
  }
  const auto& p = mRows[(size_t)r];
  juce::String t;
  t << p.name << "\nID: " << p.id << "\nCreated: " << p.createdAt << "\nFolder: " << p.folder << "\nSource: "
    << p.namOriginalPath << "\nCabinet: " << npb::toString(p.cabinet) << "\nGains: in " << fmt(p.inputGainDb)
    << " dB, out " << fmt(p.outputGainDb) << " dB\n\nVerifications:\n";
  for (const auto& v : p.verifications)
    t << "  " << v.timestamp << "  band " << fmt(v.bandMeanAbsDb, 2) << " dB, env " << fmt(v.envelopeCorr, 3) << "\n";
  t << "\nKemper rigs:\n";
  for (const auto& k : p.kemperRigs)
    t << "  " << k.rigName << "  (" << k.registeredAt << ")\n";
  mDetails->setText(t, false);
  mNotes.setText(p.notes, false);
  juce::StringArray tags;
  for (const auto& tg : p.tags)
    tags.add(tg);
  mTags.setText(tags.joinIntoString(", "), false);
}

// ================================================================= ExportPage
ExportPage::ExportPage(AppState& s)
: Page("Export Center", "Reports, renders and project bundles. Kemper Rigs are exported by Rig Manager and registered here.")
, mS(s)
{
  mText = makeReadout();
  for (juce::Component* c :
       std::initializer_list<juce::Component*>{&mReport, &mRenders, &mBundle, &mRig, &mReveal, mText.get()})
    addAndMakeVisible(c);
  styleButton(mRig, true);
  mReport.onClick = [this] { exportReport(); };
  mRenders.onClick = [this] { exportRenders(); };
  mBundle.onClick = [this] { exportBundle(); };
  mRig.onClick = [this] { registerRig(); };
  mReveal.onClick = [this] {
    if (mS.hasProject())
      juce::File(mS.project().folder).revealToUser();
  };
  mS.addChangeListener(this);
  refresh();
}

ExportPage::~ExportPage() { mS.removeChangeListener(this); }

void ExportPage::resized()
{
  auto r = content();
  auto col = r.removeFromLeft(380);
  for (auto* b : {&mRig, &mReport, &mRenders, &mBundle, &mReveal})
  {
    b->setBounds(col.removeFromTop(38).reduced(0, 3));
    col.removeFromTop(4);
  }
  r.removeFromLeft(16);
  mText->setBounds(r);
}

void ExportPage::refresh()
{
  const bool p = mS.hasProject();
  for (auto* b : {&mReport, &mRenders, &mBundle, &mRig, &mReveal})
    b->setEnabled(p);
  mReport.setEnabled(p && mS.comparison.has_value());
  mRenders.setEnabled(p && !mS.renderA.empty());
  juce::String t;
  t << "GETTING THE PROFILE OUT OF THE KEMPER\n"
    << "1. On the Kemper: store the profiled and refined Rig.\n"
    << "2. Kemper Rig Manager (4.0.53+ for OS 14): find the Rig under your PROFILER, drag it to the Local Library.\n"
    << "3. Right-click the Rig in the Local Library and export it to a .krig file.\n"
    << "4. Click 'Register Kemper rig...' here and choose that file. It is copied into the project and linked\n"
    << "   to the NAM source, calibration and verification measurements.\n"
    << "To share the Profile: send the .krig; recipients import it by dragging it into Rig Manager.\n\n"
    << "This application never creates, edits or converts Kemper files.\n\n";
  if (p)
  {
    const auto& pr = mS.project();
    t << "PROJECT: " << pr.name << "  [" << npb::toString(pr.stage) << "]\n";
    for (const auto& k : pr.kemperRigs)
      t << "  Rig: " << k.rigName << "\n       " << k.path << "\n       sha256 " << k.sha256 << "\n";
    for (const auto& v : pr.verifications)
      t << "  Verification " << v.timestamp << ": " << v.reportPath << "\n";
  }
  mText->setText(t, false);
}

void ExportPage::exportReport()
{
  mChooser = std::make_unique<juce::FileChooser>("Save verification report", juce::File(mS.project().folder).getChildFile("report.html"), "*.html");
  mChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                        [this](const juce::FileChooser& fc) {
                          auto f = fc.getResult();
                          if (f == juce::File())
                            return;
                          npb::VerificationReportInput in;
                          in.title = mS.project().name + " — NAM vs Kemper verification";
                          in.model = &mS.project().info;
                          in.comparison = &*mS.comparison;
                          in.plan = mS.plan ? &*mS.plan : nullptr;
                          in.analysisNam = mS.namAnalysis ? &*mS.namAnalysis : nullptr;
                          in.analysisKemper = mS.kemperAnalysis ? &*mS.kemperAnalysis : nullptr;
                          in.syntheticDi = mS.diSynthetic;
                          f.replaceWithText(npb::verificationReportHtml(in));
                          f.withFileExtension("json").replaceWithText(npb::comparisonToJson(*mS.comparison));
                          mS.setStatus("Report exported: " + f.getFullPathName());
                        });
}

void ExportPage::exportRenders()
{
  mChooser = std::make_unique<juce::FileChooser>("Folder for A/B renders");
  mChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                        [this](const juce::FileChooser& fc) {
                          const auto d = fc.getResult();
                          if (d == juce::File())
                            return;
                          const auto base = juce::File::createLegalFileName(mS.project().name);
                          npb::writeWavMono(d.getChildFile(base + "_A_nam.wav").getFullPathName().toStdString(),
                                            mS.renderA, mS.diRate, npb::WavFormat::Float32);
                          if (!mS.renderB.empty())
                            npb::writeWavMono(d.getChildFile(base + "_B_kemper.wav").getFullPathName().toStdString(),
                                              mS.renderB, mS.diRate, npb::WavFormat::Float32);
                          npb::writeWavMono(d.getChildFile(base + "_DI.wav").getFullPathName().toStdString(), mS.di,
                                            mS.diRate, npb::WavFormat::Pcm24);
                          mS.setStatus("Renders exported to " + d.getFullPathName());
                        });
}

void ExportPage::exportBundle()
{
  mChooser = std::make_unique<juce::FileChooser>(
    "Save project bundle",
    juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
      .getChildFile(juce::File::createLegalFileName(mS.project().name) + ".zip"),
    "*.zip");
  mChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                        [this](const juce::FileChooser& fc) {
                          const auto f = fc.getResult();
                          if (f == juce::File())
                            return;
                          juce::ZipFile::Builder zip;
                          const juce::File folder(mS.project().folder);
                          for (const auto& e : juce::RangedDirectoryIterator(folder, true, "*", juce::File::findFiles))
                            zip.addFile(e.getFile(), 9, e.getFile().getRelativePathFrom(folder));
                          f.deleteFile();
                          juce::FileOutputStream out(f);
                          if (out.openedOk() && zip.writeToStream(out, nullptr))
                            mS.setStatus("Bundle written: " + f.getFullPathName());
                          else
                            mS.setStatus("Could not write " + f.getFullPathName());
                        });
}

void ExportPage::registerRig()
{
  mChooser = std::make_unique<juce::FileChooser>("Kemper rig exported from Rig Manager", juce::File(), "*.krig;*.kipr");
  mChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                        [this](const juce::FileChooser& fc) {
                          const auto f = fc.getResult();
                          if (f == juce::File())
                            return;
                          try
                          {
                            const auto r = mS.library().registerKemperRig(mS.project(), f.getFullPathName().toStdString(),
                                                                          f.getFileNameWithoutExtension().toStdString());
                            mS.setStatus("Registered Kemper rig " + juce::String(r.rigName));
                          }
                          catch (const std::exception& e)
                          {
                            mS.setStatus(e.what());
                          }
                          refresh();
                        });
}
