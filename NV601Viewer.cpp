#define NOMINMAX
#include <windows.h>
#include <wrl.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <dxgi1_6.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <audioclient.h>
#include <thread>
#include <atomic>
#include <memory>
#include <string>
#include <algorithm>
#include <cmath>
#define TIMECODE CU_TIMECODE
#include "Decoder.h"
#undef TIMECODE
#pragma comment(lib, "user32")
#pragma comment(lib, "gdi32")
#pragma comment(lib, "mfplat")
#pragma comment(lib, "mf")
#pragma comment(lib, "mfreadwrite")
#pragma comment(lib, "mfuuid")
#pragma comment(lib, "d3d11")
#pragma comment(lib, "dxgi")
#pragma comment(lib, "d3dcompiler")
#pragma comment(lib, "ole32")
#pragma comment(lib, "uuid")
using Microsoft::WRL::ComPtr;
void ok(HRESULT hr)
{
    if (FAILED(hr))
        throw hr;
}
HWND window;
bool debugMode = false;
std::atomic<bool> quit{}, mute{}, vrr{true};
std::atomic<int> mode{}, fps{}, audioState{};
std::atomic<HRESULT> videoError{}, audioError{};
std::atomic<bool> tearing{};
struct Mode
{
    unsigned w, h, rate;
    GUID format;
    const wchar_t *name;
};
Mode modes[] = {{3840, 2160, 144, MFVideoFormat_MJPG, L"4K 144  MJPEG / NVDEC"},
                {3840, 2160, 120, MFVideoFormat_MJPG, L"4K 120  MJPEG / NVDEC"},
                {3840, 2160, 60, MFVideoFormat_NV12, L"4K 60  NV12"},
                {3840, 2160, 30, MFVideoFormat_P010, L"4K 30  HDR10"},
                {2560, 1440, 60, MFVideoFormat_P010, L"1440p 60  HDR10"},
                {1920, 1080, 60, MFVideoFormat_P010, L"1080p 60  HDR10"},
                {1920, 1080, 120, MFVideoFormat_NV12, L"1080p 120  NV12"},
                {3840, 2160, 60, MFVideoFormat_MJPG, L"4K 60  MJPEG / NVDEC"},
                {3840, 2160, 30, MFVideoFormat_NV12, L"4K 30  NV12"},
                {2560, 1440, 30, MFVideoFormat_P010, L"1440p 30  HDR10"},
                {2560, 1440, 144, MFVideoFormat_MJPG, L"1440p 144  MJPEG / NVDEC"},
                {2560, 1440, 120, MFVideoFormat_MJPG, L"1440p 120  MJPEG / NVDEC"},
                {2560, 1440, 60, MFVideoFormat_NV12, L"1440p 60  NV12"},
                {2560, 1440, 30, MFVideoFormat_NV12, L"1440p 30  NV12"},
                {1920, 1080, 144, MFVideoFormat_MJPG, L"1080p 144  MJPEG / NVDEC"},
                {1920, 1080, 60, MFVideoFormat_NV12, L"1080p 60  NV12"},
                {1920, 1080, 30, MFVideoFormat_NV12, L"1080p 30  NV12"},
                {1920, 1080, 30, MFVideoFormat_P010, L"1080p 30  HDR10"},
                {1920, 1080, 120, MFVideoFormat_P010, L"1080p 120  HDR10"},
                {2560, 1440, 120, MFVideoFormat_NV12, L"1440p 120  NV12"},
                {1920, 1080, 240, MFVideoFormat_NV12, L"1080p 240  NV12"}};
std::atomic<unsigned> available{};
static_assert(std::size(modes) <= 32);
#include "Preferences.h"
constexpr UINT panelClosed = WM_APP + 1;
#include "Settings.h"
#include "AiControl.h"
#include "Latency.h"
#include "receiver.h"
struct Source
{
    ComPtr<Receiver> cb = Microsoft::WRL::Make<Receiver>();
    ComPtr<IMFMediaSource> device;
    ComPtr<IMFSourceReader> reader;
    ~Source()
    {
        {
            std::lock_guard guard(cb->lock);
            cb->source = nullptr;
        }
        reader.Reset();
        if (device)
            device->Shutdown();
    }
    void open(Mode m)
    {
        ComPtr<IMFAttributes> attr;
        ok(MFCreateAttributes(&attr, 4));
        ok(attr->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID));
        IMFActivate **list;
        UINT32 count;
        ok(MFEnumDeviceSources(attr.Get(), &list, &count));
        HRESULT hr = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        for (UINT32 i = 0; i < count; i++)
        {
            wchar_t link[1024]{};
            list[i]->GetString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK, link, 1024, nullptr);
            if (!device && boards::matchesCamera(link))
                hr = list[i]->ActivateObject(IID_PPV_ARGS(&device));
            list[i]->Release();
        }
        CoTaskMemFree(list);
        ok(hr);
        ok(attr->SetUINT32(MF_READWRITE_DISABLE_CONVERTERS, TRUE));
        ok(attr->SetUINT32(MF_LOW_LATENCY, TRUE));
        ok(attr->SetUnknown(MF_SOURCE_READER_ASYNC_CALLBACK, cb.Get()));
        ok(MFCreateSourceReaderFromMediaSource(device.Get(), attr.Get(), &reader));
        unsigned mask = 0;
        ComPtr<IMFMediaType> selected;
        for (DWORD i = 0;; i++)
        {
            ComPtr<IMFMediaType> type;
            auto result = reader->GetNativeMediaType(0, i, &type);
            if (result == MF_E_NO_MORE_TYPES)
                break;
            ok(result);
            GUID g{};
            UINT32 w, h, n, d;
            ok(type->GetGUID(MF_MT_SUBTYPE, &g));
            ok(MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &w, &h));
            ok(MFGetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, &n, &d));
            for (unsigned j = 0; j < std::size(modes); j++)
            {
                auto &candidate = modes[j];
                if (g == candidate.format && w == candidate.w && h == candidate.h && d &&
                    fabs(double(n) / d - candidate.rate) < 0.25)
                {
                    mask |= 1u << j;
                    if (g == m.format && w == m.w && h == m.h && candidate.rate == m.rate && !selected)
                        selected = type;
                }
            }
        }
        available = mask;
        if (!selected)
            throw MF_E_NO_MORE_TYPES;
        ok(reader->SetCurrentMediaType(0, nullptr, selected.Get()));
    }
};

const char *shader = R"(
Texture2D<float> luma: register(t0);
Texture2D<float2> chroma: register(t1);
SamplerState samp:register(s0);
float4 vs(uint id:SV_VertexID,out float2 uv:TEXCOORD):SV_Position{
    uv=float2((id<<1)&2,id&2);
    return float4(uv*float2(2,-2)+float2(-1,1),0,1);
}
float4 ps(float4 pos:SV_Position,float2 uv:TEXCOORD):SV_Target{
    float y=luma.Sample(samp,uv);
    float2 c=chroma.Sample(samp,uv)-CENTER;
#if JPEG
    float3 rgb=y+float3(1.402*c.y,-.344136*c.x-.714136*c.y,1.772*c.x);
#else
    #if HDR
    y=(y-CENTER*.125)*1023.984375/876;
    c*=1023.984375/896;
    float3 rgb=y+float3(1.4746*c.y,-.164553*c.x-.571353*c.y,1.8814*c.x);
#else
    y=(y-CENTER*.125)*255/219;
    c*=255./224;
    float3 rgb=y+float3(1.5748*c.y,-.187324*c.x-.468124*c.y,1.8556*c.x);
#endif
#endif
    return float4(saturate(rgb),1);
}
)";
#include "Slot.h"
#include "NisUpscaler.h"
#include "VideoUpscaler.h"
std::atomic<int> activeMethod{};
std::atomic<HRESULT> upscaleError{};
struct Screen
{
    std::unique_ptr<NisUpscaler> nis;
    ComPtr<ID3D11PixelShader> pixel;
    std::unique_ptr<VideoUpscaler> videoScale;
    int requested{};
    unsigned applied{};
    latency::GpuTimer gpuTimer;
    ComPtr<ID3D11Device> gpu;
    ComPtr<ID3D11DeviceContext> dc;
    ComPtr<IDXGISwapChain3> swap;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11Texture2D> planes[4];
    ComPtr<ID3D11ShaderResourceView> views[4];
    std::unique_ptr<Decoder> nv;
    bool hdr, parallel;
    Mode m;
    void open(Mode a)
    {
        m = a;
        hdr = m.format == MFVideoFormat_P010;
        bool jpeg = m.format == MFVideoFormat_MJPG;
        ok(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                             &gpu, nullptr, &dc));
        ComPtr<IDXGIFactory5> factory;
        ok(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        BOOL allow = FALSE;
        factory->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow, sizeof allow);
        tearing = !!allow;
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = m.w;
        desc.Height = m.h;
        desc.Format = hdr ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        desc.Flags = allow ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
        ComPtr<IDXGISwapChain1> sc;
        ok(factory->CreateSwapChainForHwnd(gpu.Get(), window, &desc, nullptr, nullptr, &sc));
        factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);
        ok(sc.As(&swap));
        ComPtr<IDXGIDevice1> dx;
        ok(gpu.As(&dx));
        ok(dx->SetMaximumFrameLatency(1));
        if (hdr)
        {
            ComPtr<IDXGIOutput> out;
            ComPtr<IDXGIOutput6> monitor;
            DXGI_OUTPUT_DESC1 info{};
            ok(swap->GetContainingOutput(&out));
            ok(out.As(&monitor));
            ok(monitor->GetDesc1(&info));
            if (info.ColorSpace != DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020)
                throw DXGI_ERROR_UNSUPPORTED;
            ok(swap->SetColorSpace1(info.ColorSpace));
        }
        ComPtr<ID3D11Texture2D> back;
        ok(swap->GetBuffer(0, IID_PPV_ARGS(&back)));
        ok(gpu->CreateRenderTargetView(back.Get(), nullptr, &target));
        parallel = jpeg && m.rate >= 120;
        for (int j = 0; j < (parallel ? 4 : 2); j++)
        {
            int i = j % 2;
            D3D11_TEXTURE2D_DESC t{};
            t.Width = m.w >> i;
            t.Height = m.h >> i;
            t.ArraySize = t.MipLevels = t.SampleDesc.Count = 1;
            t.Format = hdr ? (i ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R16_UNORM)
                           : (i ? DXGI_FORMAT_R8G8_UNORM : DXGI_FORMAT_R8_UNORM);
            t.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            ok(gpu->CreateTexture2D(&t, nullptr, &planes[j]));
            ok(gpu->CreateShaderResourceView(planes[j].Get(), nullptr, &views[j]));
        }
        if (jpeg && !parallel)
        {
            nv = std::make_unique<Decoder>();
            nv->open(m.w, m.h, planes[0].Get(), planes[1].Get());
        }
        D3D_SHADER_MACRO defs[] = {{"JPEG", jpeg ? "1" : "0"},
                                   {"HDR", hdr ? "1" : "0"},
                                   {"CENTER", hdr ? "0.50000763" : "0.50196078"},
                                   {nullptr, nullptr}};
        ComPtr<ID3DBlob> vs, ps;
        ok(D3DCompile(shader, strlen(shader), nullptr, defs, nullptr, "vs", "vs_5_0", 0, 0, &vs, nullptr));
        ok(D3DCompile(shader, strlen(shader), nullptr, defs, nullptr, "ps", "ps_5_0", 0, 0, &ps, nullptr));
        ComPtr<ID3D11VertexShader> vertex;
        ok(gpu->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &vertex));
        ok(gpu->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &pixel));
        dc->VSSetShader(vertex.Get(), nullptr, 0);
        dc->PSSetShader(pixel.Get(), nullptr, 0);
        dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        D3D11_SAMPLER_DESC sd{};
        sd.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        ComPtr<ID3D11SamplerState> sampler;
        ok(gpu->CreateSamplerState(&sd, &sampler));
        dc->PSSetSamplers(0, 1, sampler.GetAddressOf());
        dc->CSSetSamplers(0, 1, sampler.GetAddressOf());
    }
    void resize(bool enable)
    {
        dc->OMSetRenderTargets(0, nullptr, nullptr);
        target.Reset();
        DXGI_SWAP_CHAIN_DESC1 desc{};
        ok(swap->GetDesc1(&desc));
        HRESULT hr = swap->ResizeBuffers(0, enable ? NisUpscaler::width : m.w,
                                         enable ? NisUpscaler::height : m.h, DXGI_FORMAT_UNKNOWN, desc.Flags);
        ComPtr<ID3D11Texture2D> back;
        ok(swap->GetBuffer(0, IID_PPV_ARGS(&back)));
        ok(gpu->CreateRenderTargetView(back.Get(), nullptr, &target));
        ok(hr);
    }
    void fallback(HRESULT hr)
    {
        videoScale.reset();
        nis.reset();
        resize(false);
        upscaleError = hr;
        activeMethod = preferences::Off;
    }
    void configure()
    {
        unsigned revision = preferences::applyId;
        int method = (m.h == 1080 || m.h == 1440) ? preferences::upscale.load() : preferences::Off;
        if (method == requested && (revision == applied || SUCCEEDED(upscaleError.load())))
            return;
        applied = revision;
        requested = method;
        videoScale.reset();
        nis.reset();
        upscaleError = S_OK;
        activeMethod = preferences::Off;
        try
        {
            if (method == preferences::Nis)
            {
                nis = std::make_unique<NisUpscaler>();
                nis->open(gpu.Get(), m, hdr);
            }
            else if (method == preferences::Rtx)
            {
                videoScale = std::make_unique<VideoUpscaler>();
                videoScale->open(gpu.Get(), dc.Get(), m);
            }
            resize(method != preferences::Off);
        }
        catch (HRESULT hr)
        {
            fallback(hr);
        }
        latency::reset(true, true);
    }
    bool draw(BYTE *p, DWORD len, latency::Frame &timing)
    {
        if (timing.session)
            timing.processing = latency::Clock::now();
        if (nv)
        {
            if (!nv->decode(p, len))
                return false;
        }
        else
        {
            UINT pitch = m.w * (hdr ? 2 : 1);
            if (len < pitch * m.h * 3 / 2)
                return false;
            configure();
            if (videoScale)
            {
                HRESULT hr = videoScale->run(dc.Get(), p, pitch);
                if (FAILED(hr))
                    fallback(hr);
            }
            if (!videoScale)
            {
                dc->UpdateSubresource(planes[0].Get(), 0, nullptr, p, pitch, 0);
                dc->UpdateSubresource(planes[1].Get(), 0, nullptr, p + pitch * m.h, pitch, 0);
            }
        }
        if (timing.session)
            timing.ready = latency::Clock::now();
        return present(0, timing);
    }
    bool present(int base, const latency::Frame &timing)
    {
        std::lock_guard guard(interop);
        if (m.format == MFVideoFormat_MJPG)
            configure();
        bool measureGpu = gpuTimer.begin(gpu.Get(), dc.Get(), timing.session);
        if (videoScale)
        {
            dc->PSSetShader(videoScale->copy.Get(), nullptr, 0);
            dc->PSSetShaderResources(0, 1, videoScale->result.GetAddressOf());
        }
        else
        {
            ID3D11ShaderResourceView *tex[] = {views[base].Get(), views[base + 1].Get()};
            dc->PSSetShaderResources(0, 2, tex);
            if (nis)
                nis->run(dc.Get(), m, hdr, preferences::nisSharpness);
        }
        bool scaled = nis || videoScale;
        if (scaled && activeMethod != requested)
            activeMethod = requested;
        RECT r{};
        GetClientRect(window, &r);
        float ratio = r.bottom > 0 && r.right > 0 ? float(r.right) * m.h / (r.bottom * m.w) : 1;
        float width = float(scaled ? NisUpscaler::width : m.w), height = float(scaled ? NisUpscaler::height : m.h);
        float w = width / std::max(1.f, ratio), h = height * std::min(1.f, ratio);
        D3D11_VIEWPORT vp{(width - w) / 2, (height - h) / 2, w, h, 0, 1};
        dc->RSSetViewports(1, &vp);
        dc->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
        const float black[4] = {};
        if (ratio != 1)
            dc->ClearRenderTargetView(target.Get(), black);
        dc->Draw(3, 0);
        if (scaled)
            dc->PSSetShader(pixel.Get(), nullptr, 0);
        if (measureGpu)
            gpuTimer.end(dc.Get());
        bool immediate = tearing && vrr;
        auto submit = timing.session ? latency::Clock::now() : latency::Time{};
        ok(swap->Present(immediate ? 0 : 1, immediate ? DXGI_PRESENT_ALLOW_TEARING : 0));
        if (timing.session)
            latency::submitted(timing, submit, latency::Clock::now());
        return true;
    }
};

void video()
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    while (!quit)
    {
        auto generation = boards::generation.load();
        int id = mode;
        videoError = 0;
        activeMethod = preferences::Off;
        upscaleError = S_OK;
        fps = 0;
        inputRate = 0;
        try
        {
            Source s;
            s.open(modes[id]);
            Screen screen;
            screen.open(modes[id]);
            latency::reset(true, true);
            auto start = GetTickCount64();
            int frames = 0;
            auto &cb = *s.cb.Get();
            {
                std::lock_guard guard(cb.lock);
                cb.source = s.reader.Get();
            }
            ok(s.reader->ReadSample(0, 0, nullptr, nullptr, nullptr, nullptr));
            auto last = start;
            auto lastFrame = start;
            Slot slots[2];
            if (screen.parallel)
                for (int i = 0; i < 2; i++)
                    slots[i].start(modes[id], screen.planes[2 * i].Get(), screen.planes[2 * i + 1].Get());
            unsigned long long serial = 0, displayed = 0;
            while (!quit && mode == id && generation == boards::generation)
            {
                ComPtr<IMFSample> sample;
                HANDLE events[] = {slots[0].done, slots[1].done, cb.ready};
                DWORD which = WaitForMultipleObjects(3, events, FALSE, 100);
                if (which == WAIT_TIMEOUT)
                {
                    if (GetTickCount64() - last > 3500)
                        throw E_FAIL;
                    continue;
                }
                if (which == WAIT_FAILED)
                    throw E_FAIL;
                if (which < 2)
                {
                    auto &slot = slots[which];
                    ok(slot.result);
                    slot.busy = false;
                    if (slot.valid && slot.serial > displayed)
                    {
                        displayed = slot.serial;
                        frames += screen.present(2 * which, slot.timing);
                    }
                    else
                        latency::drop(slot.timing);
                }
                else
                {
                    last = GetTickCount64();
                    latency::Frame timing;
                    {
                        std::lock_guard guard(cb.lock);
                        ok(cb.status);
                        sample.Swap(cb.latest);
                        timing = cb.timing;
                        if (timing.session)
                            timing.picked = latency::Clock::now();
                    }
                    if (!sample)
                        continue;
                    if (screen.parallel)
                    {
                        for (auto &slot : slots)
                            if (!slot.busy)
                            {
                                slot.busy = true;
                                slot.serial = ++serial;
                                slot.timing = timing;
                                slot.input.Swap(sample);
                                SetEvent(slot.request);
                                break;
                            }
                        if (sample)
                            latency::drop(timing);
                    }
                    else
                    {
                        if (timing.session)
                            timing.buffer = latency::Clock::now();
                        LockedFrame frame(sample.Get(), screen.m);
                        bool rendered = screen.draw(frame.data, frame.size, timing);
                        frames += rendered;
                        if (!rendered)
                            latency::drop(timing);
                    }
                }
                auto now = GetTickCount64();
                if (now - start >= 1000)
                {
                    {
                        std::lock_guard guard(cb.lock);
                        inputRate = int(1000. * cb.arrivals / (now - start) + .5);
                        cb.arrivals = 0;
                    }
                    fps = int(1000. * frames / (now - start) + .5);
                    if (frames)
                        lastFrame = now;
                    if (now - lastFrame > 3500)
                        throw E_FAIL;
                    frames = 0;
                    start = now;
                }
            }
        }
        catch (HRESULT hr)
        {
            videoError = hr;
            for (int i = 0; i < 40 && !quit && id == mode && generation == boards::generation; i++)
                Sleep(100);
        }
    }
    CoUninitialize();
}
void play()
{
    auto generation = boards::generation.load();
    ComPtr<IMMDeviceEnumerator> devices;
    ok(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices)));
    auto input = findInput(devices.Get());
    ComPtr<IMMDevice> output;
    ok(devices->GetDefaultAudioEndpoint(eRender, eConsole, &output));
    ComPtr<IAudioClient> in, out;
    ok(input->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void **)in.GetAddressOf()));
    ok(output->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void **)out.GetAddressOf()));
    WAVEFORMATEX *fmt;
    ok(in->GetMixFormat(&fmt));
    std::unique_ptr<WAVEFORMATEX, decltype(&CoTaskMemFree)> freeFmt(fmt, CoTaskMemFree);
    std::unique_ptr<void, decltype(&CloseHandle)> event(CreateEvent(nullptr, FALSE, FALSE, nullptr),
                                                        CloseHandle);
    WAVEFORMATEX mix{WAVE_FORMAT_IEEE_FLOAT,
                     fmt->nChannels,
                     fmt->nSamplesPerSec,
                     DWORD(fmt->nSamplesPerSec * fmt->nChannels * 4),
                     WORD(fmt->nChannels * 4),
                     32,
                     0};
    fmt = &mix;
    ok(in->Initialize(AUDCLNT_SHAREMODE_SHARED,
                      AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM, 0, 0, fmt,
                      nullptr));
    ok(in->SetEventHandle(event.get()));
    ok(out->Initialize(AUDCLNT_SHAREMODE_SHARED,
                       AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 400000,
                       0, fmt, nullptr));
    ComPtr<IAudioCaptureClient> src;
    ComPtr<IAudioRenderClient> dst;
    ok(in->GetService(IID_PPV_ARGS(&src)));
    ok(out->GetService(IID_PPV_ARGS(&dst)));
    UINT32 cap;
    ok(out->GetBufferSize(&cap));
    ok(in->Start());
    bool running = false;
    while (!quit && generation == boards::generation)
    {
        if (WaitForSingleObject(event.get(), 500) != WAIT_OBJECT_0)
            throw E_FAIL;
        for (;;)
        {
            DWORD flags;
            UINT32 frames, pad;
            BYTE *a, *b;
            HRESULT hr = src->GetBuffer(&a, &frames, &flags, nullptr, nullptr);
            if (hr == AUDCLNT_S_BUFFER_EMPTY)
                break;
            ok(hr);
            ok(out->GetCurrentPadding(&pad));
            if (pad + frames <= cap)
            {
                ok(dst->GetBuffer(frames, &b));
                float gain = mute ? 0.f : volume.load() * .01f;
                bool silent = !gain || (flags & AUDCLNT_BUFFERFLAGS_SILENT);
                if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT))
                    processAudio(reinterpret_cast<const float *>(a), reinterpret_cast<float *>(b),
                                 frames * fmt->nChannels, gain);
                ok(dst->ReleaseBuffer(frames, silent ? AUDCLNT_BUFFERFLAGS_SILENT : 0));
                if (!running && pad + frames >= fmt->nSamplesPerSec / 60)
                {
                    ok(out->Start());
                    running = true;
                }
                if (running)
                {
                    audioState = 1;
                    audioError = 0;
                }
            }
            ok(src->ReleaseBuffer(frames));
        }
    }
    in->Stop();
    out->Stop();
}
void audio()
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    while (!quit)
    {
        try
        {
            play();
        }
        catch (HRESULT hr)
        {
            audioState = 0;
            audioError = hr;
            for (int i = 0; i < 30 && !quit; i++)
                Sleep(100);
        }
    }
    CoUninitialize();
}
void title()
{
    wchar_t text[512], info[128], sound[80];
    HRESULT hr = videoError;
    if (hr == MF_E_NO_MORE_TYPES)
        wcscpy_s(info, L"非対応の形式 / 右クリックで変更");
    else if (hr == DXGI_ERROR_UNSUPPORTED)
        wcscpy_s(info, L"Windows HDRを有効にしてください");
    else if (hr)
        swprintf_s(info, L"映像エラー %08X", unsigned(hr));
    else
        swprintf_s(info, L"受信 %d  描画 %d fps  %s", int(inputRate), int(fps),
                   tearing && vrr ? L"VRR許可" : L"VSync");
    int method = activeMethod;
    HRESULT failure = upscaleError;
    if (method == preferences::Nis)
        wcscat_s(info, (L"  NIS 4K " + std::to_wstring(preferences::nisSharpness.load()) + L"%").c_str());
    else if (method == preferences::Rtx)
        wcscat_s(info, L"  RTX VSR 要求中 4K");
    else if (FAILED(failure))
    {
        wchar_t reason[64];
        swprintf_s(reason, L"  %s 利用不可 (%08X) / 通常表示",
                   preferences::upscale == preferences::Rtx ? L"RTX VSR" : L"NIS", unsigned(failure));
        wcscat_s(info, reason);
    }
    if (audioError)
        swprintf_s(sound, L"音声エラー %08X", unsigned(audioError));
    else if (audioState && !mute)
        swprintf_s(sound, L"音量 %d%%", int(volume));
    else
        wcscpy_s(sound, mute ? L"消音" : L"音声準備中");
    swprintf_s(text, L"NV601 Viewer   |   %s   |   %s   |   %s   |   右クリックでメニュー", modes[mode].name, info,
               sound);
    auto serial = boards::current();
    SetWindowText(window, serial.empty() ? L"NV601 Viewer  |  ボードを選択してください (F4)"
                                         : (std::wstring(text) + L"   |   " + serial).c_str());
}
Options options{};
struct FullscreenCursor
{
    static constexpr UINT_PTR timer = 2;
    static constexpr UINT delay = 3000;
    POINT last{};
    ULONGLONG deadline{};
    bool hidden{};

    bool eligible(HWND h, bool full) const
    {
        return full && !options.dlg && !ai::panel && !latency::panel && GetForegroundWindow() == h && !IsIconic(h);
    }
    void reset(HWND h, bool arm)
    {
        KillTimer(h, timer);
        if (hidden && !GetCursor())
            SetCursor(LoadCursor(nullptr, IDC_ARROW));
        deadline = 0;
        hidden = false;
        GetCursorPos(&last);
        if (arm)
        {
            deadline = GetTickCount64() + delay;
            SetTimer(h, timer, delay, nullptr);
        }
    }
    void expire(HWND h, bool full)
    {
        if (!deadline || GetTickCount64() < deadline)
            return; // A previous WM_TIMER may already have been queued.
        KillTimer(h, timer);
        POINT p{};
        if (!eligible(h, full) || !GetCursorPos(&p) || WindowFromPoint(p) != h)
            return;
        if (!samePosition(p))
            reset(h, true);
        else
        {
            hidden = true;
            SetCursor(nullptr);
        }
    }
    bool samePosition(POINT p) const { return p.x == last.x && p.y == last.y; }
};
FullscreenCursor cursor;
void showPanel(bool isAI)
{
    cursor.reset(window, false);
    HWND panel = isAI ? ai::panel : options.dlg;
    if (panel)
    {
        SetForegroundWindow(panel);
        return;
    }
    if (isAI)
        panel = ai::panel =
            CreateDialog(GetModuleHandle(nullptr), MAKEINTRESOURCE(AI_DIALOG), window, ai::dialog);
    else
    {
        options = {};
        panel = CreateDialogParam(GetModuleHandle(nullptr), MAKEINTRESOURCE(SETTINGS), window, settingsProc,
                                  reinterpret_cast<LPARAM>(&options));
    }
    if (!panel)
        return;
    // Leave the middle of the preview clear and keep the two panels apart.
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfo(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &mi);
    RECT r{};
    GetWindowRect(panel, &r);
    int x = isAI ? std::max(mi.rcWork.left, mi.rcWork.right - (r.right - r.left) - 12) : mi.rcWork.left + 12;
    int y = mi.rcWork.top + 12;
    auto &position = isAI ? preferences::state.ai : preferences::state.settings;
    RECT candidate = position.rect;
    if (position.fits(candidate))
    {
        candidate.right = candidate.left + (r.right - r.left);
        candidate.bottom = candidate.top + (r.bottom - r.top);
        if (position.fits(candidate))
        {
            x = candidate.left;
            y = candidate.top;
        }
    }
    SetWindowPos(panel, HWND_TOP, x, y, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
}
constexpr UINT sizeCommand = 400;
constexpr int videoHeights[] = {720, 1080, 1440, 2160};
SIZE presetOuterSize{};

void resizeVideo(HWND h, int height)
{
    if (IsZoomed(h))
        ShowWindow(h, SW_RESTORE);
    MONITORINFO mi{sizeof(mi)};
    if (!GetMonitorInfo(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi))
        return;
    const RECT &work = mi.rcWork;
    // Measure again after resizing because the menu can wrap at high DPI.
    for (int pass = 0; pass < 3; ++pass)
    {
        RECT rect{}, client{};
        if (!GetWindowRect(h, &rect) || !GetClientRect(h, &client))
            return;
        LONG dx = height * 16 / 9 - client.right, dy = height - client.bottom;
        if (!dx && !dy)
            return;
        LONG w = rect.right - rect.left + dx, total = rect.bottom - rect.top + dy;
        LONG x = std::max(work.left, std::min(rect.left, work.right - w));
        LONG y = std::max(work.top, std::min(rect.top, work.bottom - total));
        presetOuterSize = {w, total};
        BOOL changed = SetWindowPos(h, nullptr, x, y, w, total, SWP_NOZORDER | SWP_NOACTIVATE);
        presetOuterSize = {};
        if (!changed)
            return;
    }
}

HMENU viewerMenu(HWND h, bool full)
{
    HMENU menu = CreatePopupMenu(), sizes = CreatePopupMenu();
    RECT client{};
    GetClientRect(h, &client);
    for (UINT i = 0; i < std::size(videoHeights); ++i)
    {
        int height = videoHeights[i], width = height * 16 / 9;
        wchar_t label[48];
        swprintf_s(label, L"%dp  (%d × %d)", height, width, height);
        bool current = !full && client.right == width && client.bottom == height;
        AppendMenu(sizes, MF_STRING | (current ? MF_CHECKED : 0), sizeCommand + i, label);
    }
    AppendMenu(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(sizes), L"画面サイズ変更");
    AppendMenu(menu, MF_STRING | (full ? MF_CHECKED : 0), VK_F11, L"フルスクリーン\tF11");
    AppendMenu(menu, MF_STRING, SETTINGS, L"設定\tF2");
    return menu;
}

LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM key, LPARAM l)
{
    if (preferences::suppressScreenSaver(msg, key))
        return 0;
    static WINDOWPLACEMENT wp{sizeof(wp)};
    static bool full = false;
    static HMENU bar = nullptr;
    switch (msg)
    {
    case WM_ACTIVATE:
        cursor.reset(h, full && LOWORD(key) != WA_INACTIVE && !options.dlg && !ai::panel && !latency::panel);
        return DefWindowProc(h, msg, key, l);
    case panelClosed:
        cursor.reset(h, cursor.eligible(h, full));
        return 0;
    case WM_MOUSEMOVE:
    {
        POINT p{};
        if (full && GetCursorPos(&p) && !cursor.samePosition(p))
            cursor.reset(h, cursor.eligible(h, full));
        return 0;
    }
    case WM_SETCURSOR:
        if (cursor.hidden && LOWORD(l) == HTCLIENT && cursor.eligible(h, full))
        {
            SetCursor(nullptr);
            return TRUE;
        }
        return DefWindowProc(h, msg, key, l);
    case WM_TIMER:
        if (key == FullscreenCursor::timer)
        {
            cursor.expire(h, full);
            return 0;
        }
        if (boards::current().empty())
        {
            auto devices = boards::connected();
            if (devices.size() == 1)
                boards::choose(devices.front());
        }
        title();
        return 0;
#ifdef CHECK_MODES
    case WM_APP:
        mode = int(key);
        return 0;
#endif
    case WM_GETMINMAXINFO:
    {
        // A 4K client plus window chrome can exceed the desktop tracking limit.
        auto &limit = reinterpret_cast<MINMAXINFO *>(l)->ptMaxTrackSize;
        limit.x = std::max(limit.x, presetOuterSize.cx);
        limit.y = std::max(limit.y, presetOuterSize.cy);
        return 0;
    }
    case WM_CONTEXTMENU:
    {
        POINT p{short(LOWORD(l)), short(HIWORD(l))};
        if (l == -1)
        {
            p = {16, 16};
            ClientToScreen(h, &p);
        }
        cursor.reset(h, false);
        HMENU menu = viewerMenu(h, full);
        UINT id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, h, nullptr);
        DestroyMenu(menu);
        if (id)
            SendMessage(h, WM_COMMAND, id, 0);
        cursor.reset(h, cursor.eligible(h, full));
        return 0;
    }
    case WM_COMMAND:
        key = LOWORD(key);
        if (key >= sizeCommand && key < sizeCommand + std::size(videoHeights))
        {
            if (full)
                SendMessage(h, WM_COMMAND, VK_F11, 0);
            resizeVideo(h, videoHeights[key - sizeCommand]);
            return 0;
        }
        break;
    case WM_LBUTTONDBLCLK:
        key = VK_F11;
        break;
    case WM_KEYDOWN:
        if (l & (1 << 30))
            return 0;
        break;
    case WM_WINDOWPOSCHANGED:
        if (!full && IsWindowVisible(h) && !IsIconic(h))
        {
            preferences::state.maximized = IsZoomed(h) != FALSE;
            preferences::state.normal.capture(h);
        }
        return DefWindowProc(h, msg, key, l);
    case WM_ENDSESSION:
        if (!key)
            return 0;
        [[fallthrough]];
    case WM_CLOSE:
        cursor.reset(h, false);
        preferences::state.settings.capture(options.dlg);
        preferences::state.ai.capture(ai::panel);
        preferences::save(h, volume.load());
        quit = true;
        return 0;
    default:
        return DefWindowProc(h, msg, key, l);
    }
    if (debugMode && key == VK_F6)
    {
        if (latency::panel)
            DestroyWindow(latency::panel);
        else
        {
            latency::panel = CreateDialog(GetModuleHandle(nullptr), MAKEINTRESOURCE(LAT_DIALOG), h, latency::dialog);
            if (latency::panel)
            {
                cursor.reset(h, false);
                ShowWindow(latency::panel, SW_SHOW);
            }
        }
        return 0;
    }
    if (key == BOARD_DIALOG || key == VK_F4)
    {
        cursor.reset(h, false);
        auto before = boards::generation.load();
        if (boards::pick(h) && before != boards::generation)
        {
            if (options.dlg)
                DestroyWindow(options.dlg);
            if (ai::panel)
                DestroyWindow(ai::panel);
        }
        cursor.reset(h, cursor.eligible(h, full));
        return 0;
    }
    if (key == AI_DIALOG || key == VK_F3)
        showPanel(true);
    if (key == SETTINGS || key == VK_F2)
        showPanel(false);
    if (key == 'M')
    {
        mute = !mute;
        if (options.dlg)
            CheckDlgButton(options.dlg, MUTEBOX, mute);
    }
    if (key == VK_F8)
    {
        bool enable = !(GetWindowLongPtr(h, GWL_EXSTYLE) & WS_EX_TOPMOST);
        if (SetWindowPos(h, enable ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE))
        {
            CheckMenuItem(full ? bar : GetMenu(h), VK_F8,
                          MF_BYCOMMAND | (enable ? MF_CHECKED : MF_UNCHECKED));
            if (!full)
                DrawMenuBar(h);
        }
        return 0;
    }
    if (key == VK_F11 || (full && key == VK_ESCAPE))
    {
        full = !full;
        if (full)
        {
            GetWindowPlacement(h, &wp);
            bar = GetMenu(h);
            SetMenu(h, nullptr);
            MONITORINFO mi{sizeof(mi)};
            GetMonitorInfo(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi);
            auto r = mi.rcMonitor;
            SetWindowLong(h, GWL_STYLE, WS_POPUP | WS_VISIBLE);
            SetWindowPos(h, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED);
        }
        else
        {
            SetWindowLong(h, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
            SetMenu(h, bar);
            SetWindowPlacement(h, &wp);
            SetWindowPos(h, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
        }
        cursor.reset(h, cursor.eligible(h, full));
    }
    title();
    return 0;
}
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR args, int)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(MFStartup(MF_VERSION)))
        return 1;
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_BAR_CLASSES | ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&controls);
    if (wcsncmp(args, L"--pixel ", 8) == 0)
    {
        int target = -1, previous = -1;
        wchar_t serial[201]{};
        if (swscanf_s(args + 8, L"%d %d %200ls", &target, &previous, serial, 201u) != 3)
            return ai::Read;
        int value = ai::worker(target, previous, serial);
        MFShutdown();
        CoUninitialize();
        return value;
    }
    auto devices = boards::connected();
    if (devices.size() == 1)
        boards::choose(devices.front());
    else if (devices.size() > 1 && !boards::pick(nullptr))
    {
        MFShutdown();
        CoUninitialize();
        return 0;
    }
    WNDCLASSEX wc{sizeof(wc)};
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    auto loadAppIcon = [inst](int width, int height) {
        return static_cast<HICON>(LoadImage(inst, MAKEINTRESOURCE(IDI_VIEWER), IMAGE_ICON,
                                            GetSystemMetrics(width), GetSystemMetrics(height), LR_SHARED));
    };
    wc.hIcon = loadAppIcon(SM_CXICON, SM_CYICON);
    wc.hIconSm = loadAppIcon(SM_CXSMICON, SM_CYSMICON);
    wc.style = CS_DBLCLKS;
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"NV601Viewer";
    RegisterClassEx(&wc);
    preferences::load();
    int argc = 0;
    if (auto argv = CommandLineToArgvW(GetCommandLineW(), &argc))
    {
        for (int i = 1; i < argc; ++i)
            if (wcscmp(argv[i], L"--debug-mode") == 0)
                debugMode = true;
        LocalFree(argv);
    }
    volume = preferences::state.percent;
    if (*args >= '0' && *args <= '9')
        mode = (*args - '0' + 9) % 10;
    if (wcsstr(args, L"mute"))
        mute = true;
    if (auto p = wcsstr(args, L"volume="))
        volume = std::clamp(_wtoi(p + 7), 0, 200);
    if (auto p = wcsstr(args, L"mode="))
        mode = std::clamp(_wtoi(p + 5), 0, int(std::size(modes)) - 1);
    RECT r{0, 0, 1280, 720};
    auto menu = CreateMenu();
    AppendMenu(menu, MF_STRING, BOARD_DIALOG, L"ボード選択 (F4)");
    AppendMenu(menu, MF_STRING, SETTINGS, L"映像設定・USB速度  (F2)");
    AppendMenu(menu, MF_STRING, 'M', L"消音切替  (M)");
    AppendMenu(menu, MF_STRING, VK_F8, L"常に手前に表示 (F8)");
    AppendMenu(menu, MF_STRING, VK_F11, L"全画面  (F11)");
    AppendMenu(menu, MF_STRING, AI_DIALOG, L"AI Pixel+  (F3)");
    if (debugMode)
        AppendMenu(menu, MF_STRING, VK_F6, L"遅延計測 (F6)");
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, TRUE, 0, GetDpiForSystem());
    window = CreateWindow(wc.lpszClassName, L"NV601 Viewer", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                          r.right - r.left, r.bottom - r.top, nullptr, menu, inst, nullptr);
    if (!window)
        return 2;
    auto &saved = preferences::state;
    RECT normal = saved.normal.rect;
    bool restore = saved.normal.fits(normal);
    if (restore)
        SetWindowPos(window, nullptr, normal.left, normal.top, normal.right - normal.left,
                     normal.bottom - normal.top, SWP_NOZORDER | SWP_NOACTIVATE);
    bool maximize = restore && saved.maximized;
    if (maximize)
        ShowWindow(window, SW_SHOWMAXIMIZED);
    else
        ShowWindow(window, SW_SHOWNORMAL);
    if (saved.topmost)
        SendMessage(window, WM_COMMAND, VK_F8, 0);
    if (!preferences::setPowerRequest(preferences::keepAwake))
        MessageBox(window, L"自動消灯とスリープを抑制できませんでした。", L"NV601 Viewer", MB_OK | MB_ICONWARNING);
    SetTimer(window, 1, 500, nullptr);
    std::thread v(video), a(audio);
#ifdef CHECK_MODES
    std::thread test([] {
        FILE *f = _wfopen(L"modes.log", L"w");
        for (int id : {0, 6, 7, 3, 5, 0, 7, 0})
        {
            PostMessage(window, WM_APP, id, 0);
            Sleep(3200);
            fprintf(f, "mode=%d in=%d rendered=%d video=%08X audio=%08X active=%d\n", id, int(inputRate),
                    int(fps), unsigned(videoError), unsigned(audioError), int(audioState));
            fflush(f);
        }
        fclose(f);
        PostMessage(window, WM_CLOSE, 0, 0);
    });
    test.detach();
#endif
    MSG msg;
    while (!quit && GetMessage(&msg, nullptr, 0, 0) > 0)
    {
        if (msg.message == WM_KEYDOWN && (msg.wParam == VK_F2 || msg.wParam == VK_F3 || msg.wParam == VK_F4 ||
                                          (debugMode && msg.wParam == VK_F6) || msg.wParam == VK_F8))
        {
            if (!(msg.lParam & (1 << 30)))
                SendMessage(window, WM_COMMAND, msg.wParam, 0);
            continue;
        }
        if ((options.dlg && IsDialogMessage(options.dlg, &msg)) ||
            (latency::panel && IsDialogMessage(latency::panel, &msg)) ||
            (ai::panel && IsDialogMessage(ai::panel, &msg)))
            continue;
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    preferences::setPowerRequest(false);
    quit = true;
    while (WaitForSingleObject(v.native_handle(), 10) == WAIT_TIMEOUT)
    {
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
            DispatchMessage(&msg);
    }
    v.join();
    a.join();
    DestroyWindow(window);
    MFShutdown();
    CoUninitialize();
    return 0;
}
