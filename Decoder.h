#include "include/dynlink_cuda.h"
#include "include/dynlink_nvcuvid.h"

#include <mutex>
inline std::mutex interop;

struct Decoder
{
    CUcontext ctx{};
    CUvideodecoder dec{};
    CUvideoparser parser{};
    CUgraphicsResource res[2]{};
    unsigned width, height;
    int index = -1;
    CUresult status{};
    template <class T> static T *load(HMODULE lib, const char *name)
    {
        auto f = GetProcAddress(lib, name);
        if (!f)
            throw HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
        return reinterpret_cast<T *>(f);
    }
    inline static HMODULE cuda = LoadLibraryExW(L"nvcuda.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    inline static HMODULE vid = LoadLibraryExW(L"nvcuvid.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
#define FN(lib, f) t##f *f = load<t##f>(lib, #f)
    FN(cuda, cuInit);
    FN(cuda, cuCtxCreate_v2);
    FN(cuda, cuCtxDestroy_v2);
    FN(cuda, cuGraphicsD3D11RegisterResource);
    FN(cuda, cuGraphicsMapResources);
    FN(cuda, cuGraphicsUnmapResources);
    FN(cuda, cuGraphicsUnregisterResource);
    FN(cuda, cuGraphicsSubResourceGetMappedArray);
    FN(cuda, cuMemcpy2D_v2);
    FN(vid, cuvidCreateDecoder);
    FN(vid, cuvidDestroyDecoder);
    FN(vid, cuvidCreateVideoParser);
    FN(vid, cuvidDestroyVideoParser);
    FN(vid, cuvidParseVideoData);
    FN(vid, cuvidDecodePicture);
    FN(vid, cuvidMapVideoFrame64);
    FN(vid, cuvidUnmapVideoFrame64);
#undef FN
    static void check(CUresult r)
    {
        if (r)
            throw HRESULT(0xA0010000 | r);
    }
    static int CUDAAPI sequence(void *user, CUVIDEOFORMAT *fmt)
    {
        auto &s = *(Decoder *)user;
        if (s.dec)
            return 4;
        CUVIDDECODECREATEINFO d{};
        d.CodecType = fmt->codec;
        d.ulCreationFlags = cudaVideoCreate_PreferCUVID;
        d.ChromaFormat = fmt->chroma_format;
        d.ulWidth = fmt->coded_width;
        d.ulHeight = fmt->coded_height;
        d.ulTargetWidth = s.width;
        d.ulTargetHeight = s.height;
        d.ulNumDecodeSurfaces = 4;
        d.ulNumOutputSurfaces = 2;
        d.DeinterlaceMode = cudaVideoDeinterlaceMode_Weave;
        s.status = s.cuvidCreateDecoder(&s.dec, &d);
        return s.status ? 0 : 4;
    }
    static int CUDAAPI picture(void *user, CUVIDPICPARAMS *p)
    {
        auto &s = *(Decoder *)user;
        s.index = p->CurrPicIdx;
        s.status = s.cuvidDecodePicture(s.dec, p);
        return !s.status;
    }
    void open(unsigned w, unsigned h, ID3D11Texture2D *y, ID3D11Texture2D *uv)
    {
        width = w;
        height = h;
        check(cuInit(0));
        check(cuCtxCreate_v2(&ctx, 4, 0));
        std::lock_guard lock(interop);
        check(cuGraphicsD3D11RegisterResource(res, y, 0));
        check(cuGraphicsD3D11RegisterResource(res + 1, uv, 0));
        CUVIDPARSERPARAMS p{};
        p.CodecType = cudaVideoCodec_JPEG;
        p.ulMaxNumDecodeSurfaces = 4;
        p.pUserData = this;
        p.pfnSequenceCallback = sequence;
        p.pfnDecodePicture = picture;
        check(cuvidCreateVideoParser(&parser, &p));
    }
    bool decode(BYTE *ptr, DWORD size)
    {
        index = -1;
        CUVIDSOURCEDATAPACKET packet{};
        packet.payload = ptr;
        packet.payload_size = size;
        packet.flags = CUVID_PKT_ENDOFPICTURE;
        auto r = cuvidParseVideoData(parser, &packet);
        check(status);
        if (r || index < 0)
            return false;
        CUVIDPROCPARAMS params{};
        params.progressive_frame = 1;
        unsigned long long base;
        unsigned pitch;
        check(cuvidMapVideoFrame64(dec, index, &base, &pitch, &params));
        std::lock_guard lock(interop);
        check(cuGraphicsMapResources(2, res, nullptr));
        for (int i = 0; i < 2; i++)
        {
            CUDA_MEMCPY2D copy{};
            copy.srcMemoryType = CU_MEMORYTYPE_DEVICE;
            copy.srcDevice = base + i * height * pitch;
            copy.srcPitch = pitch;
            copy.dstMemoryType = CU_MEMORYTYPE_ARRAY;
            check(cuGraphicsSubResourceGetMappedArray(&copy.dstArray, res[i], 0, 0));
            copy.WidthInBytes = width;
            copy.Height = height >> i;
            check(cuMemcpy2D_v2(&copy));
        }
        check(cuGraphicsUnmapResources(2, res, nullptr));
        check(cuvidUnmapVideoFrame64(dec, base));
        return true;
    }
    ~Decoder()
    {
        if (parser)
            cuvidDestroyVideoParser(parser);
        if (dec)
            cuvidDestroyDecoder(dec);
        std::lock_guard lock(interop);
        for (auto r : res)
            if (r)
                cuGraphicsUnregisterResource(r);
        if (ctx)
            cuCtxDestroy_v2(ctx);


    }
};
