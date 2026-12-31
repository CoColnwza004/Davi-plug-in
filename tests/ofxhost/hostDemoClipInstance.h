// DaviFilm test host: float RGBA clips backed by PFM files (replaces the SDK demo clip)
#ifndef HOST_DEMO_CLIP_INSTANCE_H
#define HOST_DEMO_CLIP_INSTANCE_H
#include <string>
#include <vector>
#define OFXHOSTDEMOCLIPLENGTH 1.0
namespace MyHost {
  class MyClipInstance;
  struct TestImageStore {                       // global test input
    static int w, h;
    static std::vector<float> rgba;             // bottom-up rows, like OFX / PFM
  };
  class MyImage : public OFX::Host::ImageEffect::Image {
  protected:
    std::vector<float> _data;
    void* _gpu = nullptr;                       // Metal mode: the image is this GPU buffer (host_metal.h)
  public:
    explicit MyImage(MyClipInstance& clip, OfxTime t, bool isOutput);
    virtual ~MyImage();
    float* data();
  };
  class MyClipInstance : public OFX::Host::ImageEffect::ClipInstance {
  protected:
    MyEffectInstance* _effect;
    std::string _name;
    MyImage* _outputImage;
  public:
    MyClipInstance(MyEffectInstance* effect, OFX::Host::ImageEffect::ClipDescriptor* desc);
    virtual ~MyClipInstance();
    MyImage* getOutputImage() { return _outputImage; }
    const std::string& getUnmappedBitDepth() const;
    virtual const std::string& getUnmappedComponents() const;
    virtual const std::string& getPremult() const;
    virtual double getAspectRatio() const { return 1.0; }
    virtual double getFrameRate() const { return 24.0; }
    virtual void getFrameRange(double& s, double& e) const { s = 0; e = 100; }
    virtual const std::string& getFieldOrder() const;
    virtual bool getConnected() const { return true; }
    virtual double getUnmappedFrameRate() const { return 24.0; }
    virtual void getUnmappedFrameRange(double& s, double& e) const { s = 0; e = 100; }
    virtual bool getContinuousSamples() const { return false; }
    virtual OFX::Host::ImageEffect::Image* getImage(OfxTime time, const OfxRectD* optionalBounds);
    virtual OfxRectD getRegionOfDefinition(OfxTime time) const;
  };
}
#endif
