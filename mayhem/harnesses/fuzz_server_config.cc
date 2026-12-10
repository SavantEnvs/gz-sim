// Fuzz gz::sim::parsePluginsFromString: the parser behind server.config files
// (GZ_SIM_SERVER_CONFIG_PATH, ~/.gz/sim/<v>/server.config, `gz sim` default plugins).
// The input is the XML document; every parsed PluginInfo is read back and converted.
#include <cstddef>
#include <cstdint>
#include <string>

#include <gz/common/Console.hh>
#include <sdf/Element.hh>
#include <sdf/Plugin.hh>

#include <gz/sim/ServerConfig.hh>

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
  gz::common::Console::SetVerbosity(0);
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  const std::string xml(reinterpret_cast<const char *>(data), size);
  auto plugins = gz::sim::parsePluginsFromString(xml);
  size_t total = 0;
  for (const auto &info : plugins)
  {
    total += info.EntityName().size() + info.EntityType().size();
    const sdf::Plugin &p = info.Plugin();
    total += p.Name().size() + p.Filename().size() + p.Contents().size();
    sdf::ElementPtr elem = p.ToElement();
    if (elem)
      total += elem->ToString("").size();
    gz::sim::ServerConfig::PluginInfo copy(info);
    total += copy.Plugin().Name().size();
  }
  gz::sim::ServerConfig cfg;
  for (const auto &info : plugins)
    cfg.AddPlugin(info);
  total += cfg.Plugins().size();
  return total == static_cast<size_t>(-1) ? 1 : 0;
}
