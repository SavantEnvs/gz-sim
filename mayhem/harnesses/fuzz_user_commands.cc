// Fuzz gz-sim's UserCommands system (src/systems/user_commands/UserCommands.cc): the
// /world/<name>/... gz-transport services any peer on the network can call to create, remove,
// move and reconfigure entities. Byte 0 picks a service; the rest is that service's request
// protobuf, sent with gz::transport::Node::Request to the service UserCommands advertised (the
// same handler a remote `gz service` call reaches), then one PreUpdate executes the queued
// command against the ECM (CreateCommand -> SdfEntityCreator, PoseCommand, LightCommand,
// PhysicsCommand, Enable/DisableCollisionCommand -> HasContactSensor, VisualCommand, ...).
//
// Fresh ECM, EventManager and UserCommands instance per input (its services are unadvertised
// when it is destroyed). Kept across inputs: the SystemLoader (a cache of the loaded library),
// the parsed fixed world SDF (read-only), and gz-transport's process-wide node state. The
// transport partition is unique to this process and bound to 127.0.0.1, so no other process
// takes part.
#include <stdlib.h>
#include <unistd.h>

#include <cstddef>
#include <cstdint>
#include <string>

#include <gz/common/Console.hh>
#include <gz/msgs.hh>
#include <gz/transport/Node.hh>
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
static transport::Node *gClient = nullptr;

static const char *kWorld =
    "<?xml version='1.0'?><sdf version='1.11'><world name='default'>"
    "<light type='point' name='lamp'><pose>0 0 3 0 0 0</pose></light>"
    "<model name='box'><pose>0 0 0.5 0 0 0</pose>"
    "<link name='link'>"
    "<collision name='c'><geometry><box><size>1 1 1</size></box></geometry></collision>"
    "<visual name='v'><geometry><box><size>1 1 1</size></box></geometry></visual>"
    "<sensor name='contact' type='contact'><contact><collision>c</collision></contact></sensor>"
    "</link>"
    "<link name='wheel'><pose>1 0 0 0 0 0</pose>"
    "<collision name='wc'><geometry><cylinder><radius>0.2</radius><length>0.1</length>"
    "</cylinder></geometry></collision></link>"
    "<joint name='j' type='revolute'><parent>link</parent><child>wheel</child>"
    "<axis><xyz>0 1 0</xyz></axis></joint>"
    "</model></world></sdf>";

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
  common::Console::SetVerbosity(0);
  setenv("GZ_IP", "127.0.0.1", 1);
  setenv("GZ_PARTITION", ("gzfuzz_uc_" + std::to_string(getpid())).c_str(), 1);
  gLoader = new SystemLoader();
  gLoader->AddSystemPluginPath(GZ_FUZZ_SYSTEM_DIR);
  gWorldRoot = new sdf::Root();
  gWorldRoot->LoadSdfString(kWorld);
  if (gWorldRoot->WorldCount() != 1)
    abort();
  gClient = new transport::Node();
  return 0;
}

// EntityFactory.sdf_filename names a file or Fuel URL for sdformat to fetch and load: a
// resource load by design (network/file access), not parsing of the request. Such requests
// are rejected; the inline `sdf` string, `model`/`light` messages and clone path stay.
static bool fetchesResource(const msgs::EntityFactory &_m)
{
  return !_m.sdf_filename().empty();
}

template <typename Req>
static bool call(const std::string &_service, const uint8_t *data, size_t size, Req &req)
{
  if (!req.ParseFromArray(data, static_cast<int>(size)))
    return false;
  msgs::Boolean rep;
  bool result = false;
  gClient->Request("/world/default/" + _service, req, 1000u, rep, result);
  return true;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  if (size < 1)
    return -1;
  const uint8_t sel = data[0] % 12;
  ++data;
  --size;

  EntityComponentManager ecm;
  EventManager eventMgr;
  SdfEntityCreator creator(ecm, eventMgr);
  Entity worldEntity = creator.CreateEntities(gWorldRoot->WorldByIndex(0));
  ecm.ProcessRemoveEntityRequests();
  ecm.SetAllComponentsUnchanged();

  sdf::Plugin plugin(std::string(GZ_FUZZ_SYSTEM_DIR) + "/libgz-sim-user-commands-system.so",
                     "gz::sim::systems::UserCommands");
  auto sys = gLoader->LoadPlugin(plugin);
  if (!sys || !*sys)
    abort();
  (*sys)->QueryInterface<ISystemConfigure>()->Configure(
      worldEntity, plugin.ToElement(), ecm, eventMgr);

  bool ok = false;
  switch (sel)
  {
    case 0:
    {
      msgs::EntityFactory req;
      if (!req.ParseFromArray(data, static_cast<int>(size)) || fetchesResource(req))
        return -1;
      ok = call("create", data, size, req);
      break;
    }
    case 1:
    {
      msgs::EntityFactory_V req;
      if (!req.ParseFromArray(data, static_cast<int>(size)))
        return -1;
      for (const auto &f : req.data())
        if (fetchesResource(f))
          return -1;
      ok = call("create_multiple", data, size, req);
      break;
    }
    case 2: { msgs::Entity r; ok = call("remove", data, size, r); break; }
    case 3: { msgs::Pose r; ok = call("set_pose", data, size, r); break; }
    case 4: { msgs::Pose_V r; ok = call("set_pose_vector", data, size, r); break; }
    case 5: { msgs::Light r; ok = call("light_config", data, size, r); break; }
    case 6: { msgs::Physics r; ok = call("set_physics", data, size, r); break; }
    case 7:
    {
      msgs::SphericalCoordinates r;
      ok = call("set_spherical_coordinates", data, size, r);
      break;
    }
    case 8: { msgs::Entity r; ok = call("enable_collision", data, size, r); break; }
    case 9: { msgs::Entity r; ok = call("disable_collision", data, size, r); break; }
    case 10: { msgs::Visual r; ok = call("visual_config", data, size, r); break; }
    default:
    {
      msgs::WheelSlipParametersCmd r;
      ok = call("wheel_slip", data, size, r);
      break;
    }
  }
  if (!ok)
    return -1;

  UpdateInfo info;
  info.iterations = 1;
  info.dt = std::chrono::milliseconds(1);
  info.simTime = info.dt;
  (*sys)->QueryInterface<ISystemPreUpdate>()->PreUpdate(info, ecm);
  ecm.SetAllComponentsUnchanged();
  ecm.ProcessRemoveEntityRequests();
  return 0;
}
