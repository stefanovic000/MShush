#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <numeric>
using namespace std;

constexpr int N=512, K=N/2+1;
constexpr double pi=3.141592653589793;
using Curve=array<float,K>;
using Signal=array<float,N>;
using Spectrum=array<complex<float>,N>;

enum Control { Reduce, Profile, Learn, Bypass, Protect, AutoLearn, Freeze, Listen, Live, Count };
constexpr array<float,Count> defaults={.75f,.60f,0,0,.80f,0,0,0,0};
enum Activity { Waiting, Measuring, Ready, NoSignal, Retry, Updating, Holding, Fixed, Canceled };
struct Room {
    uint32_t format=0x42424e35;
    float rate=0, mains=0;
    Curve bins{};
    array<float,Count> controls=defaults;
    bool valid() const {
        if(format!=0x42424e35 || !(rate==0 || (rate>=8000 && rate<=384000))) return false;
        if(mains!=0 && mains!=50 && mains!=60) return false;
        for(float x:bins) if(!(x>=0 && x<1e12f)) return false;
        for(float x:controls) if(!(x>=0 && x<=1)) return false;
        return true;
    }
};

struct Transform {
    Signal window{};
    Spectrum roots{};
    int size=N;
    void prepare(int length){
        size=length;
        for(int i=0;i<size;i++){
            window[i]=sin(pi*(i+.5)/size);
            roots[i]=polar(1.f,float(-2*pi*i/size));
        }
    }
    void fft(Spectrum& x,bool inverse=false) const {
        for(int i=1,j=0;i<size;i++){
            int bit=size/2;
            while(j&bit){j^=bit;bit>>=1;}
            j^=bit;
            if(i<j) swap(x[i],x[j]);
        }
        for(int length=2;length<=size;length*=2){
            for(int base=0;base<size;base+=length){
                for(int j=0;j<length/2;j++){
                    auto w=roots[j*size/length];
                    auto a=x[base+j], b=x[base+j+length/2]*(inverse?conj(w):w);
                    x[base+j]=a+b;
                    x[base+j+length/2]=a-b;
                }
            }
        }
    }
};

struct Notch {
    float x1=0,x2=0,y1=0,y2=0;
    float tick(float x,float c,float a){
        float y=(x-2*c*x1+x2+2*c*y1-(1-a)*y2)/(1+a);
        x2=x1; x1=x; y2=y1; y1=abs(y)<1e-24f?0:y;
        return y1;
    }
};

// All measurements use short power averages. Only the spectrum is persisted.
struct Segment {
    Curve power{};
    float level=0,peak=0;
    bool tonal=false;
    int frames=0;
    void add(const Curve& frame,int bins,int size){
        float total=0;
        for(int k=0;k<bins;k++){
            total+=frame[k];
            power[k]+=frame[k];
        }
        total*=4.f/(size*size);
        level+=total;
        peak=max(peak,total);
        frames++;
    }
    void finish(){
        float scale=1.f/max(1,frames);
        level*=scale;
        for(float& x:power) x*=scale;
    }
    bool usable() const {
        return !tonal && level>1e-12f && level<.00016f && peak<level*7.f;
    }
};

// Examine the vocal pitch range on a decimated signal. A 100 ms span
// resolves low notes that share a short FFT bin with electrical hum.
struct PitchGuard {
    array<float,550> samples{};
    array<double,54> coeff{};
    int count=0,skip=0,stride=1;
    float sum=0;
    void reset(){
        count=skip=0;
        sum=0;
    }
    void prepare(float rate){
        reset();
        stride=max(1,int(rate/4000));
        for(int i=0;i<int(coeff.size());i++)
            coeff[i]=2*cos(2*pi*(80+10*i)*stride/rate);
    }
    void push(float sample){
        sum+=sample;
        if(++skip==stride){
            if(count<int(samples.size())) samples[count++]=sum/stride;
            skip=0;
            sum=0;
        }
    }
    bool pitched(float level) const {
        if(level<1e-12f || count<300)return false;
        for(double c:coeff){
            double prev=0,older=0;
            for(int i=0;i<count;i++){
                double next=samples[i]+c*prev-older;
                older=prev;
                prev=next;
            }
            double coherent=2*(prev*prev+older*older-c*prev*older)/(count*count);
            if(coherent>level*.11)return true;
        }
        return false;
    }
};

struct Processor {
    PitchGuard guard;
    array<atomic<float>,Count> param{};
    atomic<int> activity{Waiting},progress{0};
    atomic<float> sampleRate{48000},reduction{0},detected{0};
    array<atomic<float>,K> meter{},residual{};
    atomic<unsigned> trigger{0};
    atomic<bool> restore{false};
    atomic_flag busy=ATOMIC_FLAG_INIT;
    Room shared{},active{};
    bool dirty=false;
    unsigned seen=0;
    Transform transform;
    int size=N,hop=N/4,bins=K,pos=0;
    float rate=48000,cosine=1,alpha=0;
    Signal input[2]{},output[2]{},dry[2]{};
    Spectrum spectrum[2];
    Notch hum[2];
    Curve floorPower{},gain{};
    Curve smoothed{};
    float locallyAveraged=0;
    float listenMix=0,bypassMix=0;
    array<Segment,20> history{};
    Segment block{};
    int segmentCount=0,segmentSamples=0,stable=0,hold=0;
    bool manual=false;
    float lastLevel=0;
    array<complex<double>,2> oscillator{},step{};
    complex<double> tones[2][2]{};
    double energy=0;
    int energyCount=0;

    Processor(){
        for(int i=0;i<Count;i++) param[i]=defaults[i];
        for(int i=0;i<K;i++){meter[i]=0;residual[i]=0;}
        reset(48000);
    }
    bool enabled(int id) const {return param[id].load()>=.5f;}
    int latency() const {return enabled(Live)?N/2:N;}
    void set(int id,float value){
        float old=param[id].exchange(value);
        if(id==Learn && old<.5f && value>=.5f) trigger++;
    }
    void selectRoom(const Room& room){
        active=room;
        detected=room.mains;
        for(auto& f:hum) f={};
        cosine=cos(2*pi*room.mains/rate);
        alpha=sin(2*pi*room.mains/rate)/6;
        floorPower.fill(0);
        if(!room.rate) return;
        for(int k=0;k<bins;k++){
            float index=k*(float(N)/size)*rate/room.rate;
            if(index>K-1) break;
            int j=int(index);
            float value=room.bins[j]+(index-j)*(room.bins[min(j+1,K-1)]-room.bins[j]);
            floorPower[k]=value*rate/room.rate*size/N;
        }
    }
    void updateRoom(){
        active.rate=rate;
        for(int k=0;k<K;k++){
            float index=k*float(size)/N;
            int j=int(index);
            float value=floorPower[j]+(index-j)*(floorPower[min(j+1,bins-1)]-floorPower[j]);
            active.bins[k]=value*N/size;
        }
        dirty=true;
    }
    void clearCapture(){
        segmentCount=0;segmentSamples=0;block={};progress=0;
        guard.reset();
        stable=hold=0;lastLevel=0;
        energy=0;energyCount=0;
        for(int j=0;j<2;j++){
            oscillator[j]=1.;
            step[j]=polar(1.,-2*pi*(50+10*j)/rate);
            for(auto& channel:tones) channel[j]=0.;
        }
    }
    void reset(float hz){
        sampleRate=rate=hz;
        size=latency();bins=size/2+1;hop=size/4;
        transform.prepare(size);
        guard.prepare(hz);
        pos=0;
        for(int ch=0;ch<2;ch++){input[ch].fill(0);output[ch].fill(0);dry[ch].fill(0);}
        gain.fill(1);smoothed.fill(0);locallyAveraged=0;
        selectRoom(active);
        clearCapture();
        if(manual){manual=false;param[Learn]=0;}
        listenMix=enabled(Listen);bypassMix=enabled(Bypass);
        activity=active.rate?Ready:Waiting;
    }
    // The audio thread skips a publication if the host is reading the state.
    void sync(){
        if((dirty||restore.load())&&!busy.test_and_set()){
            if(restore){
                selectRoom(shared);
                restore=false;manual=false;clearCapture();
                activity=active.rate?Ready:Waiting;
            }else shared=active;
            dirty=false;
            busy.clear();
        }
        unsigned request=trigger.load();
        if(request!=seen){
            seen=request;
            if(enabled(Learn)){
                clearCapture();manual=true;activity=Measuring;
            }
        }
        if(manual&&!enabled(Learn)){
            clearCapture();manual=false;activity=Canceled;
        }
    }
    void finishCapture(){
        // Use the median of quiet 100 ms segments to discard clicks and brief speech.
        array<float,20> levels{};
        int valid=0;
        for(auto& s:history) if(s.usable()) levels[valid++]=s.level;
        if(valid<12){
            activity=energy<1e-12*energyCount?NoSignal:Retry;
        }else{
            sort(levels.begin(),levels.begin()+valid);
            float median=levels[valid/2];
            array<float,20> values{};
            int accepted=0;
            for(auto& s:history) if(s.usable() && s.level>median*.29f && s.level<median*2.6f) accepted++;
            if(accepted<12){
                activity=Retry;
            }else{
                for(int k=0;k<bins;k++){
                    int count=0;
                    for(auto& s:history){
                        if(s.usable() && s.level>median*.29f && s.level<median*2.6f)
                            values[count++]=s.power[k];
                    }
                    nth_element(values.begin(),values.begin()+count/2,values.begin()+count);
                    floorPower[k]=values[count/2];
                }
                double best=.12;
                active.mains=0;
                for(int j=0;j<2;j++){
                    double coherent=2*(norm(tones[0][j])+norm(tones[1][j]))/(energyCount*double(energyCount));
                    double fraction=coherent/max(1e-15,double(median));
                    if(fraction>best){best=fraction;active.mains=50+10*j;}
                }
                updateRoom();selectRoom(active);activity=Ready;
            }
        }
        manual=false;param[Learn]=0;
        clearCapture();
    }
    void adapt(){
        if(!enabled(AutoLearn)||enabled(Freeze)||enabled(Bypass)){
            stable=hold=0;lastLevel=0;
            if(activity!=Retry && activity!=NoSignal && activity!=Canceled)activity=Fixed;
            return;
        }
        // The current block has already passed the hum notch. Compare only
        // bands above the notch so rumble cannot keep resetting the detector.
        int first=max(1,int(ceil(180.f*size/rate)));
        float total=0,reference=0,strongest=0;
        for(int k=first;k<bins;k++){
            total+=block.power[k];
            reference+=floorPower[k];
            strongest=max(strongest,block.power[k]);
        }
        bool voiceOrTransient=!block.usable() || block.level>3.2e-5f ||
            total>8*reference || strongest>total*.16f;
        bool suddenRise=lastLevel>0 && total>lastLevel*3.5f;
        lastLevel=total;
        if(voiceOrTransient) hold=5;
        else if(suddenRise) hold=max(hold,2);
        if(hold>0){hold--;stable=0;activity=Holding;return;}
        // Wait for five stable blocks before making a small adjustment.
        if(stable<4){stable++;activity=Holding;return;}
        for(int k=active.mains?first:0;k<bins;k++){
            float base=max(1e-16f,floorPower[k]);
            float candidate=min(block.power[k],base*3.f);
            floorPower[k]=base+.025f*(candidate-base);
        }
        updateRoom();activity=Updating;
    }
    bool learning() const {
        return manual || (!active.rate && enabled(AutoLearn) && !enabled(Freeze) && !enabled(Bypass));
    }
    void observe(const Curve& power){
        bool capture=learning();
        if(!capture&&!active.rate){
            if(segmentCount||segmentSamples){
                clearCapture();
                activity=Waiting;
            }
            return;
        }
        if(!capture||energyCount>=size) block.add(power,bins,size);
        segmentSamples+=hop;
        if(segmentSamples<rate*.1f) return;
        segmentSamples-=int(rate*.1f);
        block.finish();
        block.tonal=guard.pitched(block.level);
        guard.reset();
        if(capture){
            history[segmentCount++]=block;
            progress=segmentCount*5;activity=Measuring;
            if(segmentCount==int(history.size())) finishCapture();
        }else adapt();
        block={};
    }
    void frame(){
        for(int ch=0;ch<2;ch++){
            for(int i=0;i<size;i++)spectrum[ch][i]=input[ch][(pos+i)%size]*transform.window[i];
            transform.fft(spectrum[ch]);
        }
        Curve power{},desired{};
        for(int k=0;k<bins;k++)power[k]=.5f*(norm(spectrum[0][k])+norm(spectrum[1][k]));
        observe(power);
        float smoothing=1-exp(-hop/(rate*.026f));
        float minimum=pow(10.f,-16*param[Reduce].load()/20);
        float trim=pow(10.f,(param[Profile].load()-.5f)*2.4f);
        float protection=param[Protect].load();
        // Use the first band above the mains leakage as a broadband floor
        // estimate when the narrow hum filter is active.
        int edge=min(bins-1,int(ceil(370.f*size/rate)));
        float ambient=(floorPower[edge]+floorPower[min(edge+1,bins-1)])*.5f;
        float bass=power[1]+power[2];
        float voice=clamp((bass/(ambient*trim+1e-18f)-30.f)/75.f,0.f,1.f);
        for(int k=0;k<bins;k++){
            float signal=0,background=0;
            for(int j=max(0,k-1);j<=min(bins-1,k+1);j++){
                float weight=k==j?2.f:1.f;
                signal+=weight*power[j];
                background+=weight*floorPower[j];
            }
            // A mains tone spills across several bins in a short FFT.
            // After the notch, spare the low vocal range a second deep cut.
            float low=clamp((390.f-k*rate/size)/205.f,0.f,1.f);
            float scale=1.f-protection*low*(active.mains?.91f:.55f);
            if(active.mains && k<edge && background>ambient*4)
                background+=voice*(min(background,ambient*4)-background);
            float ratio=signal/(background*trim*scale+1e-20f);
            // Estimate persistent energy per bin. Retain clear onsets, even
            // when the adjacent sung harmonic is much louder than this bin.
            smoothed[k]+=smoothing*(power[k]-smoothed[k]);
            if(k*rate/size>360){
                float evidence=max(smoothed[k],power[k]*.46f)/(floorPower[k]*trim+1e-20f);
                ratio=min(ratio,evidence+.6f);
            }
            // Smooth the knee to keep random fluctuations from opening isolated bins.
            float confidence=ratio/(ratio+3.5f);
            desired[k]=active.rate&&!manual?max(minimum,confidence*confidence):1.f;
            if(active.mains&&k<edge)desired[k]=max(desired[k],voice*protection*low);
        }
        float release=1-exp(-hop/(rate*(.017f+.025f*protection)));
        float sumIn=0,sumOut=0;
        for(int k=0;k<bins;k++){
            float local=(desired[max(0,k-1)]+desired[min(bins-1,k+1)])*.5f;
            float target=.72f*desired[k]+.28f*local;
            if(gain[k]>.65f && target<gain[k])target+=.48f*protection*(gain[k]-target);
            gain[k]+=(target-gain[k])*(target>gain[k]?(desired[k]>.82f?.88f:.30f):release);
            float cleaned=power[k]*gain[k]*gain[k];
            sumIn+=power[k];sumOut+=cleaned;
            meter[k]=power[k];residual[k]=cleaned;
        }
        float instant=10*log10((sumIn+1e-18f)/(sumOut+1e-18f));
        reduction=locallyAveraged+=(instant-locallyAveraged)*(1-exp(-hop/(rate*.24f)));
        for(int ch=0;ch<2;ch++){
            for(int k=0;k<size;k++)spectrum[ch][k]*=gain[min(k,size-k)];
            transform.fft(spectrum[ch],true);
            for(int i=0;i<size;i++)
                output[ch][(pos+i)%size]+=spectrum[ch][i].real()*transform.window[i]/(2*size);
        }
    }
    void process(float** in,float** out,int count){
        if(size!=latency())reset(rate);
        sync();
        float blend=1-exp(-1.f/(rate*.004f));
        for(int i=0;i<count;i++){
            bool capture=learning();
            listenMix+=blend*(float(enabled(Listen))-listenMix);
            bypassMix+=blend*(float(enabled(Bypass))-bypassMix);
            float samples[2]={in[0][i],in[1][i]};
            for(int ch=0;ch<2;ch++){
                float x=isfinite(samples[ch])?samples[ch]:0;
                if(capture){
                    energy+=double(x)*x;
                    for(int j=0;j<2;j++)tones[ch][j]+=double(x)*oscillator[j];
                }
                input[ch][pos]=alpha>0&&!capture?hum[ch].tick(x,cosine,alpha):x;
                float original=dry[ch][pos],clean=output[ch][pos];
                float monitor=clean+listenMix*(original-2*clean);
                out[ch][i]=monitor+bypassMix*(original-monitor);
                dry[ch][pos]=x;
                output[ch][pos]=0;
            }
            if(capture||active.rate)guard.push(.5f*(input[0][pos]+input[1][pos]));
            if(capture){
                energyCount++;
                for(int j=0;j<2;j++)oscillator[j]*=step[j];
            }
            pos=(pos+1)%size;
            if(pos%hop==0)frame();
        }
        if(dirty)sync();
    }
};
