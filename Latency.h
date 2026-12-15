#pragma once
#include <chrono>
#include <mutex>

namespace latency
{
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
double ms(Time start, Time end)
{
    return std::chrono::duration<double, std::milli>(end - start).count();
}

struct Frame
{
    unsigned session{};
    Time received{}, picked{}, buffer{}, processing{}, ready{};
};
struct Metric
{
    double sum{}, peak{};
    uint64_t count{};
    void add(double value)
    {
        sum += value;
        peak = std::max(peak, value);
        ++count;
    }
};
enum Row { Submit, Wait, Buffer, Prepare, Draw, Present, Interval, Rows };
struct Stats
{
    Metric rows[Rows]{};
    uint64_t received{}, dropped{};
    Time last{};
};
Stats stats;
std::mutex mutex;
std::atomic<unsigned> session{};
HWND panel{};

void reset(bool enable, bool onlyIfActive = false)
{
    static unsigned next{};
    std::lock_guard guard(mutex);
    if (onlyIfActive && !session)
        return;
    stats = {};
    session = enable ? ++next : 0;
}

Frame arrival(const Frame &previous, bool replaced)
{
    Frame f;
    f.session = session.load();
    if (!f.session)
        return f;
    f.received = Clock::now();
    std::lock_guard guard(mutex);
    if (session == f.session)
    {
        if (stats.received++)
            stats.rows[Interval].add(ms(stats.last, f.received));
        stats.last = f.received;
        if (replaced && previous.session == f.session)
            ++stats.dropped;
    }
    return f;
}

void drop(const Frame &f)
{
    if (!f.session)
        return;
    std::lock_guard guard(mutex);
    if (session == f.session)
        ++stats.dropped;
}

void submitted(const Frame &f, Time submit, Time returned)
{
    std::lock_guard guard(mutex);
    if (session != f.session)
        return;
    stats.rows[Submit].add(ms(f.received, submit));
    stats.rows[Wait].add(ms(f.received, f.picked));
    stats.rows[Buffer].add(ms(f.buffer, f.processing));
    stats.rows[Prepare].add(ms(f.processing, f.ready));
    stats.rows[Present].add(ms(submit, returned));
}

// Skip a GPU sample if the previous result is still pending. Never flush or wait.
struct GpuTimer
{
    ComPtr<ID3D11Query> frequency, start, finish;
    unsigned pending{};
    bool unavailable{};

    bool begin(ID3D11Device *device, ID3D11DeviceContext *dc, unsigned id)
    {
        if (!id || unavailable)
            return false;
        if (!frequency)
        {
            D3D11_QUERY_DESC range{D3D11_QUERY_TIMESTAMP_DISJOINT};
            D3D11_QUERY_DESC stamp{D3D11_QUERY_TIMESTAMP};
            unavailable = FAILED(device->CreateQuery(&range, &frequency)) ||
                          FAILED(device->CreateQuery(&stamp, &start)) ||
                          FAILED(device->CreateQuery(&stamp, &finish));
            if (unavailable)
                return false;
        }
        if (pending)
        {
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT data{};
            UINT64 a{}, b{};
            constexpr UINT flags = D3D11_ASYNC_GETDATA_DONOTFLUSH;
            if (dc->GetData(frequency.Get(), &data, sizeof(data), flags) != S_OK ||
                dc->GetData(start.Get(), &a, sizeof(a), flags) != S_OK ||
                dc->GetData(finish.Get(), &b, sizeof(b), flags) != S_OK)
                return false;
            if (!data.Disjoint && data.Frequency && b >= a)
            {
                std::lock_guard guard(mutex);
                if (session == pending)
                    stats.rows[Draw].add(1000.0 * (b - a) / data.Frequency);
            }
        }
        pending = id;
        dc->Begin(frequency.Get());
        dc->End(start.Get());
        return true;
    }
    void end(ID3D11DeviceContext *dc)
    {
        dc->End(finish.Get());
        dc->End(frequency.Get());
    }
};

void refresh(HWND dlg)
{
    Stats s;
    {
        std::lock_guard guard(mutex);
        s = stats;
    }
    wchar_t text[160];
    swprintf_s(text, L"受信 %llu    提出 %llu    破棄 %llu    GPU 計測 %llu",
               s.received, s.rows[Submit].count, s.dropped, s.rows[Draw].count);
    SetDlgItemText(dlg, LAT_COUNTS, text);
    for (int i = 0; i < Rows; ++i)
    {
        const auto &metric = s.rows[i];
        for (int col = 0; col < 2; ++col)
        {
            if (metric.count)
                swprintf_s(text, L"%.3f", col ? metric.peak : metric.sum / metric.count);
            SetDlgItemText(dlg, LAT_FIRST + 2 * i + col, metric.count ? text : L"—");
        }
    }
}

INT_PTR CALLBACK dialog(HWND dlg, UINT msg, WPARAM w, LPARAM)
{
    if (preferences::suppressScreenSaver(msg, w))
        return TRUE;
    if (msg == WM_INITDIALOG || (msg == WM_COMMAND && LOWORD(w) == LAT_RESET))
    {
        reset(true);
        refresh(dlg);
        SetTimer(dlg, 1, 500, nullptr);
        return TRUE;
    }
    if (msg == WM_TIMER)
    {
        refresh(dlg);
        return TRUE;
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && LOWORD(w) == IDCANCEL))
    {
        DestroyWindow(dlg);
        return TRUE;
    }
    if (msg == WM_NCDESTROY)
    {
        reset(false);
        panel = nullptr;
        PostMessage(window, panelClosed, 0, 0);
    }
    return FALSE;
}
}
