#include "tools/contact_sheet.h"

#include "capture/image.h"
#include "core/files.h"
#include "core/text.h"
#include "encode/frame_reader.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace {
constexpr double kEpsilon = 0.001;
constexpr double kSeekAhead = 3.0;           // seconds; closer targets are reached faster by decoding on
constexpr int kDefaultTileWidth = 480, kMaxDefaultWidth = 8192;
constexpr double kMaxDefaultPixels = 64e6;
constexpr int64_t kMaxPixels = 400'000'000;

struct Range { double from, to; };
struct Tile { double time; int64_t frame; Image image; };
struct Grid { int columns, rows, tileWidth, tileHeight; };

// Writes "2.200s" into the tile's top-left corner: white text on a darkened box.
void DrawLabel(Image& sheet, int left, int top, int tileWidth, double seconds) {
    std::wstring text = std::format(L"{:.3f}s", seconds);
    int fontHeight = std::clamp(tileWidth / 20, 11, 28), padding = std::max(2, fontHeight / 5);
    HDC dc = CreateCompatibleDC(nullptr);
    UniqueGdi<HFONT> font(CreateFontW(-fontHeight, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI"));
    HGDIOBJ oldFont = SelectObject(dc, font.get());
    SIZE size{};
    GetTextExtentPoint32W(dc, text.c_str(), (int)text.size(), &size);
    int width = std::min<int>(size.cx + padding * 2, tileWidth), height = size.cy + padding;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(info.bmiHeader), width, -height, 1, 32};
    void* bits = nullptr;
    UniqueGdi<HBITMAP> bitmap(CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0));
    if (bitmap) {
        HGDIOBJ oldBitmap = SelectObject(dc, bitmap.get());
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        TextOutW(dc, padding, padding / 2, text.c_str(), (int)text.size());
        GdiFlush();
        const uint8_t* coverage = (const uint8_t*)bits;  // white text: every channel holds the coverage
        for (int y = 0; y < height && top + y < sheet.height; ++y)
            for (int x = 0; x < width && left + x < sheet.width; ++x) {
                uint8_t* pixel = sheet.At(left + x, top + y);
                int ink = coverage[((size_t)y * width + x) * 4 + 1];
                for (int c = 0; c < 3; ++c) {
                    int dark = pixel[c] * 35 / 100;
                    pixel[c] = (uint8_t)(dark + (255 - dark) * ink / 255);
                }
            }
        SelectObject(dc, oldBitmap);
    }
    SelectObject(dc, oldFont);
    DeleteDC(dc);
}

int64_t ExpectedFrames(const SheetSpec& spec, Range range, double fps) {
    switch (spec.pick) {
    case SheetSpec::Pick::Every: return (int64_t)((range.to - range.from) * fps / spec.amount) + 1;
    case SheetSpec::Pick::Step: return (int64_t)std::floor((range.to - range.from) / spec.amount + 1e-6) + 1;
    default: return (int64_t)spec.amount;
    }
}

int ChooseTileWidth(const SheetSpec& spec, int64_t frames, int videoWidth, int videoHeight) {
    if (spec.tileWidth) return spec.tileWidth;
    int64_t columns = std::min<int64_t>(spec.columns, frames), rows = (frames + columns - 1) / columns;
    int width = std::min(videoWidth, kDefaultTileWidth);
    width = std::min(width, (int)((kMaxDefaultWidth - spec.gap * (columns + 1)) / columns));
    width = std::min(width, (int)std::sqrt(kMaxDefaultPixels / (double)(columns * rows) * videoWidth / videoHeight));
    return std::max(64, width);
}

// Collects the chosen frames, already scaled to the tile size.
class FramePicker {
public:
    FramePicker(FrameReader& reader, const SheetSpec& spec, Range range, int64_t expected)
        : reader_(reader), spec_(spec), range_(range), limit_(spec.rows > 0 ? (size_t)spec.columns * spec.rows : (size_t)spec.maxFrames) {
        width_ = ChooseTileWidth(spec, std::clamp<int64_t>(expected, 1, (int64_t)limit_), reader.Width(), reader.Height());
        height_ = std::max(1, (int)std::lround((double)width_ * reader.Height() / reader.Width()));
    }

    bool Run(int64_t expected, std::string& error) {
        reader_.Seek(range_.from);
        bool ok = spec_.pick == SheetSpec::Pick::Every ? PickEveryNth(error) : PickTimes(Targets(expected), error);
        if (!ok) return false;
        if (full_ && spec_.rows == 0) {
            error = std::format("more than {} frames selected; use a larger every or step, a smaller range, rows or max-frames", limit_);
            return false;
        }
        if (tiles.empty()) error = std::format("no frames between {:.3f} and {:.3f} s", range_.from, range_.to);
        return !tiles.empty();
    }

    std::vector<Tile> tiles;
    bool Truncated() const { return full_; }
    int TileWidth() const { return width_; }
    int TileHeight() const { return height_; }

private:
    std::vector<double> Targets(int64_t expected) const {
        // One more than fits is enough to notice that the sheet is full.
        std::vector<double> targets((size_t)std::min<int64_t>(expected, (int64_t)limit_ + 1));
        double step = spec_.pick == SheetSpec::Pick::Step ? spec_.amount : expected > 1 ? (range_.to - range_.from) / (double)(expected - 1) : 0;
        for (size_t i = 0; i < targets.size(); ++i) targets[i] = range_.from + step * (double)i;
        return targets;
    }

    bool Add(const Image& frame, double time) {
        if (tiles.size() >= limit_) {
            full_ = true;
            return false;
        }
        Tile tile{time, std::llround(time * reader_.Fps()), {}};
        ResizeImage(frame, tile.image, width_, height_);
        tiles.push_back(std::move(tile));
        return true;
    }

    bool CopyCurrent(Image& frame, std::string& error) {
        if (reader_.Copy(frame)) return true;
        error = "cannot read a decoded frame";
        return false;
    }

    bool PickEveryNth(std::string& error) {
        Image frame;
        for (int64_t index = 0;;) {
            auto result = reader_.Next(error);
            if (result == FrameReader::Result::Failed) return false;
            if (result == FrameReader::Result::End || reader_.Time() > range_.to + kEpsilon) return true;
            if (reader_.Time() < range_.from - kEpsilon || index++ % (int64_t)spec_.amount != 0) continue;
            if (!CopyCurrent(frame, error)) return false;
            if (!Add(frame, reader_.Time())) return true;
        }
    }

    bool PickTimes(const std::vector<double>& targets, std::string& error) {
        const double half = 0.5 / reader_.Fps();
        Image frame;
        double lastTime = -1;
        bool lastUsed = true;
        for (size_t i = 0; i < targets.size();) {
            auto result = reader_.Next(error);
            if (result == FrameReader::Result::Failed) return false;
            if (result == FrameReader::Result::End) {
                // The end of the range is one frame after the last one: that frame stands in for it.
                if (!lastUsed && targets[i] - lastTime <= 4 * half) {
                    if (!CopyCurrent(frame, error)) return false;
                    Add(frame, lastTime);
                }
                return true;
            }
            lastTime = reader_.Time();
            lastUsed = lastTime >= targets[i] - half;
            if (!lastUsed) continue;
            if (!CopyCurrent(frame, error)) return false;
            if (!Add(frame, lastTime)) return true;
            while (i < targets.size() && targets[i] <= lastTime + half) ++i;
            if (i < targets.size() && targets[i] - lastTime > kSeekAhead) reader_.Seek(targets[i]);
        }
        return true;
    }

    FrameReader& reader_;
    const SheetSpec& spec_;
    Range range_;
    size_t limit_;
    int width_ = 0, height_ = 0;
    bool full_ = false;
};

bool Compose(const SheetSpec& spec, const Grid& grid, const std::vector<Tile>& tiles, Image& sheet, std::string& error) {
    int64_t width = (int64_t)grid.columns * (grid.tileWidth + spec.gap) + spec.gap, height = (int64_t)grid.rows * (grid.tileHeight + spec.gap) + spec.gap;
    if (width > 32768 || height > 65535 || width * height > kMaxPixels) {
        error = std::format("the sheet would be too large ({}x{}); use a smaller width or fewer frames", width, height);
        return false;
    }
    sheet.Reset((int)width, (int)height);
    sheet.Fill(spec.background);
    for (size_t i = 0; i < tiles.size(); ++i) {
        int left = spec.gap + (int)(i % grid.columns) * (grid.tileWidth + spec.gap), top = spec.gap + (int)(i / grid.columns) * (grid.tileHeight + spec.gap);
        Placement at;
        at.x = left;
        at.y = top;
        at.clip = {0, 0, sheet.width, sheet.height};
        DrawImage(sheet, tiles[i].image, at);
        if (spec.labels) DrawLabel(sheet, left, top, grid.tileWidth, tiles[i].time);
    }
    return true;
}
}  // namespace

std::wstring SheetPath(const std::wstring& video, size_t index, size_t count) {
    return WithSuffix(video, L".sheet" + (count > 1 ? std::to_wstring(index + 1) : L"") + L".png");
}

bool MakeContactSheet(const std::wstring& video, const SheetSpec& spec, std::wstring& output, bool replace, const PreviewFile& preview, JsonObject& result, std::string& error) {
    std::wstring source = FullPath(video), target = FullPath(output.empty() ? SheetPath(video, 0, 1) : output);
    if (!CheckSheetRange(spec, error)) return false;
    if (SameFile(source, target) || (!preview.path.empty() && (SameFile(source, preview.path) || SameFile(target, preview.path)))) {
        error = "the video, the sheet and the preview must be different files";
        return false;
    }
    FrameReader reader;
    if (!reader.Open(source, error)) return false;
    if (spec.from >= reader.Duration() - kEpsilon) {
        error = std::format("the range starts after the end of the video ({:.3f} s)", reader.Duration());
        return false;
    }
    Range range{spec.from, std::min(spec.to.value_or(reader.Duration()), reader.Duration())};
    int64_t expected = ExpectedFrames(spec, range, reader.Fps());
    FramePicker picker(reader, spec, range, expected);
    if (!picker.Run(expected, error)) return false;

    int count = (int)picker.tiles.size();
    Grid grid{spec.columns, spec.rows, picker.TileWidth(), picker.TileHeight()};
    if (grid.rows == 0) {
        grid.columns = std::min(spec.columns, count);
        grid.rows = (count + grid.columns - 1) / grid.columns;
    }
    Image sheet;
    if (!Compose(spec, grid, picker.tiles, sheet, error)) return false;
    if (!(replace ? SavePng(target, sheet) : SaveNewPng(target, sheet))) {
        error = "cannot write " + Utf8(target);
        return false;
    }

    output = target;

    JsonArray times, frames;
    for (auto& tile : picker.tiles) {
        times.Raw(std::format("{:.3f}", tile.time));
        frames.Raw(std::to_string(tile.frame));
    }
    result.Text("output", target).Text("source", source).Int("frame_count", count).Int("columns", grid.columns).Int("rows", grid.rows)
        .Int("tile_width", grid.tileWidth).Int("tile_height", grid.tileHeight).Int("width", sheet.width).Int("height", sheet.height)
        .Real("from", range.from).Real("to", range.to);
    if (spec.to && *spec.to > reader.Duration() + kEpsilon) result.Bool("to_clamped", true);
    if (spec.pick == SheetSpec::Pick::Step) result.Real("step_seconds", spec.amount, 4);
    else result.Int(spec.pick == SheetSpec::Pick::Every ? "every" : "count", (int64_t)spec.amount);
    result.Real("fps", reader.Fps()).Real("duration", reader.Duration()).Int("source_width", reader.Width()).Int("source_height", reader.Height());
    if (picker.Truncated()) result.Bool("truncated", true);
    result.Raw("timestamps", times.Str()).Raw("frames", frames.Str());
    if (!preview.path.empty()) {
        std::wstring path = FullPath(preview.path);
        if (SavePng(path, FitInside(sheet, preview.maxSide, preview.maxSide))) result.Text("preview", path);
    }
    return true;
}
