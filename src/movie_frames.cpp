#include <windows.h>
#include <dshow.h>
#include <wrl/client.h>
#include <wrl/implements.h>
#include <cstdint>
#include <cstdio>
#include <vector>
#include "movie_layout.h"
#include "debug_menu_art.h"
#include "lake_result.h"

using Microsoft::WRL::ComPtr;
extern "C" void xbox_FramebufferMovieFrame(const uint8_t *, unsigned, unsigned, int, unsigned, unsigned);

namespace {
// qedit.dll is part of DirectShow. Current Windows SDKs omit its qedit.h.
struct __declspec(uuid("0579154A-2B53-4994-B0D0-E773148EFF85")) SampleCallback : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE SampleCB(double, IMediaSample *) = 0;
    virtual HRESULT STDMETHODCALLTYPE BufferCB(double, BYTE *, long) = 0;
};
struct __declspec(uuid("6B652FFF-11FE-4FCE-92AD-0266B5D7C78F")) SampleGrabber : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE SetOneShot(BOOL) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetMediaType(const AM_MEDIA_TYPE *) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetConnectedMediaType(AM_MEDIA_TYPE *) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetBufferSamples(BOOL) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCurrentBuffer(long *, long *) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCurrentSample(IMediaSample **) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetCallback(SampleCallback *, long) = 0;
};
class __declspec(uuid("C1F400A0-3F08-11D3-9F0B-006008039E37")) GrabberFilter;
class __declspec(uuid("C1F400A4-3F08-11D3-9F0B-006008039E37")) NullRenderer;

class MovieSamples final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, SampleCallback> {
public:
    MovieSamples(LONG width, LONG height, bool widescreen, const LakeResult *result)
        : width_(width), height_(height > 0 ? height : -height), bottomUp_(height > 0), wide_(widescreen) {
        if (!result) return;
        rowWidth_ = width_ * 29 / 100;
        rowHeight_ = height_ / 16;
        if (!rowWidth_ || !rowHeight_) return;
        char duration[24], hits[16];
        std::snprintf(duration,sizeof duration,"%u'%02u",result->seconds/60,result->seconds%60);
        std::snprintf(hits,sizeof hits,"%u",result->hits);
        time_ = frontend_result_row(result->font,"Time Taken",duration,rowWidth_,rowHeight_);
        hits_ = frontend_result_row(result->font,"Hits Landed",hits,rowWidth_,rowHeight_);
    }
    HRESULT STDMETHODCALLTYPE SampleCB(double seconds, IMediaSample *sample) override {
        BYTE *data = nullptr;
        if (sample->GetActualDataLength() < width_ * height_ * 4 || FAILED(sample->GetPointer(&data)))
            return S_FALSE;
        // Use the presentation timestamp so pause, skip and frame rate cannot
        // desynchronise the two reveals from the recorded lightning strike.
        if (!time_.empty() && seconds > .99 && seconds < 3.94) {
            drawRow(data,time_,height_*48/100,seconds,.99);
            drawRow(data,hits_,height_*55/100,seconds,1.48);
        }
        const auto output = movie_output();
        if (layout_.output.width != output.width || layout_.output.height != output.height) {
            layout_ = movie_layout(width_,height_,wide_,recomp_movie_fill(),output);
            if (layout_.canvas_w != width_ || layout_.canvas_h > height_)
                canvas_.assign(size_t(layout_.canvas_w)*layout_.canvas_h*4,0);
            else canvas_.clear();
        }
        const auto &m = layout_;
        // RGB32 may be bottom up. Respect the decoded pitch and orientation
        // even when the centered crop or padding is an odd number of rows.
        const LONG first = bottomUp_ ? height_-m.source_y-m.height : m.source_y;
        data += (size_t(first)*width_ + m.source_x)*4;
        if (!canvas_.empty()) {
            const LONG pad = bottomUp_ ? m.canvas_h-m.dest_y-m.height : m.dest_y;
            BYTE *dest = canvas_.data() + (size_t(pad)*m.canvas_w + m.dest_x)*4;
            for (LONG y=0; y<m.height; ++y)
                memcpy(dest + size_t(y)*m.canvas_w*4, data + size_t(y)*width_*4, size_t(m.width)*4);
            data = canvas_.data();
        }
        xbox_FramebufferMovieFrame(data,m.canvas_w,m.canvas_h,bottomUp_,m.output.width,m.output.height);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE BufferCB(double, BYTE *, long) override { return E_NOTIMPL; }
private:
    void drawRow(BYTE *frame, const std::vector<uint8_t> &mask, int top, double seconds, double start) const {
        if (mask.empty() || seconds <= start) return;
        const double fadeIn = (seconds-start)/.32, fadeOut = (3.94-seconds)/.13;
        const double blend = fadeIn < 1. ? fadeIn : fadeOut < 1. ? fadeOut : 1.;
        const int opacity = int(255.*blend*blend*(3.-2.*blend));
        const int left = (width_-rowWidth_)/2;
        for (int y=0; y<rowHeight_; ++y) {
            const int scan = bottomUp_ ? height_-1-top-y : top+y;
            BYTE *dst = frame + (scan*width_+left)*4;
            for (int x=0; x<rowWidth_; ++x, dst+=4) {
                const int i = y*rowWidth_+x;
                const int a = mask[i]*opacity/255;
                const int shade = (x>=2 && y>=2) ? mask[i-2*rowWidth_-2]*opacity/420 : 0;
                if (!(a | shade)) continue;
                const int keep = (255-a)*(255-shade)/255;
                dst[0] = BYTE((dst[0]*keep + 208*a)/255);
                dst[1] = BYTE((dst[1]*keep + 230*a)/255);
                dst[2] = BYTE((dst[2]*keep + 234*a)/255);
            }
        }
    }
    int rowWidth_{}, rowHeight_{};
    std::vector<uint8_t> time_, hits_;
    LONG width_, height_;
    bool bottomUp_, wide_;
    MovieLayout layout_{};
    std::vector<BYTE> canvas_;
};
}

// The clocked null sink paces decoded samples to the same graph clock as the audio.
// Showing those samples on the game's swap chain also keeps captures live across movies.
extern "C" HRESULT movie_connect_framebuffer(IGraphBuilder *graph, const WCHAR *filename,
                                             int widescreen, long *width, long *height, const LakeResult *result) {
    ComPtr<ICaptureGraphBuilder2> builder;
    ComPtr<IBaseFilter> source, grabberFilter, sink, audio;
    ComPtr<SampleGrabber> grabber;
    HRESULT hr = CoCreateInstance(CLSID_CaptureGraphBuilder2, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&builder));
    if (FAILED(hr)) return hr;
    if (FAILED(hr = builder->SetFiltergraph(graph))) return hr;
    if (FAILED(hr = graph->AddSourceFilter(filename, L"Movie file", &source))) return hr;
    if (FAILED(hr = CoCreateInstance(__uuidof(GrabberFilter), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&grabberFilter)))) return hr;
    if (FAILED(hr = CoCreateInstance(__uuidof(NullRenderer), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sink)))) return hr;
    if (FAILED(hr = graph->AddFilter(grabberFilter.Get(), L"Frame delivery"))) return hr;
    if (FAILED(hr = graph->AddFilter(sink.Get(), L"Video clock"))) return hr;
    if (FAILED(hr = grabberFilter.As(&grabber))) return hr;

    AM_MEDIA_TYPE wanted{};
    wanted.majortype = MEDIATYPE_Video;
    wanted.subtype = MEDIASUBTYPE_RGB32;
    wanted.formattype = FORMAT_VideoInfo;
    if (FAILED(hr = grabber->SetMediaType(&wanted))) return hr;
    if (FAILED(hr = builder->RenderStream(nullptr, &MEDIATYPE_Video, source.Get(), grabberFilter.Get(), sink.Get()))) return hr;
    AM_MEDIA_TYPE actual{};
    if (FAILED(hr = grabber->GetConnectedMediaType(&actual))) return hr;
    BITMAPINFOHEADER bitmap{};
    if (actual.formattype == FORMAT_VideoInfo && actual.subtype == MEDIASUBTYPE_RGB32 &&
        actual.pbFormat && actual.cbFormat >= sizeof(VIDEOINFOHEADER))
        bitmap = reinterpret_cast<const VIDEOINFOHEADER *>(actual.pbFormat)->bmiHeader;
    CoTaskMemFree(actual.pbFormat);
    if (actual.pUnk) actual.pUnk->Release();
    if (bitmap.biWidth <= 0 || bitmap.biWidth > 4096 || !bitmap.biHeight ||
        bitmap.biHeight < -4096 || bitmap.biHeight > 4096 || bitmap.biBitCount != 32)
        return VFW_E_INVALIDMEDIATYPE;
    auto samples = Microsoft::WRL::Make<MovieSamples>(bitmap.biWidth, bitmap.biHeight, widescreen != 0, result);
    if (!samples) return E_OUTOFMEMORY;
    if (FAILED(hr = grabber->SetCallback(samples.Get(), 0))) return hr;
    // Honor the output device the player selected in the audio menu.
    graph->FindFilterByName(L"Game audio output", &audio);
    if (FAILED(hr = builder->RenderStream(nullptr, &MEDIATYPE_Audio, source.Get(), nullptr, audio.Get()))) return hr;
    *width = bitmap.biWidth;
    *height = bitmap.biHeight > 0 ? bitmap.biHeight : -bitmap.biHeight;
    return S_OK;
}
