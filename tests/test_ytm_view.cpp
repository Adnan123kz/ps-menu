// Pruebas de la navegación de la mini pantalla de YouTube Music.
// g++ -std=c++17 -Wall -Wextra tests/test_ytm_view.cpp src/ytm_view.cpp src/lang.cpp -o /tmp/t && /tmp/t
#include <cstdio>

#include "../src/ytm_view.h"

using namespace ytmview;

static int failures = 0, passed = 0;
#define CHECK(x) \
    do { if (!(x)) { printf("FALLO linea %d: %s\n", __LINE__, #x); ++failures; } else ++passed; } while (0)

static ytm::Item Song(const std::string& id) {
    ytm::Item i;
    i.title = "Canción " + id;
    i.video = id;
    return i;
}
static ytm::Section Sec(const std::string& title, int n, const std::string& prefix) {
    ytm::Section s;
    s.title = title;
    for (int i = 0; i < n; ++i) s.items.push_back(Song(prefix + std::to_string(i)));
    return s;
}

int main() {
    // Nada de nada
    {
        std::vector<Row> rows;
        std::vector<float> scroll;
        Focus f;
        CHECK(FirstRow(rows) == -1 && LastRow(rows) == -1 && TotalHeight(rows) == 0);
        CHECK(!MoveVertical(rows, scroll, f, -1, true));
        CHECK(!MoveVertical(rows, scroll, f, 1, false));
        CHECK(!MoveHorizontal(rows, f, 1));
        CHECK(MoveVertical(rows, scroll, f, 1, true) && f.bar);
        CHECK(!MoveVertical(rows, scroll, f, -1, true) && f.bar);  // no hay a dónde subir
        Clamp(rows, f, false);
        CHECK(!f.bar);
        CHECK(ScrollList(rows, 0, 50, 500) == 0);
    }
    // Apartados vacíos: no salen
    {
        auto rows = Carousels({Sec("A", 0, "a"), Sec("B", 3, "b"), Sec("C", 0, "c")});
        CHECK(rows.size() == 1 && rows[0].title == "B");
        CHECK(Detail({Sec("A", 0, "a")}).empty());
        CHECK(Songs({Sec("", 0, "a")}).empty());
    }
    // Una sola cosa
    {
        auto rows = Carousels({Sec("Solo", 1, "s")});
        std::vector<float> scroll;
        Focus f;
        CHECK(!MoveHorizontal(rows, f, 1) && !MoveHorizontal(rows, f, -1));
        CHECK(!MoveVertical(rows, scroll, f, -1, true));
        CHECK(!MoveVertical(rows, scroll, f, 1, false) && f.row == 0);
        CHECK(MaxRowScroll(rows[0]) == 0 && ScrollRow(rows[0], 0, 300) == 0);
    }
    // Filas de distinta longitud y columna más cercana
    {
        auto rows = Carousels({Sec("Larga", 12, "l"), Sec("Corta", 2, "c"), Sec("Otra", 9, "o")});
        std::vector<float> scroll(3, 0.0f);
        Focus f;
        f.col = 3;
        CHECK(MoveVertical(rows, scroll, f, 1, true) && f.row == 1 && f.col == 1);
        CHECK(MoveVertical(rows, scroll, f, 1, true) && f.row == 2 && f.col == 1);
        // Con la fila de abajo desplazada se elige la que se ve debajo, no el mismo número.
        f = Focus();
        f.row = 1;
        scroll[2] = ScrollRow(rows[2], 8, 0);
        CHECK(MoveVertical(rows, scroll, f, 1, true) && f.row == 2 && f.col > 2);
        const Rect r = Cell(rows[2], f.col, scroll[2]);
        CHECK(r.x + r.w / 2 > kLeft && r.x + r.w / 2 < kLeft + kCarCover + kCarGap);
    }
    // Límites del desplazamiento lateral
    {
        auto rows = Carousels({Sec("Larga", 10, "l")});
        const float max = MaxRowScroll(rows[0]);
        CHECK(max > 0);
        CHECK(ScrollRow(rows[0], 0, 9999) == 0);
        CHECK(ScrollRow(rows[0], 9, 0) == max);
        for (int c = 0; c < 10; ++c) {
            const Rect r = Cell(rows[0], c, ScrollRow(rows[0], c, 0));
            CHECK(r.x >= kLeft - 0.1f && r.x + r.w <= kLeft + kWidth + 0.1f);
        }
    }
    // Límites del desplazamiento vertical
    {
        std::vector<Row> rows = Songs({Sec("", 30, "q")});
        const float view = 600;
        CHECK(ScrollList(rows, 0, 500, view) == 0);
        const float end = ScrollList(rows, 29, 0, view);
        CHECK(end >= TotalHeight(rows) - view && end < TotalHeight(rows) - view + RowHeight(rows[0]) + kRowSpace);
        CHECK(end == RowTop(rows, static_cast<int>(end / (RowHeight(rows[0]) + kRowSpace) + 0.5f)));
        for (int i = 0; i < 30; ++i) {
            const float s = ScrollList(rows, i, end, view);
            CHECK(RowTop(rows, i) >= s - 0.1f && RowTop(rows, i) + RowHeight(rows[i]) <= s + view + 0.1f);
        }
    }
    // Entrar y salir de la barra de abajo
    {
        auto rows = Carousels({Sec("A", 5, "a"), Sec("B", 5, "b")});
        std::vector<float> scroll;
        Focus f;
        f.col = 2;
        CHECK(MoveVertical(rows, scroll, f, 1, true) && f.row == 1 && f.col == 2 && !f.bar);
        CHECK(MoveVertical(rows, scroll, f, 1, true) && f.bar && f.button == 1);
        CHECK(!MoveVertical(rows, scroll, f, 1, true));
        CHECK(MoveHorizontal(rows, f, -1) && f.button == 0);
        CHECK(!MoveHorizontal(rows, f, -1) && f.button == 0);
        for (int i = 0; i < 6; ++i) CHECK(MoveHorizontal(rows, f, 1));
        CHECK(f.button == kVolumeButton && !MoveHorizontal(rows, f, 1));
        f.adjust = true;
        CHECK(MoveVertical(rows, scroll, f, -1, true) && !f.bar && !f.adjust && f.row == 1 && f.col == 2);
    }
    // Los datos encogen con algo elegido
    {
        auto rows = Carousels({Sec("A", 8, "a"), Sec("B", 8, "b"), Sec("C", 8, "c")});
        Focus f;
        f.row = 2;
        f.col = 7;
        const Anchor a = MakeAnchor(rows, f);
        auto smaller = Carousels({Sec("A", 2, "a")});
        Restore(smaller, a, f);
        Clamp(smaller, f, true);
        CHECK(f.row == 0 && f.col == 1);
        std::vector<Row> none;
        Clamp(none, f, true);
        CHECK(!f.bar);
        Clamp(rows, f, true);
        CHECK(f.row == 0 && f.col == 1);
    }
    // La selección sigue a la canción aunque cambie de sitio
    {
        auto rows = Carousels({Sec("A", 4, "a"), Sec("B", 4, "b")});
        Focus f;
        f.row = 1;
        f.col = 2;
        const Anchor a = MakeAnchor(rows, f);
        auto moved = Carousels({Sec("Nuevo", 4, "n"), Sec("A", 4, "a"), Sec("B", 4, "b")});
        Restore(moved, a, f);
        CHECK(f.row == 2 && f.col == 2);
    }
    // Cabeceras (no se eligen) y detalle
    {
        ytm::Section albums;
        albums.title = "Álbumes";
        ytm::Item al;
        al.browse = "MPREb_x";
        albums.items = {al};
        auto rows = Detail({Sec("Canciones", 2, "s"), albums});
        CHECK(rows.size() == 4 && rows[0].type == RowType::Header && rows[1].type == RowType::Song &&
              rows[3].type == RowType::Carousel);
        CHECK(FirstRow(rows) == 1);
        Focus f;
        Clamp(rows, f, true);
        CHECK(f.row == 1);
        std::vector<float> scroll;
        CHECK(!MoveVertical(rows, scroll, f, -1, true) && f.row == 1);
        Row head;
        head.type = RowType::DetailHead;  // álbum: sin botón
        CHECK(CellCount(head) == 0);
        head.items = {al};
        CHECK(CellCount(head) == 1);
    }
    // Cuadrícula de playlists
    {
        ytm::Item liked;
        liked.browse = "VLLM";
        ytm::Section s = Sec("", 0, "");
        for (int i = 0; i < 5; ++i) {
            ytm::Item p;
            p.browse = "VLPL" + std::to_string(i);
            s.items.push_back(p);
        }
        s.items.push_back(liked);
        auto rows = PlaylistGrid({s}, liked);
        CHECK(rows.size() == 2 && rows[0].items.size() == 4 && rows[1].items.size() == 2);
        CHECK(rows[0].items[0].browse == "VLLM" && rows[1].items[1].browse == "VLPL4");
        CHECK(PlaylistGrid({}, liked).size() == 1);
        std::vector<float> scroll;
        Focus f;
        f.col = 3;
        CHECK(MoveVertical(rows, scroll, f, 1, true) && f.row == 1 && f.col == 1);
        const Rect last = Cell(rows[0], kGridCols - 1, 0);
        CHECK(last.x + last.w <= kLeft + kWidth + 0.1f);
    }
    // Pestañas
    {
        Tab t = Tab::Home;
        CHECK(!ChangeTab(t, -1) && t == Tab::Home);
        CHECK(ChangeTab(t, 1) && t == Tab::Top);
        CHECK(ChangeTab(t, 1) && ChangeTab(t, 1) && t == Tab::Queue);
        CHECK(!ChangeTab(t, 1) && t == Tab::Queue);
    }
    printf("%d comprobaciones bien, %d fallos\n", passed, failures);
    return failures ? 1 : 0;
}
