#pragma once
#include "common.hpp"

namespace mb::wave_palette {
// OKLab conversion matrices: https://bottosson.github.io/posts/oklab/
// WIC supplies premultiplied sRGB. Undo the alpha before linearizing.
struct Lab { float l=0,a=0,b=0; };
struct Sample { Lab color; float weight=0; };
inline float square(float v){return v*v;}
inline float distance2(Lab x,Lab y){return square(x.l-y.l)+square(x.a-y.a)+square(x.b-y.b);}
inline float chroma(Lab x){return std::sqrt(square(x.a)+square(x.b));}
inline Lab pixel(const uint8_t* p) {
    static const auto linear=[]{
        std::array<float,256> table{};
        for(size_t i=0;i<table.size();++i) {
            const float v=float(i)/255;
            table[i]=v<=0.04045f?v/12.92f:std::pow((v+0.055f)/1.055f,2.4f);
        }
        return table;
    }();
    auto channel=[&](int i){return linear[min(255,(p[i]*255+p[3]/2)/p[3])];};
    const float r=channel(2),g=channel(1),b=channel(0);
    const float l=std::cbrt(0.41222147f*r+0.53633254f*g+0.05144599f*b);
    const float m=std::cbrt(0.21190350f*r+0.68069955f*g+0.10739696f*b);
    const float s=std::cbrt(0.08830246f*r+0.28171884f*g+0.62997870f*b);
    return {0.21045426f*l+0.79361779f*m-0.00407205f*s,
            1.97799850f*l-2.42859221f*m+0.45059371f*s,
            0.02590404f*l+0.78277177f*m-0.80867577f*s};
}

// Keep the hue and the target lightness while fitting chroma to sRGB.
inline uint32_t rgb(float hue,float light,float saturation) {
    const float ca=std::cos(hue),cb=std::sin(hue);
    auto cube=[](float v){return v*v*v;};
    auto encode=[](float v){
        float c=v<=0.0031308f?12.92f*v:1.055f*std::pow(v,1.f/2.4f)-0.055f;
        return uint32_t(clamp(c*255.f+0.5f,0.f,255.f));
    };
    float lo=0,hi=saturation;
    uint32_t result=0;
    for(int pass=0;pass<9;++pass){
        const float c=pass==0?0.f:pass==1?hi:(lo+hi)*0.5f;
        const float a=ca*c,b=cb*c;
        const float l=cube(light+0.39633778f*a+0.21580376f*b);
        const float m=cube(light-0.10556135f*a-0.06385417f*b);
        const float s=cube(light-0.08948418f*a-1.29148555f*b);
        const float red=4.07674166f*l-3.30771159f*m+0.23096993f*s;
        const float green=-1.26843800f*l+2.60975740f*m-0.34131940f*s;
        const float blue=-0.00419609f*l-0.70341861f*m+1.70761470f*s;
        if(min({red,green,blue})<0 || max({red,green,blue})>1){hi=c;continue;}
        lo=c;
        result=(encode(red)<<16)|(encode(green)<<8)|encode(blue);
        if(c==saturation)break;
    }
    return result;
}

// A small weighted k-means with deterministic farthest-point seeds. Limit
// work regardless of cover size. Neutral borders and transparency can't
// take a slot away from a less frequent, more distinctive color.
inline WavePalette extract(Picture const& img){
    WavePalette output;
    if(!img.width || !img.height || uint64_t(img.width)*img.height>img.pixels.size()/4)return output;
    const unsigned cols=min(32u,img.width),rows=min(32u,img.height);
    std::array<Sample,32*32> points{};
    size_t total=0;
    for(unsigned y=0;y<rows;++y)for(unsigned x=0;x<cols;++x){
        // Stagger samples inside each cell to avoid picking only one color
        // of a striped or checkerboard image. No per-frame random seed.
        const size_t px=(16ull*x+2+(x*7+y*5)%12)*img.width/(16*cols);
        const size_t py=(16ull*y+2+(x*5+y*7)%12)*img.height/(16*rows);
        const uint8_t* p=img.pixels.data()+4*(py*img.width+px);
        if(p[3]<96)continue;
        const Lab lab=pixel(p);
        const float c=chroma(lab);
        if(c<0.025f || lab.l<0.12f || lab.l>0.97f)continue;
        points[total++]={lab,(float(p[3])/255)*(0.30f+5.f*c)};
    }
    // A few colored compression artifacts do not make a grey cover colorful.
    if(total*100<cols*rows)return output;
    std::array<Sample,6> centers{};
    size_t used=0;
    for(;used<centers.size();++used){
        float best=0;
        for(size_t n=0;n<total;++n){
            const auto& point=points[n];
            float nearest=1.f;
            for(size_t k=0;k<used;++k)nearest=min(nearest,distance2(point.color,centers[k].color));
            const float score=point.weight*nearest;
            if(score>best){best=score;centers[used].color=point.color;}
        }
        if(best<0.0004f)break;
    }
    for(int round=0;round<6;++round){
        std::array<Sample,6> sums{};
        for(size_t i=0;i<total;++i){
            auto [color,w]=points[i];
            size_t pick=0;
            float nearest=distance2(color,centers[0].color);
            for(size_t k=1;k<used;++k){
                const float d=distance2(color,centers[k].color);
                if(d<nearest){pick=k;nearest=d;}
            }
            auto& sum=sums[pick];
            sum.weight+=w;
            sum.color.l+=w*color.l;sum.color.a+=w*color.a;sum.color.b+=w*color.b;
        }
        float moved=0;
        for(size_t k=0;k<used;++k){
            const auto [color,w]=sums[k];
            centers[k].weight=w;
            if(w<=0)continue;
            const Lab next{color.l/w,color.a/w,color.b/w};
            moved=max(moved,distance2(next,centers[k].color));
            centers[k].color=next;
        }
        if(moved<0.000001f)break;
    }
    // Sampled hues win. Derive a neighboring hue only if there aren't
    // three distinguishable hues, as on predominantly monochrome covers.
    std::array<float,3> hues{};
    for(size_t lane=0;lane<hues.size();++lane){
        auto separation=[&](float h){
            float gap=2;
            for(size_t k=0;k<lane;++k)gap=min(gap,1-std::cos(h-hues[k]));
            return gap;
        };
        float best=0,saturation=0.14f;
        for(size_t k=0;k<used;++k){
            const auto& center=centers[k];
            if(center.weight<total*0.012f || chroma(center.color)<0.018f)continue;
            const float hue=std::atan2(center.color.b,center.color.a),gap=separation(hue);
            // Leave at least 33 degrees between neighboring hues.
            if(gap<0.16f)continue;
            const float score=std::sqrt(center.weight)*gap;
            if(score>best){
                best=score;hues[lane]=hue;
                saturation=min(0.185f,0.097f+0.6f*chroma(center.color));
            }
        }
        if(!best){
            if(!lane)return output;
            const float plus=hues[0]+1.27f,minus=hues[0]-1.27f;
            hues[lane]=separation(plus)>=separation(minus)?plus:minus;
        }
        output.dark[lane]=rgb(hues[lane],0.735f+0.065f*float(lane),saturation);
        output.light[lane]=rgb(hues[lane],0.425f+0.065f*float(lane),saturation);
    }
    return output;
}
} // namespace mb::wave_palette
