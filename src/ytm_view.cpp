#include "ytm_view.h"
#include "lang.h"

#include <algorithm>
#include <cmath>

namespace ytmview {

namespace {

constexpr float kCarCellH = kCarCover + 62.0f;    // portada + título + subtítulo
constexpr float kGridCellH = kGridCover + 62.0f;
constexpr float kSongH = 86.0f, kHeadH = 250.0f, kButtonH = 90.0f, kHeaderH = 46.0f;

float TitleH(const Row& row) { return row.title.empty() ? 0.0f : kCarTitle; }
bool Focusable(const Row& row) { return CellCount(row) > 0; }

}  // namespace

int CellCount(const Row& row) {
    const int n = static_cast<int>(row.items.size());
    switch (row.type) {
        case RowType::Carousel: return n;
        case RowType::Grid: return std::min(n, kGridCols);
        case RowType::Header: return 0;
        default: return std::min(n, 1);
    }
}

float RowHeight(const Row& row) {
    switch (row.type) {
        case RowType::Carousel: return TitleH(row) + kCarCellH;
        case RowType::Grid: return TitleH(row) + kGridCellH;
        case RowType::Song: return kSongH;
        case RowType::DetailHead: return kHeadH;
        case RowType::Button: return kButtonH;
        case RowType::Header: return kHeaderH;
    }
    return 0;
}

Rect Cell(const Row& row, int col, float rowScroll) {
    Rect r;
    switch (row.type) {
        case RowType::Carousel:
            r = {kLeft + col * (kCarCover + kCarGap) - rowScroll, TitleH(row), kCarCover, kCarCellH};
            break;
        case RowType::Grid:
            r = {kLeft + col * (kGridCover + kGridGap), TitleH(row), kGridCover, kGridCellH};
            break;
        case RowType::Song: r = {kLeft, 0, kWidth, kSongH}; break;
        case RowType::DetailHead: r = {kLeft + 254.0f, 158.0f, 360.0f, 70.0f}; break;  // "Reproducir todo"
        case RowType::Button: r = {kLeft + (kWidth - 460.0f) / 2, 8.0f, 460.0f, 74.0f}; break;
        case RowType::Header: break;
    }
    return r;
}

float MaxRowScroll(const Row& row) {
    if (row.type != RowType::Carousel || row.items.empty()) return 0;
    const float total = row.items.size() * (kCarCover + kCarGap) - kCarGap;
    return std::max(0.0f, total - kWidth);
}

float ScrollRow(const Row& row, int col, float scroll) {
    if (row.type != RowType::Carousel) return 0;
    const float left = col * (kCarCover + kCarGap);
    if (left < scroll) scroll = left;
    if (left + kCarCover > scroll + kWidth) scroll = left + kCarCover - kWidth;
    return std::max(0.0f, std::min(scroll, MaxRowScroll(row)));
}

float RowTop(const std::vector<Row>& rows, int index) {
    float y = 0;
    for (int i = 0; i < index && i < static_cast<int>(rows.size()); ++i) y += RowHeight(rows[i]) + kRowSpace;
    return y;
}

float TotalHeight(const std::vector<Row>& rows) {
    return rows.empty() ? 0.0f : RowTop(rows, static_cast<int>(rows.size())) - kRowSpace;
}

int FirstRow(const std::vector<Row>& rows) {
    for (size_t i = 0; i < rows.size(); ++i)
        if (Focusable(rows[i])) return static_cast<int>(i);
    return -1;
}

int LastRow(const std::vector<Row>& rows) {
    for (int i = static_cast<int>(rows.size()) - 1; i >= 0; --i)
        if (Focusable(rows[i])) return i;
    return -1;
}

float ScrollList(const std::vector<Row>& rows, int row, float scroll, float viewH) {
    const float max = std::max(0.0f, TotalHeight(rows) - viewH);
    scroll = std::max(0.0f, std::min(scroll, max));
    if (row >= 0 && row < static_cast<int>(rows.size())) {
        const float top = RowTop(rows, row), bottom = top + RowHeight(rows[row]);
        if (row == FirstRow(rows) && bottom <= viewH) scroll = 0;  // así se ve lo que hay encima
        else {
            float first = top;
            if (row > 0 && rows[row - 1].type == RowType::Header) first = RowTop(rows, row - 1);
            if (first < scroll) scroll = first;
            if (bottom > scroll + viewH) scroll = bottom - viewH;
        }
    }
    scroll = std::max(0.0f, scroll);
    // Arriba siempre empieza una fila entera (que no asomen trozos de la de antes).
    for (int i = 0; i < static_cast<int>(rows.size()); ++i)
        if (RowTop(rows, i) >= scroll - 0.5f) return RowTop(rows, i);
    return scroll;
}

bool MoveVertical(const std::vector<Row>& rows, std::vector<float>& rowScroll, Focus& f, int dir, bool hasBar) {
    const int n = static_cast<int>(rows.size());
    rowScroll.resize(rows.size(), 0.0f);
    f.adjust = false;
    if (f.bar) {
        if (dir > 0 || LastRow(rows) < 0) return false;
        f.bar = false;
        Clamp(rows, f, hasBar);  // vuelve a la fila de la que venías
        return true;
    }
    const bool here = f.row >= 0 && f.row < n && f.col >= 0 && f.col < CellCount(rows[f.row]);
    float center = kLeft;
    if (here) {
        const Rect r = Cell(rows[f.row], f.col, rowScroll[f.row]);
        center = r.x + r.w / 2;
    }
    for (int i = f.row + dir; here && i >= 0 && i < n; i += dir) {
        if (!Focusable(rows[i])) continue;
        int best = 0;
        float bestDistance = 1e9f;
        for (int c = 0; c < CellCount(rows[i]); ++c) {
            const Rect r = Cell(rows[i], c, rowScroll[i]);
            const float d = std::fabs(r.x + r.w / 2 - center);
            if (d < bestDistance) {
                bestDistance = d;
                best = c;
            }
        }
        f.row = i;
        f.col = best;
        return true;
    }
    if (dir > 0 && hasBar) {
        f.bar = true;
        f.button = 1;
        return true;
    }
    return false;
}

bool MoveHorizontal(const std::vector<Row>& rows, Focus& f, int dir) {
    if (f.bar) {
        const int next = f.button + dir;
        if (next < 0 || next >= kBarButtons) return false;
        f.button = next;
        return true;
    }
    if (f.row < 0 || f.row >= static_cast<int>(rows.size())) return false;
    const int next = f.col + dir;
    if (next < 0 || next >= CellCount(rows[f.row])) return false;
    f.col = next;
    return true;
}

void Clamp(const std::vector<Row>& rows, Focus& f, bool hasBar) {
    if (!hasBar) f.bar = f.adjust = false;
    f.button = std::max(0, std::min(f.button, kBarButtons - 1));
    if (!f.bar || f.button != kVolumeButton) f.adjust = false;
    const int n = static_cast<int>(rows.size());
    if (FirstRow(rows) < 0) return;  // aún no hay nada: se recuerda dónde estabas
    int row = std::max(0, std::min(f.row, n - 1));
    if (!Focusable(rows[row])) {
        int i = row;
        while (i < n && !Focusable(rows[i])) ++i;
        if (i >= n) i = LastRow(rows);
        row = i;
    }
    f.row = row;
    f.col = std::max(0, std::min(f.col, CellCount(rows[row]) - 1));
}

std::string ItemKey(const ytm::Item& item) {
    if (!item.video.empty()) return "v:" + item.video;
    if (!item.browse.empty()) return "b:" + item.browse;
    if (!item.playlist.empty()) return "p:" + item.playlist;
    return "t:" + item.title;
}

Anchor MakeAnchor(const std::vector<Row>& rows, const Focus& f) {
    Anchor a;
    a.row = f.row;
    a.col = f.col;
    if (f.row >= 0 && f.row < static_cast<int>(rows.size()) && f.col >= 0 && f.col < CellCount(rows[f.row])) {
        a.section = rows[f.row].title;
        a.key = ItemKey(rows[f.row].items[f.col]);
    }
    return a;
}

void Restore(const std::vector<Row>& rows, const Anchor& a, Focus& f) {
    if (a.key.empty()) return;
    int bestRow = -1, bestCol = -1, bestScore = 1 << 30;
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
        for (int c = 0; c < CellCount(rows[r]); ++c) {
            if (ItemKey(rows[r].items[c]) != a.key) continue;
            // La misma canción puede estar en dos apartados: mejor el mismo y más cerca.
            const int score = (rows[r].title == a.section ? 0 : 100000) + std::abs(r - a.row) * 100 +
                              std::abs(c - a.col);
            if (score < bestScore) {
                bestScore = score;
                bestRow = r;
                bestCol = c;
            }
        }
    if (bestRow >= 0) {
        f.row = bestRow;
        f.col = bestCol;
    }
}

bool ChangeTab(Tab& tab, int dir) {
    const int next = static_cast<int>(tab) + dir;
    if (next < 0 || next >= kTabs) return false;
    tab = static_cast<Tab>(next);
    return true;
}

std::vector<Row> Carousels(const std::vector<ytm::Section>& sections) {
    std::vector<Row> rows;
    for (const auto& s : sections) {
        if (s.items.empty()) continue;
        Row r;
        r.title = s.title.empty() ? std::string(lang::Utf8(lang::S_FOR_YOU)) : s.title;
        r.items = s.items;
        rows.push_back(std::move(r));
    }
    return rows;
}

std::vector<Row> PlaylistGrid(const std::vector<ytm::Section>& sections, const ytm::Item& liked) {
    std::vector<ytm::Item> all{liked};
    for (const auto& s : sections)
        for (const auto& item : s.items)
            if (item.browse != liked.browse) all.push_back(item);  // no repetir "me gustan"
    std::vector<Row> rows;
    for (size_t i = 0; i < all.size(); i += kGridCols) {
        Row r;
        r.type = RowType::Grid;
        for (size_t j = i; j < all.size() && j < i + kGridCols; ++j) r.items.push_back(all[j]);
        rows.push_back(std::move(r));
    }
    return rows;
}

std::vector<Row> Songs(const std::vector<ytm::Section>& sections) {
    std::vector<Row> rows;
    for (const auto& s : sections)
        for (const auto& item : s.items) {
            Row r;
            r.type = RowType::Song;
            r.items.push_back(item);
            rows.push_back(std::move(r));
        }
    return rows;
}

std::vector<Row> Detail(const std::vector<ytm::Section>& sections) {
    std::vector<Row> rows;
    for (const auto& s : sections) {
        if (s.items.empty()) continue;
        const bool songs = std::any_of(s.items.begin(), s.items.end(),
                                       [](const ytm::Item& i) { return !i.video.empty(); });
        if (songs) {
            if (!s.title.empty()) {
                Row h;
                h.type = RowType::Header;
                h.title = s.title;
                rows.push_back(std::move(h));
            }
            for (auto& r : Songs({s})) rows.push_back(std::move(r));
        } else {
            for (auto& r : Carousels({s})) rows.push_back(std::move(r));
        }
    }
    return rows;
}

}  // namespace ytmview
