// Parameter instances with real values: descriptor default, overridable by name (replaces SDK demo params).
// set() from the plug-in (e.g. a look preset filling in other parameters) stores the new value.
#include <map>
#include <string>
#include "ofxCore.h"
#include "ofxImageEffect.h"
#include "ofxhPropertySuite.h"
#include "ofxhClip.h"
#include "ofxhParam.h"
#include "ofxhImageEffect.h"
#include "hostDemoHostDescriptor.h"
#include "hostDemoEffectInstance.h"
#include "hostDemoParamInstance.h"

std::map<std::string, double> g_paramOverrides;

namespace MyHost {
  static bool ov(OFX::Host::Param::Descriptor& d, double& v) {
    auto it = g_paramOverrides.find(d.getName());
    if (it == g_paramOverrides.end()) return false;
    v = it->second; return true;
  }
  MyIntegerInstance::MyIntegerInstance(MyEffectInstance* e, const std::string&, OFX::Host::Param::Descriptor& d)
    : OFX::Host::Param::IntegerInstance(d, e), _effect(e), _descriptor(d) {}
  OfxStatus MyIntegerInstance::get(int& v) { double o; v = ov(_descriptor, o) ? (int)o : _descriptor.getProperties().getIntProperty(kOfxParamPropDefault); return kOfxStatOK; }
  OfxStatus MyIntegerInstance::get(OfxTime, int& v) { return get(v); }
  OfxStatus MyIntegerInstance::set(int v) { g_paramOverrides[_descriptor.getName()] = v; return kOfxStatOK; }
  OfxStatus MyIntegerInstance::set(OfxTime, int v) { return set(v); }

  MyDoubleInstance::MyDoubleInstance(MyEffectInstance* e, const std::string&, OFX::Host::Param::Descriptor& d)
    : OFX::Host::Param::DoubleInstance(d, e), _effect(e), _descriptor(d) {}
  OfxStatus MyDoubleInstance::get(double& v) { if (!ov(_descriptor, v)) v = _descriptor.getProperties().getDoubleProperty(kOfxParamPropDefault); return kOfxStatOK; }
  OfxStatus MyDoubleInstance::get(OfxTime, double& v) { return get(v); }
  OfxStatus MyDoubleInstance::set(double v) { g_paramOverrides[_descriptor.getName()] = v; return kOfxStatOK; }
  OfxStatus MyDoubleInstance::set(OfxTime, double v) { return set(v); }
  OfxStatus MyDoubleInstance::derive(OfxTime, double& v) { v = 0; return kOfxStatOK; }
  OfxStatus MyDoubleInstance::integrate(OfxTime, OfxTime, double& v) { v = 0; return kOfxStatOK; }

  MyBooleanInstance::MyBooleanInstance(MyEffectInstance* e, const std::string&, OFX::Host::Param::Descriptor& d)
    : OFX::Host::Param::BooleanInstance(d, e), _effect(e), _descriptor(d) {}
  OfxStatus MyBooleanInstance::get(bool& v) { double o; v = ov(_descriptor, o) ? (o != 0) : _descriptor.getProperties().getIntProperty(kOfxParamPropDefault) != 0; return kOfxStatOK; }
  OfxStatus MyBooleanInstance::get(OfxTime, bool& v) { return get(v); }
  OfxStatus MyBooleanInstance::set(bool v) { g_paramOverrides[_descriptor.getName()] = v ? 1.0 : 0.0; return kOfxStatOK; }
  OfxStatus MyBooleanInstance::set(OfxTime, bool v) { return set(v); }

  MyChoiceInstance::MyChoiceInstance(MyEffectInstance* e, const std::string&, OFX::Host::Param::Descriptor& d)
    : OFX::Host::Param::ChoiceInstance(d, e), _effect(e), _descriptor(d) {}
  OfxStatus MyChoiceInstance::get(int& v) { double o; v = ov(_descriptor, o) ? (int)o : _descriptor.getProperties().getIntProperty(kOfxParamPropDefault); return kOfxStatOK; }
  OfxStatus MyChoiceInstance::get(OfxTime, int& v) { return get(v); }
  OfxStatus MyChoiceInstance::set(int v) { g_paramOverrides[_descriptor.getName()] = v; return kOfxStatOK; }
  OfxStatus MyChoiceInstance::set(OfxTime, int v) { return set(v); }
}
