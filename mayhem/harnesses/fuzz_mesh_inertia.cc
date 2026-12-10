// Fuzz gz-sim's mesh inertia path: a mesh file named by an SDF <mesh><uri> on a link whose
// <inertial auto="true">. Same steps as ServerPrivate::LoadSdfRootHelper: register
// MeshInertiaCalculator as sdformat's custom inertia calculator, LoadSdfString with
// SKIP_CALCULATION_IN_LOAD, then Root::ResolveAutoInertials -> MeshInertiaCalculator::operator()
// -> gz::sim::loadMesh (src/Util.cc) -> gz-common mesh loader -> GetMeshTriangles /
// CalculateMassProperties / CorrectMassMatrix. Also gz::sim::meshAxisAlignedBox on the mesh.
//
// Byte 0 picks the file extension (the loader dispatches on it); the rest is the mesh file,
// written into a per-process scratch dir under $TMPDIR. gz-common's MeshManager caches meshes by
// path, so the harness removes the mesh from it after each input: no state carries over.
#include <stdlib.h>
#include <unistd.h>

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <string>

#include <gz/common/Console.hh>
#include <gz/common/MeshManager.hh>
#include <sdf/Collision.hh>
#include <sdf/Geometry.hh>
#include <sdf/Link.hh>
#include <sdf/Mesh.hh>
#include <sdf/Model.hh>
#include <sdf/ParserConfig.hh>
#include <sdf/Root.hh>

#include <gz/sim/Util.hh>
#include "MeshInertiaCalculator.hh"

static std::string gDir;

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
  gz::common::Console::SetVerbosity(0);
  const char *tmp = getenv("TMPDIR");
  std::string tmpl = std::string(tmp && *tmp ? tmp : "/tmp") + "/gzmeshXXXXXX";
  if (!mkdtemp(&tmpl[0]))
    abort();
  gDir = tmpl;
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  static const char *kExt[] = {"obj", "stl", "dae", "glb", "gltf", "fbx"};
  if (size < 1)
    return -1;
  const std::string path =
      gDir + "/mesh." + kExt[data[0] % (sizeof(kExt) / sizeof(kExt[0]))];
  {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char *>(data + 1), static_cast<std::streamsize>(size - 1));
  }

  const std::string sdfString =
      "<?xml version='1.0'?><sdf version='1.11'><model name='m'><link name='l'>"
      "<inertial auto='true'><density>1000</density></inertial>"
      "<collision name='c'><geometry><mesh><uri>" + path + "</uri>"
      "<scale>1 1 1</scale></mesh></geometry></collision>"
      "</link></model></sdf>";

  sdf::ParserConfig config;
  config.SetStoreResolvedURIs(true);
  config.SetCalculateInertialConfiguration(
      sdf::ConfigureResolveAutoInertials::SKIP_CALCULATION_IN_LOAD);
  gz::sim::MeshInertiaCalculator calc;
  config.RegisterCustomInertiaCalc(calc);

  sdf::Root root;
  sdf::Errors errors = root.LoadSdfString(sdfString, config);
  root.ResolveAutoInertials(errors, config);

  if (const sdf::Model *model = root.Model())
    if (const sdf::Link *link = model->LinkByIndex(0))
      if (const sdf::Collision *col = link->CollisionByIndex(0))
        if (const sdf::Mesh *mesh = col->Geom()->MeshShape())
          (void)gz::sim::meshAxisAlignedBox(*mesh);

  gz::common::MeshManager::Instance()->RemoveMesh(path);
  unlink(path.c_str());
  return 0;
}
