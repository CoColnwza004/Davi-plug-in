// DaviFilm OFX test host: loads the DaviFilm.ofx bundle (OFX_PLUGIN_PATH), lists the
// plug-ins, renders one of them on a PFM image.
//   ofxtesthost list
//   ofxtesthost render <pluginId> <in.pfm> <out.pfm> [frame] [name=value ...]
#include <chrono>
#include <vector>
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
  if (!strcmp(argv[1], "params") && argc > 2) {      // params <pluginId>: name type default min max options
    OFX::Host::ImageEffect::ImageEffectPlugin* plugin = cache.getPluginById(argv[2]);
    if (!plugin) { fprintf(stderr, "plugin %s not found\n", argv[2]); return 1; }
    // the in-context descriptor holds the params
    OFX::Host::ImageEffect::Descriptor* d = plugin->getContext(kOfxImageEffectContextFilter);
    if (!d) { fprintf(stderr, "no filter context\n"); return 1; }
    for (auto& kv : d->getParams()) {
      OFX::Host::Param::Descriptor* pd = kv.second;
      const std::string type = pd->getType();
      OFX::Host::Property::Set& P = pd->getProperties();
      if (type == kOfxParamTypeDouble)
        printf("%s double %g %g %g 0\n", kv.first.c_str(), P.getDoubleProperty(kOfxParamPropDefault),
               P.getDoubleProperty(kOfxParamPropMin), P.getDoubleProperty(kOfxParamPropMax));
      else if (type == kOfxParamTypeInteger)
        printf("%s int %d %d %d 0\n", kv.first.c_str(), P.getIntProperty(kOfxParamPropDefault),
               P.getIntProperty(kOfxParamPropMin), P.getIntProperty(kOfxParamPropMax));
      else if (type == kOfxParamTypeBoolean)
        printf("%s bool %d 0 1 0\n", kv.first.c_str(), P.getIntProperty(kOfxParamPropDefault));
      else if (type == kOfxParamTypeChoice)
        printf("%s choice %d 0 %d %d\n", kv.first.c_str(), P.getIntProperty(kOfxParamPropDefault),
               P.getDimension(kOfxParamPropChoiceOption) - 1, P.getDimension(kOfxParamPropChoiceOption));
      else
        printf("%s %s 0 0 0 0\n", kv.first.c_str(), type.c_str());
    }
    return 0;
  }
  if (strcmp(argv[1], "render") || argc < 5) return 2;
  if (!readPFM(argv[3])) { fprintf(stderr, "cannot read %s\n", argv[3]); return 1; }
  double frame = argc > 5 ? atof(argv[5]) : 0.0;
  // name=value sets a parameter; !name=value also tells the plug-in the user changed it
  // (instance changed action), like picking a menu entry in the host UI
  std::vector<std::string> userEdits;
  for (int i = 6; i < argc; i++) {
    std::string a(argv[i]); size_t e = a.find('=');
    bool edit = a[0] == '!';
    std::string name = a.substr(edit ? 1 : 0, e - (edit ? 1 : 0));
    g_paramOverrides[name] = atof(a.substr(e + 1).c_str());
    if (edit) userEdits.push_back(name);
  }
  OFX::Host::ImageEffect::ImageEffectPlugin* plugin = cache.getPluginById(argv[2]);
  if (!plugin) { fprintf(stderr, "plugin %s not found\n", argv[2]); return 1; }
  std::unique_ptr<OFX::Host::ImageEffect::Instance> inst(plugin->createInstance(kOfxImageEffectContextFilter, NULL));
  if (!inst) { fprintf(stderr, "createInstance failed\n"); return 1; }
  OfxStatus st = inst->createInstanceAction();
  if (st != kOfxStatOK && st != kOfxStatReplyDefault) { fprintf(stderr, "createInstanceAction %d\n", st); return 1; }
  if (!inst->getClipPreferences()) { fprintf(stderr, "clip prefs failed\n"); return 1; }
  OfxPointD rs = {1.0, 1.0};
  for (const std::string& name : userEdits) {
    inst->beginInstanceChangedAction(kOfxChangeUserEdited);
    inst->paramInstanceChangedAction(name, kOfxChangeUserEdited, frame, rs);
    inst->endInstanceChangedAction(kOfxChangeUserEdited);
  }
  // DF_DUMP_PARAMS=1: print every parameter value after the edits (to check presets)
  if (getenv("DF_DUMP_PARAMS"))
    for (auto& kv : g_paramOverrides) printf("PARAM %s %g\n", kv.first.c_str(), kv.second);
  OfxRectI rw = {0, 0, TestImageStore::w, TestImageStore::h};
  OfxRectD roi = {0, 0, (double)TestImageStore::w, (double)TestImageStore::h};
  // DF_BENCH_FRAMES=N renders N frames (frame, frame+1, ...) and prints the timing
  int nb = getenv("DF_BENCH_FRAMES") ? atoi(getenv("DF_BENCH_FRAMES")) : 1;
  if (nb < 1) nb = 1;
  double first = 0, rest = 0;
  // DF_BENCH_VARY=name:step changes one parameter every frame (like dragging a slider)
  std::string vary; double vstep = 0, v0 = 0;
  if (getenv("DF_BENCH_VARY")) {
    std::string a(getenv("DF_BENCH_VARY")); size_t c = a.find(':');
    vary = a.substr(0, c); vstep = atof(a.substr(c + 1).c_str());
    v0 = g_paramOverrides.count(vary) ? g_paramOverrides[vary] : 0.0;
  }
  for (int k = 0; k < nb; k++) {
    double fr = vary.empty() ? frame + k : frame;
    if (!vary.empty()) g_paramOverrides[vary] = v0 + vstep * k;
    auto t0 = std::chrono::steady_clock::now();
    inst->beginRenderAction(fr, fr, 1.0, false, rs, true, false);
    std::map<OFX::Host::ImageEffect::ClipInstance*, OfxRectD> rois;
    inst->getRegionOfInterestAction(fr, rs, roi, rois);
    st = inst->renderAction(fr, kOfxImageFieldBoth, rw, rs, true, false, false);
    if (st != kOfxStatOK) { fprintf(stderr, "render failed %d\n", st); return 1; }
    inst->endRenderAction(fr, fr, 1.0, false, rs, true, false);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (k == 0) first = ms; else rest += ms;
  }
  if (nb > 1) printf("BENCH first %.1f ms, then %.1f ms/frame\n", first, rest / (nb - 1));
  MyClipInstance* out = dynamic_cast<MyClipInstance*>(inst->getClip("Output"));
  const float* d = out->getOutputImage()->data();
  FILE* f = fopen(argv[4], "wb");
  fprintf(f, "PF\n%d %d\n-1.0\n", TestImageStore::w, TestImageStore::h);
  size_t n = (size_t)TestImageStore::w * TestImageStore::h;
  for (size_t i = 0; i < n; i++) fwrite(d + i * 4, 4, 3, f);
  fclose(f);
  return 0;
}
