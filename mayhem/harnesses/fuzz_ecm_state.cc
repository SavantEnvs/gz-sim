// Fuzz gz::sim::EntityComponentManager::SetState: the path that applies serialized simulation
// state received from the network (distributed simulation, log playback, GUI sync).
// Byte 0 selects the message type (SerializedStateMap or SerializedState); the rest is the
// protobuf wire encoding. Every component type gz-sim registers is linked in, so each
// component's Deserialize() is reachable. A fresh ECM per input: no state carries over.
#include <cstddef>
#include <cstdint>
#include <string>

#include <gz/common/Console.hh>
#include <gz/msgs/serialized.pb.h>
#include <gz/msgs/serialized_map.pb.h>

#include <gz/sim/EntityComponentManager.hh>
#include <gz/sim/components/components.hh>

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
  gz::common::Console::SetVerbosity(0);
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  if (size < 1)
    return -1;
  const bool useMap = data[0] & 1;
  ++data;
  --size;

  gz::sim::EntityComponentManager ecm;
  if (useMap)
  {
    gz::msgs::SerializedStateMap msg;
    if (!msg.ParseFromArray(data, static_cast<int>(size)))
      return -1;
    ecm.SetState(msg);
    // Apply it again on the now-populated ECM (updates + removals of existing entities).
    ecm.SetState(msg);
    gz::msgs::SerializedStateMap out;
    ecm.State(out);
    ecm.ChangedState(out);
  }
  else
  {
    gz::msgs::SerializedState msg;
    if (!msg.ParseFromArray(data, static_cast<int>(size)))
      return -1;
    ecm.SetState(msg);
    ecm.SetState(msg);
    auto out = ecm.State();
    auto changed = ecm.ChangedState();
    (void)out;
    (void)changed;
  }
  ecm.ProcessRemoveEntityRequests();
  return 0;
}
