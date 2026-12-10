// Fuzz gz::sim::convert<sdf::T>(msgs::T) (include/gz/sim/Conversions.hh): the conversions
// gz-sim applies to protobuf messages it receives (UserCommands entity factory, light/visual/
// physics config services, GUI) before turning them into SDF objects, then back.
// Byte 0 selects the message type; the rest is the protobuf wire encoding.
#include <chrono>
#include <cstddef>
#include <cstdint>

#include <gz/common/Console.hh>
#include <gz/msgs.hh>
#include <sdf/sdf.hh>

#include <gz/sim/Conversions.hh>

using namespace gz;
using namespace gz::sim;

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
  common::Console::SetVerbosity(0);
  return 0;
}

template <typename Msg, typename Sdf>
static int roundTrip(const uint8_t *data, size_t size)
{
  Msg msg;
  if (!msg.ParseFromArray(data, static_cast<int>(size)))
    return -1;
  Sdf s = convert<Sdf>(msg);
  Msg back = convert<Msg>(s);
  (void)back;
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  if (size < 1)
    return -1;
  const uint8_t sel = data[0] % 14;
  ++data;
  --size;
  switch (sel)
  {
    case 0: return roundTrip<msgs::Geometry, sdf::Geometry>(data, size);
    case 1: return roundTrip<msgs::Material, sdf::Material>(data, size);
    case 2: return roundTrip<msgs::Actor, sdf::Actor>(data, size);
    case 3: return roundTrip<msgs::Light, sdf::Light>(data, size);
    case 4: return roundTrip<msgs::Axis, sdf::JointAxis>(data, size);
    case 5: return roundTrip<msgs::Scene, sdf::Scene>(data, size);
    case 6: return roundTrip<msgs::Atmosphere, sdf::Atmosphere>(data, size);
    case 7: return roundTrip<msgs::Physics, sdf::Physics>(data, size);
    case 8: return roundTrip<msgs::Sensor, sdf::Sensor>(data, size);
    case 9: return roundTrip<msgs::Collision, sdf::Collision>(data, size);
    case 10: return roundTrip<msgs::ParticleEmitter, sdf::ParticleEmitter>(data, size);
    case 11: return roundTrip<msgs::Projector, sdf::Projector>(data, size);
    case 12:
    {
      msgs::Inertial msg;
      if (!msg.ParseFromArray(data, static_cast<int>(size)))
        return -1;
      math::Inertiald in = convert<math::Inertiald>(msg);
      msgs::Inertial back = convert<msgs::Inertial>(in);
      (void)back;
      return 0;
    }
    default:
    {
      msgs::SensorNoise msg;
      if (!msg.ParseFromArray(data, static_cast<int>(size)))
        return -1;
      sdf::Noise n = convert<sdf::Noise>(msg);
      (void)n;
      msgs::WorldStatistics ws;
      if (ws.ParseFromArray(data, static_cast<int>(size)))
      {
        UpdateInfo info = convert<UpdateInfo>(ws);
        msgs::WorldStatistics back = convert<msgs::WorldStatistics>(info);
        (void)back;
      }
      return 0;
    }
  }
}
