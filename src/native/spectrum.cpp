#include "audio.hpp"
#include <complex>
#include <numbers>

namespace mb {
// Hann window -> radix-2 FFT -> logarithmic peak bands. No audio leaves this
// calculation. The output is normalized display amplitude, not decibels SPL.
Bands analyze(std::span<const float> mono,unsigned sampleRate) {
    constexpr size_t count=2048;
    constexpr float tau=2*std::numbers::pi_v<float>;
    std::array<std::complex<float>,count> bins{};
    if (sampleRate<8000 || sampleRate>768000) return {};
    if (mono.size()>count) mono=mono.last(count);
    for(size_t i=0;i<mono.size();++i) {
        const float s=std::isfinite(mono[i])?clamp(mono[i],-1.f,1.f):0;
        bins[i]=s*(0.5f-0.5f*cosf(tau*float(i)/float(count-1)));
    }
    for(size_t i=1,j=0;i<count;++i) {
        size_t bit=count/2;
        for(;j&bit;bit>>=1)j^=bit;
        j^=bit;
        if(i<j) std::swap(bins[i],bins[j]);
    }
    for(size_t size=2;size<=count;size*=2) {
        const auto rotation=std::polar(1.f,-tau/float(size));
        for(size_t start=0;start<count;start+=size) {
            std::complex<float> factor=1;
            for(size_t k=0;k<size/2;++k) {
                auto x=bins[start+k],y=bins[start+k+size/2]*factor;
                bins[start+k]=x+y; bins[start+k+size/2]=x-y;
                factor*=rotation;
            }
        }
    }
    Bands bands{};
    const float top=min(16000.f,float(sampleRate)*0.48f);
    auto hz=[&](size_t i){return 42.f*powf(top/42.f,float(i)/float(bands.size()));};
    for (size_t i=0;i<bands.size();++i) {
        const size_t lo=max<size_t>(1,size_t(hz(i)*count/float(sampleRate)));
        const size_t hi=min(count/2,max(lo+1,size_t(hz(i+1)*count/float(sampleRate))));
        float energy=0;
        for(size_t b=lo;b<hi;++b)energy=max(energy,std::abs(bins[b]));
        const float db=20*log10f(max(0.00001f,energy*(4.f/count)));
        bands[i]=clamp((db+62.f)/62.f,0.f,1.f);
    }
    return bands;
}
} // namespace mb
