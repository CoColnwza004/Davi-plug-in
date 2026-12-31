#include "ofxCore.h"
#include "ofxImageEffect.h"
#include "ofxhPropertySuite.h"
#include "ofxhClip.h"
#include "ofxhParam.h"
#include "ofxhImageEffect.h"
#include "hostDemoHostDescriptor.h"
#include "hostDemoEffectInstance.h"
#include "hostDemoClipInstance.h"
#include "host_metal.h"

namespace MyHost {
  int TestImageStore::w = 0, TestImageStore::h = 0;
  std::vector<float> TestImageStore::rgba;

  MyImage::MyImage(MyClipInstance& clip, OfxTime, bool isOutput) : OFX::Host::ImageEffect::Image(clip) {
    const int W = TestImageStore::w, H = TestImageStore::h;
    if (isOutput) _data.assign((size_t)W * H * 4, -1.0f); else _data = TestImageStore::rgba;
    setDoubleProperty(kOfxImageEffectPropRenderScale, 1.0, 0);
    setDoubleProperty(kOfxImageEffectPropRenderScale, 1.0, 1);
    if (hostMetalQueue()) _gpu = hostMetalBuffer(_data.data(), _data.size() * sizeof(float));
    setPointerProperty(kOfxImagePropData, _gpu ? _gpu : (void*)_data.data());
    int r[4] = {0, 0, W, H};
    for (int i = 0; i < 4; i++) { setIntProperty(kOfxImagePropBounds, r[i], i); setIntProperty(kOfxImagePropRegionOfDefinition, r[i], i); }
    setIntProperty(kOfxImagePropRowBytes, W * 4 * (int)sizeof(float));
    setStringProperty(kOfxImageEffectPropPixelDepth, kOfxBitDepthFloat);
    setStringProperty(kOfxImageEffectPropComponents, kOfxImageComponentRGBA);
  }

  MyImage::~MyImage() { hostMetalFree(_gpu); }
  float* MyImage::data() {
    if (_gpu) hostMetalRead(_gpu, _data.data(), _data.size() * sizeof(float));
    return _data.data();
  }

  MyClipInstance::MyClipInstance(MyEffectInstance* effect, OFX::Host::ImageEffect::ClipDescriptor* desc)
    : OFX::Host::ImageEffect::ClipInstance(effect, *desc), _effect(effect), _name(desc->getName()), _outputImage(NULL) {}
  MyClipInstance::~MyClipInstance() { if (_outputImage) _outputImage->releaseReference(); }

  const std::string& MyClipInstance::getUnmappedBitDepth() const { static const std::string v(kOfxBitDepthFloat); return v; }
  const std::string& MyClipInstance::getUnmappedComponents() const { static const std::string v(kOfxImageComponentRGBA); return v; }
  const std::string& MyClipInstance::getPremult() const { static const std::string v(kOfxImageUnPreMultiplied); return v; }
  const std::string& MyClipInstance::getFieldOrder() const { static const std::string v(kOfxImageFieldNone); return v; }

  OfxRectD MyClipInstance::getRegionOfDefinition(OfxTime) const {
    OfxRectD v; v.x1 = v.y1 = 0; v.x2 = TestImageStore::w; v.y2 = TestImageStore::h; return v;
  }
  OFX::Host::ImageEffect::Image* MyClipInstance::getImage(OfxTime time, const OfxRectD*) {
    if (_name == "Output") {
      if (!_outputImage) _outputImage = new MyImage(*this, time, true);
      _outputImage->addReference();
      return _outputImage;
    }
    return new MyImage(*this, time, false);
  }
}
