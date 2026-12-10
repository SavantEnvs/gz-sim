// Seed generator for the ecm-state, conversions, log-playback and user-commands targets (not
// built by build.sh; the generated files are committed under mayhem/<target>/testsuite/).
// Usage: gen_seeds <out-dir> <world.sdf>...
// For every world: load it with SdfEntityCreator and dump the ECM's serialized state (both
// message forms), convert its SDF objects to the msgs::* types the conversions harness parses,
// write a state.tlog holding those states, and build UserCommands requests from it.
// Every seed is <selector byte><protobuf wire encoding> (log-playback: the raw sqlite file).
#include <chrono>
#include <fstream>
#include <iostream>
#include <string>

#include <gz/common/Console.hh>
#include <gz/common/Filesystem.hh>
#include <gz/msgs.hh>
#include <gz/transport/log/Log.hh>
#include <sdf/sdf.hh>

#include <gz/sim/Conversions.hh>
#include <gz/sim/EntityComponentManager.hh>
#include <gz/sim/EventManager.hh>
#include <gz/sim/SdfEntityCreator.hh>
#include <gz/sim/components/components.hh>

using namespace gz;
using namespace gz::sim;

static std::string gOut;
static int gCount = 0;

static void put(const std::string &_target, const std::string &_name, int _sel,
                const google::protobuf::Message &_m)
{
  std::string bytes;
  _m.SerializeToString(&bytes);
  if (bytes.empty())
    return;
  const std::string dir = gOut + "/" + _target + "/testsuite";
  common::createDirectories(dir);
  std::ofstream f(dir + "/" + _name + "_" + std::to_string(gCount++), std::ios::binary);
  if (_sel >= 0)
    f.put(static_cast<char>(_sel));
  f << bytes;
}

int main(int argc, char **argv)
{
  common::Console::SetVerbosity(0);
  gOut = argv[1];
  for (int a = 2; a < argc; ++a)
  {
    const std::string stem = common::basename(argv[a]).substr(0, common::basename(argv[a]).find('.'));
    sdf::Root root;
    root.Load(argv[a]);
    if (root.WorldCount() == 0)
      continue;
    const sdf::World *world = root.WorldByIndex(0);
    EntityComponentManager ecm;
    EventManager em;
    SdfEntityCreator creator(ecm, em);
    creator.CreateEntities(world);
    ecm.ProcessRemoveEntityRequests();

    // ecm-state: byte 0 & 1 == 1 -> SerializedStateMap, else SerializedState.
    msgs::SerializedStateMap stateMap;
    ecm.State(stateMap);
    msgs::SerializedState state = ecm.State();
    put("ecm-state", stem + "_map", 1, stateMap);
    put("ecm-state", stem + "_state", 0, state);

    // log-playback: a state.tlog with the initial state then a few later states.
    {
      const std::string dir = gOut + "/log-playback/testsuite";
      common::createDirectories(dir);
      const std::string path = dir + "/" + stem + ".tlog";
      common::removeFile(path);
      {
        transport::log::Log log;
        if (log.Open(path, std::ios_base::out))
        {
          std::string b1, b2;
          stateMap.SerializeToString(&b1);
          state.SerializeToString(&b2);
          const std::string topic = "/world/" + world->Name() + "/changed_state";
          for (int i = 0; i < 4; ++i)
          {
            const auto t = std::chrono::milliseconds(100 * i);
            if (i % 2 == 0)
              log.InsertMessage(t, topic, "gz.msgs.SerializedStateMap", b1.data(), b1.size());
            else
              log.InsertMessage(t, topic, "gz.msgs.SerializedState", b2.data(), b2.size());
          }
          msgs::StringMsg sdfMsg;
          sdfMsg.set_data(root.Element()->ToString(""));
          std::string b3;
          sdfMsg.SerializeToString(&b3);
          log.InsertMessage(std::chrono::milliseconds(0), "/" + world->Name() + "/sdf",
                            "gz.msgs.StringMsg", b3.data(), b3.size());
        }
      }
    }

    // conversions selectors (fuzz_conversions.cc): 0 Geometry 1 Material 2 Actor 3 Light
    // 4 Axis 5 Scene 6 Atmosphere 7 Physics 8 Sensor 9 Collision 10 ParticleEmitter
    // 11 Projector 12 Inertial 13 SensorNoise/WorldStatistics
    put("conversions", stem + "_scene", 5, convert<msgs::Scene>(*world->Scene()));
    if (world->Atmosphere())
      put("conversions", stem + "_atmo", 6, convert<msgs::Atmosphere>(*world->Atmosphere()));
    if (world->PhysicsByIndex(0))
      put("conversions", stem + "_physics", 7, convert<msgs::Physics>(*world->PhysicsByIndex(0)));
    for (uint64_t i = 0; i < world->LightCount(); ++i)
    {
      put("conversions", stem + "_light", 3, convert<msgs::Light>(*world->LightByIndex(i)));
      put("user-commands", stem + "_light", 5, convert<msgs::Light>(*world->LightByIndex(i)));
    }
    for (uint64_t i = 0; i < world->ActorCount(); ++i)
      put("conversions", stem + "_actor", 2, convert<msgs::Actor>(*world->ActorByIndex(i)));
    for (uint64_t m = 0; m < world->ModelCount() && m < 3; ++m)
    {
      const sdf::Model *model = world->ModelByIndex(m);
      msgs::EntityFactory ef;
      ef.set_sdf("<?xml version='1.0'?><sdf version='1.11'>" +
                 model->Element()->ToString("") + "</sdf>");
      ef.set_name(model->Name() + "_new");
      ef.set_allow_renaming(true);
      put("user-commands", stem + "_create", 0, ef);
      msgs::Pose pose;
      pose.set_name(model->Name());
      pose.mutable_position()->set_z(2.0);
      put("user-commands", stem + "_pose", 3, pose);
      for (uint64_t l = 0; l < model->LinkCount(); ++l)
      {
        const sdf::Link *link = model->LinkByIndex(l);
        put("conversions", stem + "_inertial", 12, convert<msgs::Inertial>(link->Inertial()));
        for (uint64_t c = 0; c < link->CollisionCount(); ++c)
        {
          put("conversions", stem + "_collision", 9,
              convert<msgs::Collision>(*link->CollisionByIndex(c)));
          put("conversions", stem + "_geom", 0,
              convert<msgs::Geometry>(*link->CollisionByIndex(c)->Geom()));
        }
        for (uint64_t v = 0; v < link->VisualCount(); ++v)
          if (link->VisualByIndex(v)->Material())
            put("conversions", stem + "_material", 1,
                convert<msgs::Material>(*link->VisualByIndex(v)->Material()));
        for (uint64_t s = 0; s < link->SensorCount(); ++s)
          put("conversions", stem + "_sensor", 8, convert<msgs::Sensor>(*link->SensorByIndex(s)));
        for (uint64_t p = 0; p < link->ParticleEmitterCount(); ++p)
          put("conversions", stem + "_pe", 10,
              convert<msgs::ParticleEmitter>(*link->ParticleEmitterByIndex(p)));
        for (uint64_t p = 0; p < link->ProjectorCount(); ++p)
          put("conversions", stem + "_proj", 11,
              convert<msgs::Projector>(*link->ProjectorByIndex(p)));
      }
      for (uint64_t j = 0; j < model->JointCount(); ++j)
        if (model->JointByIndex(j)->Axis(0))
          put("conversions", stem + "_axis", 4, convert<msgs::Axis>(*model->JointByIndex(j)->Axis(0)));
    }
  }

  // user-commands requests against the harness's fixed world (world 'default', model 'box',
  // link 'link' with collision 'c' and a contact sensor, light 'lamp').
  {
    msgs::EntityFactory ef;
    ef.set_sdf("<?xml version='1.0'?><sdf version='1.11'><model name='m2'><link name='l'>"
               "<collision name='c'><geometry><sphere><radius>1</radius></sphere></geometry>"
               "</collision></link></model></sdf>");
    put("user-commands", "fixed_create_sdf", 0, ef);
    msgs::EntityFactory clone;
    clone.set_clone_name("box");
    put("user-commands", "fixed_clone", 0, clone);
    msgs::EntityFactory_V v;
    *v.add_data() = ef;
    *v.add_data() = clone;
    put("user-commands", "fixed_create_multi", 1, v);
    msgs::Entity rm;
    rm.set_name("box");
    rm.set_type(msgs::Entity::MODEL);
    put("user-commands", "fixed_remove", 2, rm);
    msgs::Pose_V pv;
    auto *p = pv.add_pose();
    p->set_name("box");
    p->mutable_position()->set_x(1);
    put("user-commands", "fixed_pose_v", 4, pv);
    msgs::Light light;
    light.set_name("lamp");
    light.set_type(msgs::Light::POINT);
    light.set_range(10);
    put("user-commands", "fixed_light", 5, light);
    msgs::Physics phys;
    phys.set_max_step_size(0.002);
    phys.set_real_time_factor(2.0);
    put("user-commands", "fixed_physics", 6, phys);
    msgs::SphericalCoordinates sc;
    sc.set_latitude_deg(37.0);
    sc.set_longitude_deg(-122.0);
    sc.set_elevation(10.0);
    put("user-commands", "fixed_spherical", 7, sc);
    msgs::Entity col;
    col.set_name("box");
    col.set_type(msgs::Entity::MODEL);
    put("user-commands", "fixed_enable_collision", 8, col);
    put("user-commands", "fixed_disable_collision", 9, col);
    msgs::Visual vis;
    vis.set_name("v");
    vis.set_parent_name("link");
    vis.mutable_material()->mutable_diffuse()->set_r(1.0);
    put("user-commands", "fixed_visual", 10, vis);
    msgs::WheelSlipParametersCmd ws;
    ws.mutable_entity()->set_name("wheel");
    ws.mutable_entity()->set_type(msgs::Entity::LINK);
    ws.set_slip_compliance_lateral(0.1);
    ws.set_slip_compliance_longitudinal(0.2);
    put("user-commands", "fixed_wheel_slip", 11, ws);
  }
  std::cout << "wrote " << gCount << " seeds" << std::endl;
  return 0;
}
