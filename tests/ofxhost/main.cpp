// DaviFilm OFX test host: loads the DaviFilm.ofx bundle (OFX_PLUGIN_PATH), lists the
// plug-ins, renders one of them on a PFM image.
//   ofxtesthost list
//   ofxtesthost render <pluginId> <in.pfm> <out.pfm> [frame] [name=value ...]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include "ofxCore.h"
#include "ofxImageEffect.h"
#include "ofxhBinary.h"
#include "ofxhPropertySuite.h"
#include "ofxhClip.h"
#include "ofxhParam.h"
#include "ofxhMemory.h"
#include "ofxhImageEffect.h"
#include "ofxhPluginAPICache.h"
#include "ofxhPluginCache.h"
#include "ofxhHost.h"
#include "ofxhImageEffectAPI.h"
#include "hostDemoHostDescriptor.h"
#include "hostDemoEffectInstance.h"
#include "hostDemoClipInstance.h"

extern std::map<std::string, double> g_paramOverrides;
using namespace MyHost;

static bool readPFM(const char* fn) {
  FILE* f = fopen(fn, "rb"); if (!f) return false;
  char t[3] = {0}; float s;
  if (fscanf(f, "%2s %d %d %f", t, &TestImageStore::w, &TestImageStore::h, &s) != 4) return false; fgetc(f);
  size_t n = (size_t)TestImageStore::w * TestImageStore::h;
  std::vector<float> rgb(n * 3);
  if (fread(rgb.data(), 4, rgb.size(), f) != rgb.size()) return false;
  fclose(f);
  TestImageStore::rgba.resize(n * 4);
  for (size_t i = 0; i < n; i++) { for (int c = 0; c < 3; c++) TestImageStore::rgba[i * 4 + c] = rgb[i * 3 + c]; TestImageStore::rgba[i * 4 + 3] = 1.0f; }
  return true;
}

int main(int argc, char** argv) {
  if (argc < 2) { fprintf(stderr, "usage: list | render id in out [frame] [k=v...]\n"); return 2; }
  OFX::Host::PluginCache::getPluginCache()->setCacheVersion("dfTestHost");
  MyHost::Host host;
  OFX::Host::ImageEffect::PluginCache cache(host);
  cache.registerInCache(*OFX::Host::PluginCache::getPluginCache());
  OFX::Host::PluginCache::getPluginCache()->scanPluginFiles();

  if (!strcmp(argv[1], "list")) {
    for (auto* p : cache.getPlugins()) {
      std::cout << p->getIdentifier() << "  [" << p->getDescriptor().getProps().getStringProperty(kOfxPropLabel)
                << "]  params=" << p->getDescriptor().getParams().size() << std::endl;
    }
    return 0;
  }
  if (strcmp(argv[1], "render") || argc < 5) return 2;
  if (!readPFM(argv[3])) { fprintf(stderr, "cannot read %s\n", argv[3]); return 1; }
  double frame = argc > 5 ? atof(argv[5]) : 0.0;
  for (int i = 6; i < argc; i++) {
    std::string a(argv[i]); size_t e = a.find('=');
    g_paramOverrides[a.substr(0, e)] = atof(a.substr(e + 1).c_str());
  }
  OFX::Host::ImageEffect::ImageEffectPlugin* plugin = cache.getPluginById(argv[2]);
  if (!plugin) { fprintf(stderr, "plugin %s not found\n", argv[2]); return 1; }
  std::unique_ptr<OFX::Host::ImageEffect::Instance> inst(plugin->createInstance(kOfxImageEffectContextFilter, NULL));
  if (!inst) { fprintf(stderr, "createInstance failed\n"); return 1; }
  OfxStatus st = inst->createInstanceAction();
  if (st != kOfxStatOK && st != kOfxStatReplyDefault) { fprintf(stderr, "createInstanceAction %d\n", st); return 1; }
  if (!inst->getClipPreferences()) { fprintf(stderr, "clip prefs failed\n"); return 1; }
  OfxPointD rs = {1.0, 1.0};
  OfxRectI rw = {0, 0, TestImageStore::w, TestImageStore::h};
  OfxRectD roi = {0, 0, (double)TestImageStore::w, (double)TestImageStore::h};
  inst->beginRenderAction(frame, frame, 1.0, false, rs, true, false);
  std::map<OFX::Host::ImageEffect::ClipInstance*, OfxRectD> rois;
  inst->getRegionOfInterestAction(frame, rs, roi, rois);
  st = inst->renderAction(frame, kOfxImageFieldBoth, rw, rs, true, false, false);
  if (st != kOfxStatOK) { fprintf(stderr, "render failed %d\n", st); return 1; }
  inst->endRenderAction(frame, frame, 1.0, false, rs, true, false);
  MyClipInstance* out = dynamic_cast<MyClipInstance*>(inst->getClip("Output"));
  const float* d = out->getOutputImage()->data();
  FILE* f = fopen(argv[4], "wb");
  fprintf(f, "PF\n%d %d\n-1.0\n", TestImageStore::w, TestImageStore::h);
  size_t n = (size_t)TestImageStore::w * TestImageStore::h;
  for (size_t i = 0; i < n; i++) fwrite(d + i * 4, 4, 3, f);
  fclose(f);
  return 0;
}
