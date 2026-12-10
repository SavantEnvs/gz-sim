// Fuzz loading an SDF world into gz-sim, the way the server does for `gz sim world.sdf`:
//   sdf::Root::LoadSdfString -> SdfEntityCreator::CreateEntities (world, models, links, joints,
//   collisions, visuals, sensors, lights, actors -> ECM components) -> for every <plugin> the
//   world and its models declare, SystemLoader::LoadPlugin + Configure (each system's own
//   <plugin> parameter parsing) + a few PreUpdate/Update/PostUpdate steps.
// This is Server/SimulationRunner's load path without gz-transport discovery and threads, so
// each exec is fast and depends only on its input (fresh ECM/EventManager/systems per input).
//
// Plugins are allow-listed to the gz-sim systems build.sh builds (from GZ_FUZZ_SYSTEM_DIR):
// a <plugin filename> is otherwise an arbitrary shared object to dlopen, i.e. code execution
// by design, not a parser. The SystemLoader is kept across inputs only as a dlopen cache.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <gz/common/Console.hh>
#include <sdf/Plugin.hh>
#include <sdf/Root.hh>
#include <sdf/World.hh>

#include <gz/sim/EntityComponentManager.hh>
#include <gz/sim/EventManager.hh>
#include <gz/sim/Events.hh>
#include <gz/sim/SdfEntityCreator.hh>
#include <gz/sim/System.hh>
#include <gz/sim/SystemLoader.hh>
#include <gz/sim/Types.hh>

#ifndef GZ_FUZZ_SYSTEM_DIR
#define GZ_FUZZ_SYSTEM_DIR "/mayhem/build_fuzz/lib"
#endif

using namespace gz;
using namespace gz::sim;

static const std::set<std::string> kAllowed = {
  "buoyancy", "hydrodynamics", "lift-drag", "thruster", "wind-effects",
  "buoyancy-engine", "triggered-publisher", "elevator", "diff-drive",
  "apply-link-wrench", "detachable-joint", "joint-controller", "touchplugin",
  "user-commands", "lighter_than_air_dynamics", "advanced-lift-drag"};

static SystemLoader *gLoader = nullptr;

// Maps a <plugin filename> to an allow-listed system library path, or "" if not allowed.
static std::string allowedPath(std::string f)
{
  if (f.rfind("lib", 0) == 0)
    f = f.substr(3);
  if (f.size() > 3 && f.compare(f.size() - 3, 3, ".so") == 0)
    f = f.substr(0, f.size() - 3);
  const std::string pre = "gz-sim-", suf = "-system";
  if (f.rfind(pre, 0) != 0 || f.size() <= pre.size() + suf.size() ||
      f.compare(f.size() - suf.size(), suf.size(), suf) != 0)
    return "";
  const std::string name = f.substr(pre.size(), f.size() - pre.size() - suf.size());
  if (!kAllowed.count(name))
    return "";
  return std::string(GZ_FUZZ_SYSTEM_DIR) + "/libgz-sim-" + name + "-system.so";
}

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
  common::Console::SetVerbosity(0);
  gLoader = new SystemLoader();
  gLoader->AddSystemPluginPath(GZ_FUZZ_SYSTEM_DIR);
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  const std::string sdfString(reinterpret_cast<const char *>(data), size);
  sdf::Root root;
  sdf::Errors errors = root.LoadSdfString(sdfString);
  if (root.WorldCount() == 0)
    return 0;
  const sdf::World *world = root.WorldByIndex(0);
  if (!world)
    return 0;

  EntityComponentManager ecm;
  EventManager eventMgr;
  std::vector<std::pair<Entity, sdf::Plugin>> toLoad;
  auto conn = eventMgr.Connect<events::LoadSdfPlugins>(
      [&toLoad](Entity _entity, const sdf::Plugins &_plugins)
      {
        for (const auto &p : _plugins)
          toLoad.emplace_back(_entity, p);
      });

  SdfEntityCreator creator(ecm, eventMgr);
  Entity worldEntity = creator.CreateEntities(world);
  (void)worldEntity;
  ecm.ProcessRemoveEntityRequests();

  std::vector<SystemPluginPtr> systems;
  for (auto &[entity, plugin] : toLoad)
  {
    const std::string path = allowedPath(plugin.Filename());
    if (path.empty())
      continue;
    plugin.SetFilename(path);
    auto sys = gLoader->LoadPlugin(plugin);
    if (!sys || !*sys)
      continue;
    if (auto *cfg = (*sys)->QueryInterface<ISystemConfigure>())
      cfg->Configure(entity, plugin.ToElement(), ecm, eventMgr);
    systems.push_back(*sys);
  }

  UpdateInfo info;
  info.paused = false;
  info.dt = std::chrono::milliseconds(1);
  for (int step = 0; step < 3; ++step)
  {
    info.iterations = step + 1;
    info.simTime += info.dt;
    info.realTime += info.dt;
    for (auto &s : systems)
      if (auto *pre = s->QueryInterface<ISystemPreUpdate>())
        pre->PreUpdate(info, ecm);
    for (auto &s : systems)
      if (auto *up = s->QueryInterface<ISystemUpdate>())
        up->Update(info, ecm);
    for (auto &s : systems)
      if (auto *post = s->QueryInterface<ISystemPostUpdate>())
        post->PostUpdate(info, ecm);
    ecm.SetAllComponentsUnchanged();
    ecm.ProcessRemoveEntityRequests();
  }
  systems.clear();
  return 0;
}
