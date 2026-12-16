#pragma once
#include <d3d11_4.h>


struct VideoUpscaler
{
    ComPtr<ID3D11Texture2D> input, output;
    ComPtr<ID3D11ShaderResourceView> result;
    ComPtr<ID3D11VideoContext> context;
    ComPtr<ID3D11VideoProcessor> processor;
    ComPtr<ID3D11VideoProcessorInputView> src;
    ComPtr<ID3D11VideoProcessorOutputView> dst;
    ComPtr<ID3D11PixelShader> copy;
    UINT frame{};

    void open(ID3D11Device* gpu, ID3D11DeviceContext* dc, Mode m)
    {
        bool hdr = m.format == MFVideoFormat_P010;
        if (m.format != MFVideoFormat_NV12 && !hdr)
            throw DXGI_ERROR_UNSUPPORTED;
        D3D11_TEXTURE2D_DESC t{};
        t.Width = m.w;
        t.Height = m.h;
        t.ArraySize = t.MipLevels = t.SampleDesc.Count = 1;
        t.Format = hdr ? DXGI_FORMAT_P010 : DXGI_FORMAT_NV12;
        t.BindFlags = D3D11_BIND_DECODER;
        ok(gpu->CreateTexture2D(&t, nullptr, &input));
        t.Width = 3840;
        t.Height = 2160;
        t.Format = hdr ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM;
        t.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        ok(gpu->CreateTexture2D(&t, nullptr, &output));
        ok(gpu->CreateShaderResourceView(output.Get(), nullptr, &result));
        copy = makeCopyShader(gpu);
        ComPtr<IDXGIDevice> dx;
        ComPtr<IDXGIAdapter> adapter;
        DXGI_ADAPTER_DESC desc{};
        ok(gpu->QueryInterface(IID_PPV_ARGS(&dx)));
        ok(dx->GetAdapter(&adapter));
        ok(adapter->GetDesc(&desc));
        if (desc.VendorId != 0x10de) throw DXGI_ERROR_UNSUPPORTED;
        ComPtr<ID3D11VideoDevice> device;
        ok(gpu->QueryInterface(IID_PPV_ARGS(&device)));
        ok(dc->QueryInterface(IID_PPV_ARGS(&context)));
        D3D11_VIDEO_PROCESSOR_CONTENT_DESC content{};
        content.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
        content.InputWidth = m.w;
        content.InputHeight = m.h;
        content.InputFrameRate = content.OutputFrameRate = {UINT(m.rate), 1};
        content.OutputWidth = t.Width;
        content.OutputHeight = t.Height;
        content.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
        ComPtr<ID3D11VideoProcessorEnumerator> formats;
        ok(device->CreateVideoProcessorEnumerator(&content, &formats));
        ok(device->CreateVideoProcessor(formats.Get(), 0, &processor));
        D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC i{};
        i.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
        ok(device->CreateVideoProcessorInputView(input.Get(), formats.Get(), &i, &src));
        D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC o{};
        o.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
        ok(device->CreateVideoProcessorOutputView(output.Get(), formats.Get(), &o, &dst));
        context->VideoProcessorSetStreamAutoProcessingMode(processor.Get(), 0, FALSE);
        if (hdr)
        {
            constexpr auto in = DXGI_COLOR_SPACE_YCBCR_STUDIO_G2084_LEFT_P2020;
            constexpr auto out = DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
            ComPtr<ID3D11VideoProcessorEnumerator1> caps;
            ok(formats.As(&caps));
            BOOL supported = FALSE;
            ok(caps->CheckVideoProcessorFormatConversion(DXGI_FORMAT_P010, in, t.Format, out, &supported));
            if (!supported) throw DXGI_ERROR_UNSUPPORTED;
            ComPtr<ID3D11VideoContext1> ctx;
            ok(context.As(&ctx));
            ctx->VideoProcessorSetStreamColorSpace1(processor.Get(), 0, in);
            ctx->VideoProcessorSetOutputColorSpace1(processor.Get(), out);
        }
        else
        {
            D3D11_VIDEO_PROCESSOR_COLOR_SPACE yuv{}, rgb{};
            yuv.YCbCr_Matrix = 1;
            yuv.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
            rgb.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_0_255;
            context->VideoProcessorSetStreamColorSpace(processor.Get(), 0, &yuv);
            context->VideoProcessorSetOutputColorSpace(processor.Get(), &rgb);
        }
        // NVIDIA PPE stream extension, as used by Chromium's ToggleNvidiaVpSuperResolution.
        constexpr GUID ppe{0xd43ce1b3,0x1f4b,0x48ac,{0xba,0xee,0xc3,0xc2,0x53,0x75,0xe6,0xf7}};
        UINT request[]{1, 2, 1}; // version, super resolution, enable
        HRESULT hr = context->VideoProcessorSetStreamExtension(processor.Get(), 0, &ppe, sizeof request, request);
        if (hr != S_OK) throw FAILED(hr) ? hr : E_FAIL;
    }
    HRESULT run(ID3D11DeviceContext* dc, BYTE* data, UINT pitch)
    {
        ID3D11ShaderResourceView* empty = nullptr;
        dc->PSSetShaderResources(0, 1, &empty);
        dc->UpdateSubresource(input.Get(), 0, nullptr, data, pitch, 0);
        D3D11_VIDEO_PROCESSOR_STREAM stream{};
        stream.Enable = TRUE;
        stream.pInputSurface = src.Get();
        stream.InputFrameOrField = frame;
        return context->VideoProcessorBlt(processor.Get(), dst.Get(), frame++, 1, &stream);
    }
};
