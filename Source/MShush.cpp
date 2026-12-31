#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#include "RoomDSP51.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/gui/iplugview.h"
using namespace Steinberg;
using namespace Steinberg::Vst;
constexpr TUID cid=INLINE_UID(0x964E788A,0x71964D46,0xA4E237BC,0xD93EF831);
template<class T> void title(T* dest,const char* text){
 while(*text)*dest++=*text++;
 *dest=0;
}
#define MATCH(T) if(!memcmp(iid,T##_iid,16))*out=static_cast<T*>(this)
#define COUNT(T) atomic<uint32> refs{1}; uint32 PLUGIN_API addRef() override{return ++refs;} uint32 PLUGIN_API release() override{auto n=--refs;if(!n)delete this;return n;}
struct Clean final:IComponent,IAudioProcessor,IEditController{
 COUNT(Clean)
 Processor dsp;
 double rate=48000;
 SpeakerArrangement layout=SpeakerArr::kStereo;
 IComponentHandler* handler=nullptr;
 ~Clean(){if(handler)handler->release();}
 tresult PLUGIN_API queryInterface(const TUID iid,void** out)override{
  if(!out)return kInvalidArgument;
  *out=nullptr;
  MATCH(IComponent);else MATCH(IAudioProcessor);else MATCH(IEditController);
  else if(!memcmp(iid,FUnknown_iid,16)||!memcmp(iid,IPluginBase_iid,16))*out=static_cast<IComponent*>(this);
  if(!*out)return kNoInterface;
  addRef();return kResultOk;
 }
 tresult PLUGIN_API initialize(FUnknown*)override{dsp.reset(rate);return kResultOk;}
 tresult PLUGIN_API terminate()override{return setComponentHandler(nullptr);}
 tresult PLUGIN_API getControllerClassId(TUID)override{return kResultFalse;}
 tresult PLUGIN_API setIoMode(IoMode)override{return kResultOk;}
 int32 PLUGIN_API getBusCount(MediaType type,BusDirection)override{return type==kAudio?1:0;}
 tresult PLUGIN_API getBusInfo(MediaType type,BusDirection dir,int32 i,BusInfo& b)override{
  if(type!=kAudio||i)return kInvalidArgument;
  b={};b.mediaType=type;b.direction=dir;b.channelCount=layout==SpeakerArr::kMono?1:2;
  title(b.name,dir==kInput?"Mic":"Clean");b.busType=kMain;b.flags=BusInfo::kDefaultActive;
  return kResultOk;
 }
 tresult PLUGIN_API getRoutingInfo(RoutingInfo&,RoutingInfo&)override{return kNotImplemented;}
 tresult PLUGIN_API activateBus(MediaType t,BusDirection,int32 i,TBool)override{return t==kAudio&&!i?kResultOk:kInvalidArgument;}
 tresult PLUGIN_API setActive(TBool on)override{if(on)dsp.reset(rate);return kResultOk;}
 tresult PLUGIN_API setState(IBStream* stream)override{
  Room r{};int32 n=0;
  if(!stream||stream->read(&r,sizeof r,&n)!=kResultOk||n!=sizeof r||!r.valid())return kResultFalse;
  while(dsp.busy.test_and_set()){}
  dsp.shared=r;
  for(int i=0;i<Count;i++)dsp.param[i]=(i==Learn||i==Listen)?0:r.controls[i];
  dsp.restore=true;
  dsp.activity=r.rate?Ready:Waiting;
  dsp.busy.clear();
  return kResultOk;
 }
 tresult PLUGIN_API getState(IBStream* stream)override{
  if(!stream)return kInvalidArgument;
  while(dsp.busy.test_and_set()){}
  Room r=dsp.shared;
  dsp.busy.clear();
  for(int i=0;i<Count;i++)r.controls[i]=(i==Learn||i==Listen)?0:dsp.param[i].load();
  int32 n=0;
  return stream->write(&r,sizeof r,&n)==kResultOk&&n==sizeof r?kResultOk:kResultFalse;
 }
 tresult PLUGIN_API setBusArrangements(SpeakerArrangement* in,int32 ni,SpeakerArrangement* out,int32 no)override{
  if(ni!=1||no!=1||!in||!out||*in!=*out||(*in!=SpeakerArr::kMono&&*in!=SpeakerArr::kStereo))return kResultFalse;
  layout=*in;return kResultOk;
 }
 tresult PLUGIN_API getBusArrangement(BusDirection,int32 i,SpeakerArrangement& a)override{a=layout;return i?kInvalidArgument:kResultOk;}
 tresult PLUGIN_API canProcessSampleSize(int32 size)override{return size==kSample32?kResultOk:kResultFalse;}
 uint32 PLUGIN_API getLatencySamples()override{return dsp.latency();}
 tresult PLUGIN_API setupProcessing(ProcessSetup& s)override{
  if(s.symbolicSampleSize!=kSample32||!(s.sampleRate>=8000&&s.sampleRate<=384000))return kResultFalse;
  dsp.reset(rate=s.sampleRate);return kResultOk;
 }
 tresult PLUGIN_API setProcessing(TBool)override{return kResultOk;}
 tresult PLUGIN_API process(ProcessData& data)override{
  auto changes=data.inputParameterChanges;
  if(changes)for(int i=0;i<changes->getParameterCount();i++){
   auto queue=changes->getParameterData(i);
   int32 offset=0;double v=0;
   if(queue&&queue->getPointCount()&&queue->getPoint(queue->getPointCount()-1,offset,v)==kResultOk)
    setParamNormalized(queue->getParameterId(),v);
  }
  if(!data.numSamples||!data.numInputs||!data.numOutputs)return kResultOk;
  auto& src=data.inputs[0];auto& dst=data.outputs[0];
  if(src.numChannels<1||dst.numChannels<1||!src.channelBuffers32||!dst.channelBuffers32)return kResultFalse;
  float* in[]={src.channelBuffers32[0],src.channelBuffers32[src.numChannels>1?1:0]};
  float* out[]={dst.channelBuffers32[0],dst.channelBuffers32[dst.numChannels>1?1:0]};
  dsp.process(in,out,data.numSamples);
  dst.silenceFlags=0;
  return kResultOk;
 }
 uint32 PLUGIN_API getTailSamples()override{return dsp.latency()+uint32(rate*.5);}
 tresult PLUGIN_API setComponentState(IBStream* s)override{return setState(s);}
 int32 PLUGIN_API getParameterCount()override{return Count;}
 tresult PLUGIN_API getParameterInfo(int32 i,ParameterInfo& p)override{
  if(i<0||i>=Count)return kInvalidArgument;
  const char* names[]={"Reduce","Profile","Learn room","Bypass","Protect","Auto Learn","Freeze","Noise only","Low latency"};
  p={};p.id=i;title(p.title,names[i]);title(p.shortTitle,names[i]);
  if(i<2)title(p.units,"dB");
  if(i==Protect)title(p.units,"%");
  p.stepCount=i<2||i==Protect?0:1;
  p.defaultNormalizedValue=defaults[i];
  p.flags=(i==Learn||i==Live||i==Listen)?0:ParameterInfo::kCanAutomate;
  if(i==Bypass)p.flags|=ParameterInfo::kIsBypass;
  return kResultOk;
 }
 tresult PLUGIN_API getParamStringByValue(ParamID i,double v,String128 out)override{
  if(i>=Count)return kInvalidArgument;
  char txt[32];snprintf(txt,sizeof txt,"%.1f",normalizedParamToPlain(i,v));
  title(out,i<2||i==Protect?txt:(v>=.5?"On":"Off"));return kResultOk;
 }
 tresult PLUGIN_API getParamValueByString(ParamID i,TChar* str,double& v)override{
  if(!str||i>=Count)return kInvalidArgument;
  char buf[64]{};
  for(int j=0;j<63&&str[j];j++)buf[j]=char(str[j]);
  if(i>=2&&i!=Protect){v=(!strcmp(buf,"On")||!strcmp(buf,"1"));return kResultOk;}
  char* end;double number=strtod(buf,&end);
  if(end==buf||!isfinite(number))return kResultFalse;
  v=plainParamToNormalized(i,number);return kResultOk;
 }
 double PLUGIN_API normalizedParamToPlain(ParamID i,double v)override{
  if(i==Protect)return 100*v;
  return i==Reduce?v*16:i==Profile?v*24-12:v;
 }
 double PLUGIN_API plainParamToNormalized(ParamID i,double v)override{
  if(i==Protect)return clamp(v/100.,0.,1.);
  return clamp(i==Reduce?v/16:i==Profile?(v+12)/24:v,0.,1.);
 }
 double PLUGIN_API getParamNormalized(ParamID i)override{
  return i<Count?dsp.param[i].load():0.;
 }
 tresult PLUGIN_API setParamNormalized(ParamID i,double v)override{
  if(i>=Count||!isfinite(v))return kInvalidArgument;
  dsp.set(i,float(clamp(v,0.,1.)));
  return kResultOk;
 }
 tresult PLUGIN_API setComponentHandler(IComponentHandler* h)override{
  if(h)h->addRef();
  if(handler)handler->release();
  handler=h;return kResultOk;
 }
 IPlugView* PLUGIN_API createView(FIDString type)override;
};
#include "MShushPanel.h"
IPlugView* Clean::createView(FIDString type){return type&&!strcmp(type,"editor")?new Panel(*this):nullptr;}
struct Factory final:IPluginFactory2{
 tresult PLUGIN_API queryInterface(const TUID iid,void** out)override{
  if(!out)return kInvalidArgument;
  *out=nullptr;
  MATCH(IPluginFactory);else MATCH(IPluginFactory2);else MATCH(FUnknown);
  return *out?kResultOk:kNoInterface;
 }
 uint32 PLUGIN_API addRef()override{return 1;}
 uint32 PLUGIN_API release()override{return 1;}
 tresult PLUGIN_API getFactoryInfo(PFactoryInfo* p)override{
  if(!p)return kInvalidArgument;
  *p=PFactoryInfo("BB Audio","","",0);return kResultOk;
 }
 int32 PLUGIN_API countClasses()override{return 1;}
 tresult PLUGIN_API getClassInfo(int32 i,PClassInfo* p)override{
  if(i||!p)return kInvalidArgument;
  *p=PClassInfo(cid,PClassInfo::kManyInstances,kVstAudioEffectClass,"MShush");return kResultOk;
 }
 tresult PLUGIN_API getClassInfo2(int32 i,PClassInfo2* p)override{
  if(i||!p)return kInvalidArgument;
  *p=PClassInfo2(cid,PClassInfo::kManyInstances,kVstAudioEffectClass,"MShush",0,"Fx|Restoration","BB Audio","1.0.0",kVstVersionString);return kResultOk;
 }
 tresult PLUGIN_API createInstance(FIDString id,FIDString iid,void** out)override{
  if(!out||!id||!iid)return kInvalidArgument;
  *out=nullptr;if(memcmp(cid,id,16))return kNoInterface;
  auto obj=new(nothrow) Clean();
  if(!obj)return kOutOfMemory;
  auto result=obj->queryInterface(iid,out);obj->release();return result;
 }
};
extern "C" __declspec(dllexport) IPluginFactory* GetPluginFactory(){static Factory f;return &f;}
extern "C" __declspec(dllexport) bool InitDll(){return true;}
extern "C" __declspec(dllexport) bool ExitDll(){return true;}


