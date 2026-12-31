#include <cassert>
#include <vector>
#include "MShush.cpp"
struct Memory:IBStream{
 Room state{};
 tresult PLUGIN_API queryInterface(const TUID,void**)override{return kNoInterface;}
 uint32 PLUGIN_API addRef()override{return 1;}
 uint32 PLUGIN_API release()override{return 1;}
 tresult PLUGIN_API read(void* dest,int32 n,int32* amount)override{
  if(n!=sizeof(Room))return kResultFalse;
  memcpy(dest,&state,n);*amount=n;return kResultOk;
 }
 tresult PLUGIN_API write(void* src,int32 n,int32* amount)override{
  if(n!=sizeof(Room))return kResultFalse;
  memcpy(&state,src,n);*amount=n;return kResultOk;
 }
 tresult PLUGIN_API seek(int64,int32,int64*)override{return kNotImplemented;}
 tresult PLUGIN_API tell(int64*)override{return kNotImplemented;}
};
using Samples=vector<float>;
struct Host{
 IComponent* component{};
 IAudioProcessor* processor{};
 IEditController* control{};
 Host(IPluginFactory* f,int rate){
  PClassInfo info{};
  assert(f->getClassInfo(0,&info)==0);
  assert(f->createInstance(info.cid,IComponent_iid,(void**)&component)==0);
  assert(component->initialize(nullptr)==0);
  assert(component->queryInterface(IAudioProcessor_iid,(void**)&processor)==0);
  assert(component->queryInterface(IEditController_iid,(void**)&control)==0);
  assert(processor->getLatencySamples()==512);
  auto view=control->createView("editor");
  ViewRect rect{};
  assert(view&&view->getSize(&rect)==0&&rect.right==728);
  view->release();
  ProcessSetup s{kRealtime,kSample32,1024,double(rate)};
  assert(processor->setupProcessing(s)==0);
  component->setActive(true);
  processor->setProcessing(true);
 }
 ~Host(){
  processor->setProcessing(false);
  component->setActive(false);
  component->terminate();
  processor->release();control->release();component->release();
 }
 Samples run(Samples x,int block=257){
  float temp[1024];
  for(size_t pos=0;pos<x.size();pos+=block){
   int n=min(size_t(block),x.size()-pos);
   float* channels[]={x.data()+pos,temp};
   copy_n(channels[0],n,temp);
   AudioBusBuffers bus;
   bus.numChannels=2;bus.channelBuffers32=channels;
   ProcessData d;d.numInputs=d.numOutputs=1;d.inputs=d.outputs=&bus;d.numSamples=n;
   assert(processor->process(d)==0);
   for(int j=0;j<n;j++)assert(isfinite(temp[j])&&temp[j]==channels[0][j]);
  }
  return x;
 }
 void learn(const Samples& x){
  control->setParamNormalized(2,1);run(x);
  control->setParamNormalized(2,0);run(Samples(1024));
 }
};
double db(const Samples& x,int start,int end){
 double power=0;
 for(int i=start;i<end;i++)power+=x[i]*x[i];
 return 10*log10(power/(end-start)+1e-20);
}
int main(){
 setbuf(stdout,nullptr);
 auto dll=LoadLibraryA("MShush.vst3");
 assert(dll);
 auto factory=((IPluginFactory*(*)())GetProcAddress(dll,"GetPluginFactory"))();
 assert(factory&&factory->countClasses()==1);
 for(int rate:{44100,48000,96000}){
  Host h(factory,rate);
  Samples noise(2*rate+512);
  for(int hz:{50,60}){
   for(int i=0;i<int(noise.size());i++)noise[i]=.003*sin(2*pi*hz*i/rate)+.001*(rand()/double(RAND_MAX)-.5);
   h.learn(noise);
   Memory saved;
   assert(h.component->getState(&saved)==0&&saved.state.mains==hz);
   h.learn(Samples(noise.size()));
   Memory again;
   assert(h.component->getState(&again)==0&&again.state.mains==hz);
   Host other(factory,rate);
   assert(other.component->setState(&saved)==0);
   auto a=other.run(noise,64);
   h.component->setActive(false);h.component->setActive(true);auto b=h.run(noise,1024);
   assert(db(a,rate,2*rate)<db(noise,rate,2*rate)-10);
   for(int j=rate;j<2*rate;j++)assert(abs(a[j]-b[j])<1e-6);
   printf("%d Hz : %d Hz hum reduction %.1f dB\n",rate,hz,db(noise,rate,2*rate)-db(a,rate,2*rate));
  }
 }
 {

  Host drift(factory,48000);
  Samples noise(6*48000);
  for(float& v:noise)v=.001f*(rand()/double(RAND_MAX)-.5);
  drift.control->setParamNormalized(AutoLearn,1);
  drift.learn(noise);
  Memory first,second,third;
  drift.component->getState(&first);
  for(float& v:noise)v*=2;
  drift.run(noise);
  drift.component->getState(&second);
  auto power=[](const Room& r){return accumulate(r.bins.begin(),r.bins.end(),0.f);};
  printf("Room adaptation %.2f dB\n",10*log10(power(second.state)/power(first.state)));
  assert(power(second.state)>2*power(first.state));
  drift.control->setParamNormalized(Freeze,1);
  drift.run(noise);
  drift.component->getState(&third);
  assert(third.state.bins==second.state.bins);
  for(int live=0;live<=1;live++){
   Host soft(factory,48000);
   soft.control->setParamNormalized(Live,live);
   Samples vowel(98000);
   for(int j=0;j<98000;j++)vowel[j]=.0025*sin(2*pi*110*j/48000)+.001*sin(2*pi*220*j/48000);
   soft.control->setParamNormalized(AutoLearn,1);
   soft.run(vowel);
   Memory result;
   soft.component->getState(&result);
   printf("Soft vowel saved as profile %d\n",result.state.rate!=0);
   assert(result.state.rate==0);
  }
  Host reference(factory,48000);
  reference.learn(noise);
  for(float hz:{85.f,110.f,150.f,220.f}){
   Samples tone(96000);
   for(int i=0;i<96000;i++)tone[i]=.004*sin(2*pi*hz*i/48000);
   auto out=reference.run(tone);
   printf("soft tone %.0fHz change %.2f dB\n",hz,db(out,24512,72512)-db(tone,24000,72000));
  }

 }
 factory->release();FreeLibrary(dll);
}



