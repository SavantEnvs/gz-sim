// Fuzz gz-sim's log playback system (src/systems/log/LogPlayback.cc) on a state.tlog file, the
// recorded-log input of `gz sim --playback <dir>`. The input is written as <scratch>/state.tlog;
// a fixed world is created with SdfEntityCreator (as the server does before systems load), the
// LogPlayback system is loaded with SystemLoader and configured with <playback_path> = scratch
// dir, which opens the sqlite log through gz-transport's log API, parses the first
// SerializedState/SerializedStateMap into the ECM, and then a few Update steps replay the
// following messages (Pose_V, SerializedState*, SDF).
//
// Fresh ECM, EventManager and LogPlayback instance per input; destroying the instance resets
// LogPlayback's process-wide "started" flag. The scratch dir is emptied after every input. The
// SystemLoader is kept across inputs only as a cache of the loaded library.
#include <stdlib.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <string>

#include <gz/common/Console.hh>
#include <gz/common/Filesystem.hh>
#include <sdf/Element.hh>
#include <sdf/Plugin.hh>
#include <sdf/Root.hh>

#include <gz/sim/EntityComponentManager.hh>
#include <gz/sim/EventManager.hh>
#include <gz/sim/SdfEntityCreator.hh>
#include <gz/sim/System.hh>
#include <gz/sim/SystemLoader.hh>
#include <gz/sim/Types.hh>

#ifndef GZ_FUZZ_SYSTEM_DIR
#define GZ_FUZZ_SYSTEM_DIR "/mayhem/build_fuzz/lib"
#endif

using namespace gz;
using namespace gz::sim;

static SystemLoader *gLoader = nullptr;
static sdf::Root *gWorldRoot = nullptr;
static std::string gDir;

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
  common::Console::SetVerbosity(0);
  const char *tmp = getenv("TMPDIR");
  std::string tmpl = std::string(tmp && *tmp ? tmp : "/tmp") + "/gzlogXXXXXX";
  if (!mkdtemp(&tmpl[0]))
    abort();
  gDir = tmpl + "/log";
  gLoader = new SystemLoader();
  gLoader->AddSystemPluginPath(GZ_FUZZ_SYSTEM_DIR);
  gWorldRoot = new sdf::Root();
  gWorldRoot->LoadSdfString(
      "<?xml version='1.0'?><sdf version='1.11'><world name='default'>"
      "<model name='box'><pose>0 0 0.5 0 0 0</pose><link name='link'>"
      "<collision name='c'><geometry><box><size>1 1 1</size></box></geometry></collision>"
      "<visual name='v'><geometry><box><size>1 1 1</size></box></geometry></visual>"
      "</link></model></world></sdf>");
  if (gWorldRoot->WorldCount() != 1)
    abort();
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  common::removeAll(gDir);
  common::createDirectories(gDir);
  {
    std::ofstream f(gDir + "/state.tlog", std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char *>(data), static_cast<std::streamsize>(size));
  }

  {
    EntityComponentManager ecm;
    EventManager eventMgr;
    SdfEntityCreator creator(ecm, eventMgr);
    Entity worldEntity = creator.CreateEntities(gWorldRoot->WorldByIndex(0));
    ecm.ProcessRemoveEntityRequests();

    sdf::Plugin plugin(std::string(GZ_FUZZ_SYSTEM_DIR) + "/libgz-sim-log-system.so",
                       "gz::sim::systems::LogPlayback",
                       "<playback_path>" + gDir + "</playback_path>");
    auto sys = gLoader->LoadPlugin(plugin);
    if (!sys || !*sys)
      abort();
    if (auto *cfg = (*sys)->QueryInterface<ISystemConfigure>())
      cfg->Configure(worldEntity, plugin.ToElement(), ecm, eventMgr);

    UpdateInfo info;
    info.paused = false;
    info.dt = std::chrono::milliseconds(100);
    for (int step = 0; step < 5; ++step)
    {
      info.iterations = step + 1;
      info.simTime += info.dt;
      info.realTime += info.dt;
      if (auto *up = (*sys)->QueryInterface<ISystemUpdate>())
        up->Update(info, ecm);
      ecm.SetAllComponentsUnchanged();
      ecm.ProcessRemoveEntityRequests();
    }
  }
  common::removeAll(gDir);
  return 0;
}
