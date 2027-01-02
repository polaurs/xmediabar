#include "common.hpp"
#include "wave_palette.hpp"
#include <wincodec.h>
#include <wrl/client.h>

namespace mb {
using Microsoft::WRL::ComPtr;
static std::atomic<size_t> imageSequence{1};

static uint32_t accent(Picture const& img) {
    // Average saturated pixels, giving a little more weight to middle luminance.
    double red=0,green=0,blue=0,total=0;
    for(size_t i=0; i+3<img.pixels.size(); i+=4*11) {
        const auto p=img.pixels.data()+i;
        if (p[3] < 160) continue;
        double lo=min({p[0],p[1],p[2]}),hi=max({p[0],p[1],p[2]});
        double chroma=(hi-lo)/255.;
        double weight=(0.04+chroma*chroma)*(1-std::abs(hi+lo-255)/300.);
        red+=weight*p[2]; green+=weight*p[1]; blue+=weight*p[0]; total+=weight;
    }
    if (!(total>0)) return 0x75d6bc;
    const double scale=220/max({red,green,blue,total*0.01});
    auto channel=[&](double sum) {return uint32_t(clamp(sum*scale+18.,68.,248.));};
    return (channel(red)<<16)|(channel(green)<<8)|channel(blue);
}

shared_ptr<const Picture> decode_image(std::span<const uint8_t> data, int maxSide) {
    if (data.empty() || data.size()>20*1024*1024 || maxSide <= 0 || maxSide>2560) return {};
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapScaler> scaled;
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(data.data()),DWORD(data.size()))) ||
        FAILED(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnDemand,&decoder)) ||
        FAILED(decoder->GetFrame(0,&frame))) return {};
    UINT w=0,h=0;
    if (FAILED(frame->GetSize(&w,&h)) || !w || !h || w>16384 || h>16384 || uint64_t(w)*h>64*1024*1024) return {};
    IWICBitmapSource* src=frame.Get();
    if (max(w,h)>UINT(maxSide)) {
        const double scale=double(maxSide)/max(w,h);
        w=max(1u,UINT(w*scale));
        h=max(1u,UINT(h*scale));
        if (FAILED(factory->CreateBitmapScaler(&scaled)) ||
            FAILED(scaled->Initialize(src,w,h,WICBitmapInterpolationModeFant))) return {};
        src=scaled.Get();
    }
    if (FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(src,GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom))) return {};
    auto p=make_shared<Picture>();
    p->width=w; p->height=h; p->serial=imageSequence++;
    p->pixels.resize(size_t(w)*h*4);
    if (FAILED(converter->CopyPixels(nullptr,w*4,UINT(p->pixels.size()),p->pixels.data()))) return {};
    p->tone=accent(*p);
    p->waveColors=wave_palette::extract(*p);
    return p;
}

PhotoResult focus_picture(fs::path const& root,fs::path const& import) {
    if(root.empty() && import.empty())return {{},L"尚未选择背景图片"};
    auto target=root/L"focus-image.bin";
    auto data=read_file(import.empty()?target:import,20*1024*1024);
    if(data.empty())return {{},L"图片无法读取或超过 20 MiB"};
    const auto bytes=std::string_view(reinterpret_cast<const char*>(data.data()),data.size());
    if(!bytes.starts_with("\x89PNG\r\n\x1a\n") && !bytes.starts_with("\xff\xd8\xff") &&
       !(bytes.starts_with("RIFF") && bytes.size()>=12 && bytes.substr(8,4)=="WEBP"))
        return {{},L"仅支持本地 PNG、JPEG 和 WebP 图片"};
    auto image=decode_image(data,2560);
    if(!image)return {{},L"无法解码图片，请换一张 PNG 或 JPEG"};
    if(!root.empty() && !import.empty() && !write_atomic(target,bytes))
        return {{},L"无法保存背景副本，已保留原设置"};
    return {std::move(image),{}};
}
bool forget_picture(fs::path const& root) {
    if(root.empty())return true;
    if(DeleteFileW((root/L"focus-image.bin").c_str()))return true;
    auto error=GetLastError();
    return error==ERROR_FILE_NOT_FOUND || error==ERROR_PATH_NOT_FOUND;
}

bool save_png(fs::path const& file, const void* pixels, int width, int height) {
    if (!pixels || width<=0 || height<=0 || uint64_t(width)*height>67108864) return false;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<IWICFormatConverter> converter;
    auto fmt=GUID_WICPixelFormat32bppBGRA;
    return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromFilename(file.c_str(),GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateBitmapFromMemory(width,height,GUID_WICPixelFormat32bppPBGRA,width*4,width*height*4,
            static_cast<BYTE*>(const_cast<void*>(pixels)),&bitmap)) &&
        SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
        SUCCEEDED(converter->Initialize(bitmap.Get(),fmt,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder)) &&
        SUCCEEDED(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame,nullptr)) &&
        SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(width,height)) &&
        SUCCEEDED(frame->SetPixelFormat(&fmt)) && SUCCEEDED(frame->WriteSource(converter.Get(),nullptr)) &&
        SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

// Original, silent demo art. Three procedural landscapes exercise track changes.
shared_ptr<const Picture> sample_picture(int index) {
    const double phase=index*1.83;
    auto p=make_shared<Picture>();
    p->width=p->height=600;
    p->serial=imageSequence++;
    p->pixels.resize(size_t(p->width)*p->height*4);
    auto mix=[](uint32_t a,uint32_t b,double t) {
        t=clamp(t,0.,1.);
        uint32_t color=0;
        for(int i=0;i<24;i+=8) color|=uint32_t(((a>>i)&255)*(1-t)+((b>>i)&255)*t)<<i;
        return color;
    };
    auto sunX=0.64+0.22*sin(phase);
    auto sunY=0.31+0.08*cos(phase);
    uint32_t sky[]={0x24516b,0x533a7d,0x225858}, light[]={0xf8c38c,0xf7aac2,0xa6ccad},
        shade[]={0x081630,0x211638,0x0c2029}, haze[]={0x74c4c6,0xdf809c,0x7ac4a1};
    uint32_t seed=0x631124fdu;
    int s=index%3;
    for(unsigned y=0;y<p->height;++y) for(unsigned x=0;x<p->width;++x) {
        double u=double(x)/p->width, v=double(y)/p->height;
        double radius=hypot(u-sunX,v-sunY);
        auto c=mix(sky[s],light[s],v*1.46+0.2);
        c=mix(c,0xffe7b4,0.65*exp(-radius*6.0));
        if (radius<0.123) c=mix(0xfffcdf,0xffcb86,0.45+(v-sunY)*4);
        for(int n=0;n<6;n++) {
            const double b=0.51+n*0.061+sin(u*4.4+n*1.65+phase)*0.09+cos(u*12.3+n*7.4)*0.028+sin(43*u+1.16*n)*0.006;
            if(v>=b) c=mix(haze[s],shade[s],n*0.18+0.04-clamp((v-b)*1.3,0.,.18));
        }
        seed=seed*1664525u+1013904223u;
        int grain=int(seed>>28)-7;
        uint8_t* pixel=p->pixels.data()+(y*p->width+x)*4;
        for(unsigned k=0;k<3;k++) pixel[k]=uint8_t(clamp(int((c>>(k*8))&255)+grain,0,255));
        pixel[3]=255;
    }
    p->tone=haze[s];
    p->waveColors=wave_palette::extract(*p);
    return p;
}
} // namespace mb
