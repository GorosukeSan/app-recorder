#include "gui/layout.h"

#include "gui/resource.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr double kPadding = 12, kGap = 8, kRow = 24, kText = 15, kButtons = 36;
constexpr double kGroup = 20 + 3 * kRow + 2 * kGap + 10;  // caption, three rows, bottom
constexpr double kLabel = 90;

struct Box {
    double x, y, w, h;
    Box Row(int index) const { return {x + kPadding, y + 20 + index * (kRow + kGap), w - 2 * kPadding, kRow}; }  // inside a group
};

class Placer {
public:
    explicit Placer(double unit) : unit_(unit) {}
    void Put(int id, Box box) {
        auto pixels = [&](double value) { return (LONG)std::lround(value * unit_); };
        rects[id] = {pixels(box.x), pixels(box.y), pixels(box.x + box.w), pixels(box.y + box.h)};
    }
    // Places one control after the other, centered on the row.
    void PutLeft(int id, Box& row, double width, double space = 0, double height = kRow) {
        if (row.h != kRow) height = row.h;  // the row of large buttons
        Put(id, {row.x, row.y + (row.h - height) / 2, width, height});
        row.x += width + space;
        row.w -= width + space;
    }
    void PutRight(int id, Box& row, double width, double space = 0) {
        Put(id, {row.x + row.w - width, row.y, width, row.h});
        row.w -= width + space;
    }
    std::map<int, RECT> rects;

private:
    double unit_;
};
}  // namespace

std::map<int, RECT> LayoutMainWindow(SIZE client, double unit) {
    const double width = std::max(client.cx / unit, kMinimumSize.width), height = std::max(client.cy / unit, kMinimumSize.height);
    Placer place(unit);

    Box buttons{kPadding, height - kPadding - kButtons, width - 2 * kPadding, kButtons};
    const double bottom = buttons.y - kPadding;
    place.PutLeft(IDC_START, buttons, 140, kGap);
    place.PutLeft(IDC_STOP, buttons, 100, kPadding);
    place.PutRight(IDC_PLAY, buttons, 130, kGap);
    place.PutRight(IDC_OPEN_FOLDER, buttons, 100, kPadding);
    place.Put(IDC_STATE, {buttons.x, buttons.y + 1, buttons.w, 17});
    place.Put(IDC_DETAIL, {buttons.x, buttons.y + 19, buttons.w, 17});

    const double listWidth = std::clamp(width * 0.42, 340.0, 560.0);
    Box filter{kPadding, bottom - kRow, listWidth, kRow};
    place.Put(IDC_LIST_LABEL, {kPadding, kPadding + (kRow - kText) / 2, listWidth, kText});
    place.Put(IDC_LIST, {kPadding, kPadding + kRow + 4, listWidth, filter.y - kGap - (kPadding + kRow + 4)});
    place.PutLeft(IDC_FILTER_LABEL, filter, 40, 4, kText);
    place.PutRight(IDC_REFRESH, filter, 80, kGap);
    place.Put(IDC_FILTER, filter);

    const double x = 2 * kPadding + listWidth, columnWidth = width - x - kPadding;
    const Box output{x, bottom - kGroup, columnWidth, kGroup}, capture{x, output.y - kGap - kGroup, columnWidth, kGroup};
    Box header{x, kPadding, columnWidth, kRow};
    place.PutLeft(IDC_SHOW_PREVIEW, header, 130, kGap);
    place.PutLeft(IDC_PREVIEW_SIZE, header, header.w, 0, kText);
    place.Put(IDC_PREVIEW, {x, kPadding + kRow + 4, columnWidth, capture.y - kGap - (kPadding + kRow + 4)});

    place.Put(IDC_CAPTURE_GROUP, capture);
    Box row = capture.Row(0);
    place.PutLeft(IDC_MODE_LABEL, row, kLabel, 0, kText);
    place.Put(IDC_MODE, row);
    row = capture.Row(1);
    place.PutLeft(IDC_CANVAS_LABEL, row, kLabel, 0, kText);
    place.PutLeft(IDC_CANVAS, row, 100, 12);
    place.PutLeft(IDC_MARGIN_LABEL, row, 46, 2, kText);
    place.PutLeft(IDC_MARGIN, row, 44, 12);
    place.PutLeft(IDC_FPS_LABEL, row, 66, 2, kText);
    place.PutLeft(IDC_FPS, row, 56);
    row = capture.Row(2);
    place.PutRight(IDC_ADVANCED, row, 90, kGap);
    place.PutLeft(IDC_SOUND, row, 110, kGap);
    place.PutLeft(IDC_CURSOR, row, 150);

    place.Put(IDC_OUTPUT_GROUP, output);
    row = output.Row(0);
    place.PutLeft(IDC_FOLDER_LABEL, row, kLabel, 0, kText);
    place.PutRight(IDC_BROWSE, row, 90, kGap);
    place.Put(IDC_FOLDER, row);
    row = output.Row(1);
    place.PutLeft(IDC_LIMIT_LABEL, row, kLabel, 0, kText);
    place.PutLeft(IDC_LIMIT, row, 60, 6);
    place.PutLeft(IDC_LIMIT_UNIT, row, 160, 0, kText);
    row = output.Row(2);
    place.PutLeft(IDC_EXTRAS_LABEL, row, kLabel, 0, kText);
    place.PutLeft(IDC_SMALL_COPY, row, 120, kGap);
    place.PutLeft(IDC_SHEET, row, 120);
    return place.rects;
}
