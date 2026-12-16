#pragma once
#include "include/NIS/NIS_Config.h"
#include "dist/NisSDR.inc"
#include "dist/NisPQ.inc"

inline ComPtr<ID3D11PixelShader> makeCopyShader(ID3D11Device* gpu)
{
    ComPtr<ID3D11PixelShader> copy;
    const char source[] = R"(
        Texture2D image : register(t0);
        SamplerState linearClamp : register(s0);
        float4 main(float4 pos:SV_Position, float2 uv:TEXCOORD):SV_Target {
            return float4(image.Sample(linearClamp, uv).rgb, 1);
        })";
    ComPtr<ID3DBlob> ps;
    ok(D3DCompile(source, sizeof(source)-1, nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, &ps, nullptr));
    ok(gpu->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &copy));
    return copy;
}

struct NisUpscaler
{
    static constexpr UINT width = 3840, height = 2160;
    ComPtr<ID3D11ComputeShader> scaler;
    ComPtr<ID3D11PixelShader> copy;
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11RenderTargetView> input;
    ComPtr<ID3D11ShaderResourceView> rgb, scale, usm, result;
    ComPtr<ID3D11UnorderedAccessView> output;
    int sharpness = -1;

    void open(ID3D11Device *gpu, Mode m, bool hdr)
    {
        ok(gpu->CreateComputeShader(hdr ? nisPQ : nisSDR, hdr ? sizeof(nisPQ) : sizeof(nisSDR), nullptr, &scaler));
        copy = makeCopyShader(gpu);

        D3D11_BUFFER_DESC buffer{};
        buffer.ByteWidth = sizeof(NISConfig);
        buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        ok(gpu->CreateBuffer(&buffer, nullptr, &constants));

        D3D11_TEXTURE2D_DESC t{};
        t.ArraySize = t.MipLevels = t.SampleDesc.Count = 1;
        t.Width = m.w;
        t.Height = m.h;
        t.Format = hdr ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
        t.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> tex;
        ok(gpu->CreateTexture2D(&t, nullptr, &tex));
        ok(gpu->CreateRenderTargetView(tex.Get(), nullptr, &input));
        ok(gpu->CreateShaderResourceView(tex.Get(), nullptr, &rgb));

        t.Width = width;
        t.Height = height;
        t.Format = hdr ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM;
        t.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;
        ok(gpu->CreateTexture2D(&t, nullptr, &tex));
        ok(gpu->CreateUnorderedAccessView(tex.Get(), nullptr, &output));
        ok(gpu->CreateShaderResourceView(tex.Get(), nullptr, &result));

        t.Width = kFilterSize / 4;
        t.Height = kPhaseCount;
        t.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
        t.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        t.Usage = D3D11_USAGE_IMMUTABLE;
        auto coefficients = [&](const void *data, ID3D11ShaderResourceView **view) {
            D3D11_SUBRESOURCE_DATA init{data, sizeof(coef_scale[0]), 0};
            ok(gpu->CreateTexture2D(&t, &init, &tex));
            ok(gpu->CreateShaderResourceView(tex.Get(), nullptr, view));
        };
        coefficients(coef_scale, &scale);
        coefficients(coef_usm, &usm);
    }

    // Convert the full input to RGB before scaling. Letterbox only the final image.
    void run(ID3D11DeviceContext *dc, Mode m, bool hdr, int level)
    {
        if (level != sharpness)
        {
            NISConfig config{};
            if (!NVScalerUpdateConfig(config, level / 100.f, 0, 0, m.w, m.h, m.w, m.h,
                                      0, 0, width, height, width, height, hdr ? NISHDRMode::PQ : NISHDRMode::None))
                throw E_INVALIDARG;
            dc->UpdateSubresource(constants.Get(), 0, nullptr, &config, 0, 0);
            sharpness = level;
        }
        D3D11_VIEWPORT vp{0, 0, float(m.w), float(m.h), 0, 1};
        dc->RSSetViewports(1, &vp);
        dc->OMSetRenderTargets(1, input.GetAddressOf(), nullptr);
        dc->Draw(3, 0);
        dc->OMSetRenderTargets(0, nullptr, nullptr);

        ID3D11ShaderResourceView *resources[] = {rgb.Get(), scale.Get(), usm.Get()};
        dc->CSSetShader(scaler.Get(), nullptr, 0);
        dc->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
        dc->CSSetShaderResources(0, 3, resources);
        dc->CSSetUnorderedAccessViews(0, 1, output.GetAddressOf(), nullptr);
        constexpr UINT blockW = NISOptimizer{}.GetOptimalBlockWidth();
        constexpr UINT blockH = NISOptimizer{}.GetOptimalBlockHeight();
        static_assert(width % blockW == 0 && height % blockH == 0);
        dc->Dispatch(width / blockW, height / blockH, 1);
        ID3D11UnorderedAccessView *none = nullptr;
        dc->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
        ID3D11ShaderResourceView *empty[3]{};
        dc->CSSetShaderResources(0, 3, empty);
        dc->PSSetShader(copy.Get(), nullptr, 0);
        dc->PSSetShaderResources(0, 1, result.GetAddressOf());
    }
};
