// Both sample peaks travel together so a timer tick cannot split a packet.
struct Peaks
{
    float input{}, output{};
};
std::atomic<Peaks> pending{};
static_assert(std::atomic<Peaks>::is_always_lock_free);
std::atomic<bool> clipped{};
void processAudio(const float *src, float *dst, UINT32 count, float gain)
{
    float peak = 0;
    for (UINT32 i = 0; i < count; ++i)
    {
        peak = std::max(peak, std::abs(src[i]));
        dst[i] = std::clamp(src[i] * gain, -1.f, 1.f);
    }
    float out = peak * gain;
    if (out > 1.f)
        clipped = true;
    auto prev = pending.load();
    while (!pending.compare_exchange_weak(
        prev, Peaks{std::max(prev.input, peak), std::max(prev.output, std::min(out, 1.f))}))
    {
    }
}
struct Meter
{
    Peaks value{};
    ULONGLONG clipUntil{};
    void update()
    {
        value = pending.exchange(Peaks{});
        if (clipped.exchange(false))
            clipUntil = GetTickCount64() + 1000;
    }
    void draw(const DRAWITEMSTRUCT &item)
    {
        int w = item.rcItem.right, h = item.rcItem.bottom;
        auto dc = CreateCompatibleDC(item.hDC);
        auto bitmap = CreateCompatibleBitmap(item.hDC, w, h);
        auto old = SelectObject(dc, bitmap);
        SelectObject(dc, (HFONT)SendMessage(item.hwndItem, WM_GETFONT, 0, 0));
        SetBkMode(dc, TRANSPARENT);
        auto fill = [&](int x, int y, int x2, int y2, COLORREF color) {
            if (x2 <= x)
                return;
            RECT r{x, y, x2, y2};
            SetDCBrushColor(dc, color);
            FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
        };
        auto text = [&](int x, int y, int x2, int y2, const wchar_t *s, UINT align, COLORREF color) {
            RECT r{x, y, x2, y2};
            SetTextColor(dc, color);
            DrawText(dc, s, -1, &r, DT_SINGLELINE | DT_VCENTER | align);
        };
        const int left = w * 16 / 100, right = w * 82 / 100;
        auto pos = [&](float db) {
            return left + int((right - left) * std::clamp((db + 60.f) / 60.f, 0.f, 1.f) + .5f);
        };
        auto fg = GetSysColor(COLOR_BTNTEXT);
        fill(0, 0, w, h, GetSysColor(COLOR_BTNFACE));
        text(0, 0, left, h / 3, L"dBFS", DT_LEFT, fg);
        for (int db : {-60, -48, -36, -24, -12, -3, 0})
        {
            int x = pos(float(db));
            text(x - w / 25, 0, x + w / 25, h / 3, std::to_wstring(db).c_str(), DT_CENTER, fg);
        }
        auto row = [&](int line, const wchar_t *label, float amplitude, bool clip) {
            int top = h * line / 3, bottom = h * (line + 1) / 3;
            float db = amplitude > 0 ? 20.f * std::log10(amplitude) : -INFINITY;
            text(0, top, left, bottom, label, DT_LEFT, fg);
            auto zone = [&](int from, int to, COLORREF dim, COLORREF lit) {
                int y = top + h / 18, y2 = bottom - h / 18;
                fill(from, y, to, y2, dim);
                fill(from, y, std::min(to, pos(db)), y2, lit);
            };
            zone(left, pos(-12), RGB(26, 61, 53), RGB(36, 198, 120));
            zone(pos(-12), pos(-3), RGB(97, 78, 28), RGB(255, 205, 37));
            zone(pos(-3), right, RGB(106, 39, 44), RGB(255, 65, 68));
            wchar_t num[32];
            swprintf_s(num, L"%.1f", db);
            text(right, top, w, bottom,
                 clip            ? L"CLIP"
                 : amplitude > 0 ? num
                                 : L"−∞",
                 DT_RIGHT, clip || db >= -3 ? RGB(208, 35, 49) : fg);
        };
        row(1, L"入力", value.input, false);
        row(2, L"調整後", value.output, GetTickCount64() < clipUntil);
        BitBlt(item.hDC, 0, 0, w, h, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old);
        DeleteObject(bitmap);
        DeleteDC(dc);
    }
};
