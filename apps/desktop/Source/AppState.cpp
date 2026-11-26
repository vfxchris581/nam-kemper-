#include "AppState.h"

#include "npb/Convolver.h"
#include "npb/NamModel.h"

AppState::AppState()
{
  juce::PropertiesFile::Options o;
  o.applicationName = "NAM Profiling Bridge";
  o.filenameSuffix = ".settings";
  o.folderName = "NAM Profiling Bridge";
  o.osxLibrarySubFolder = "Application Support";
  mProps.setStorageParameters(o);

  const auto defaultRoot = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                             .getChildFile("NAM Profiling Bridge")
                             .getChildFile("Library");
  const juce::String root = settings().getValue("libraryRoot", defaultRoot.getFullPathName());
  mLibrary = std::make_unique<npb::ProfileLibrary>(root.toStdString());

  std::unique_ptr<juce::XmlElement> devState(settings().getXmlValue("audioDevice"));
  const auto err = mAudio.initialise(devState.get());
  if (err.isNotEmpty())
    mStatus = "Audio device: " + err;
  mAudio.setRouting(settings().getIntValue("inputChannel", 0), settings().getIntValue("outputChannel", 0),
                    settings().getBoolValue("mirror", false));

  auto pg = npb::makeSyntheticGuitarProgramme(48000);
  di = std::move(pg.signal);
  diRate = pg.fs;
  diSegments = pg.segments;
  diSynthetic = true;
  diName = "Built-in synthetic DI (24 s)";
}

AppState::~AppState()
{
  mPool.removeAllJobs(true, 30000);
  if (auto xml = mAudio.saveState())
    settings().setValue("audioDevice", xml.get());
  settings().setValue("inputChannel", mAudio.inputChannel());
  settings().setValue("outputChannel", mAudio.outputChannel());
  saveProject();
  mProps.saveIfNeeded();
}

void AppState::openProject(const npb::ConversionProject& p)
{
  mProject = p;
  namAnalysis.reset();
  kemperAnalysis.reset();
  comparison.reset();
  plan.reset();
  iterations.clear();
  renderA.clear();
  renderB.clear();
  settings().setValue("lastProject", juce::String(p.id));
  sendChangeMessage();
}

void AppState::saveProject()
{
  if (mProject)
  {
    try
    {
      mLibrary->save(*mProject);
    }
    catch (const std::exception& e)
    {
      mStatus = juce::String("Could not save project: ") + e.what();
    }
  }
}

void AppState::closeProject()
{
  saveProject();
  mProject.reset();
  sendChangeMessage();
}

std::optional<double> AppState::effectiveInputLevelDbu() const
{
  if (!mProject)
    return std::nullopt;
  if (mProject->info.inputLevelDbu)
    return mProject->info.inputLevelDbu;
  return mProject->userInputLevelDbu;
}

void AppState::runJob(const juce::String& name, std::function<void()> work, std::function<void()> done)
{
  if (mBusy.exchange(true))
    return;
  mBusyName = name;
  sendChangeMessage();
  mPool.addJob([this, work = std::move(work), done = std::move(done)]() mutable {
    juce::String error;
    try
    {
      work();
    }
    catch (const std::exception& e)
    {
      error = e.what();
    }
    juce::MessageManager::callAsync([this, done = std::move(done), error] {
      mBusy.store(false);
      mBusyName.clear();
      if (error.isNotEmpty())
        setStatus("Error: " + error);
      else if (done)
        done();
      sendChangeMessage();
    });
  });
}

void AppState::setStatus(const juce::String& s)
{
  mStatus = s;
  sendChangeMessage();
}

juce::String AppState::loadBridge()
{
  if (!mProject)
    return "No project open.";
  try
  {
    auto amp = std::make_unique<npb::NamAmp>(mProject->namCopyPath);
    npb::Signal ir;
    if (mProject->cabinet == npb::CabinetMode::BridgeIr && mProject->cabIrPath.size())
    {
      const double fs = mAudio.sampleRate() > 0 ? mAudio.sampleRate() : 48000.0;
      ir = npb::loadImpulseResponse(mProject->cabIrPath, fs);
    }
    mAudio.configureBridge(std::move(amp), ir);
    mAudio.bridge().setInputGainDb(static_cast<float>(mProject->inputGainDb));
    mAudio.bridge().setOutputGainDb(static_cast<float>(mProject->outputGainDb));
    mAudio.startBridge();
    return {};
  }
  catch (const std::exception& e)
  {
    return e.what();
  }
}
