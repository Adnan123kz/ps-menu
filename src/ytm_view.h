// Mini YouTube Music: la lógica de filas, columnas, desplazamiento y pestañas.
// No usa Windows ni dibuja nada: se puede probar en Linux.
#pragma once
#include <string>
#include <vector>

#include "ytm.h"

namespace ytmview {

// Medidas en las mismas "unidades" que el resto del menú.
constexpr float kLeft = 40.0f;    // donde empiezan las filas
constexpr float kWidth = 920.0f;  // ancho útil

enum class RowType {
    Carousel,    // fila de portadas que se mueve a los lados
    Grid,        // fila de una cuadrícula de playlists (hasta kGridCols)
    Song,        // una canción a todo el ancho
    DetailHead,  // portada grande de una playlist o álbum (con o sin "Reproducir todo")
    Button,      // un botón en el centro
    Header,      // título de un apartado (no se puede elegir)
};

struct Row {
    RowType type = RowType::Carousel;
    std::string title;             // título del apartado
    std::vector<ytm::Item> items;  // lo que se puede elegir
};

constexpr int kGridCols = 4;
constexpr float kCarCover = 196.0f, kCarGap = 22.0f, kCarTitle = 52.0f;
constexpr float kGridCover = 210.0f, kGridGap = 26.0f;
constexpr float kRowSpace = 10.0f;  // separación entre filas

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
};

int CellCount(const Row& row);
float RowHeight(const Row& row);
// Zona de la casilla "col": x en el panel; y medida desde arriba de su fila.
Rect Cell(const Row& row, int col, float rowScroll);
// Desplazamiento lateral para que se vea la casilla (sin pasarse de los extremos).
float ScrollRow(const Row& row, int col, float scroll);
float MaxRowScroll(const Row& row);

float RowTop(const std::vector<Row>& rows, int index);
float TotalHeight(const std::vector<Row>& rows);
// Desplazamiento vertical para que se vea la fila elegida.
float ScrollList(const std::vector<Row>& rows, int row, float scroll, float viewH);

int FirstRow(const std::vector<Row>& rows);  // primera fila que se puede elegir (-1 = ninguna)
int LastRow(const std::vector<Row>& rows);

struct Focus {
    int row = 0, col = 0;
    bool bar = false;     // en la barra de "sonando ahora"
    int button = 1;       // qué botón de la barra (1 = reproducir / pausar)
    bool adjust = false;  // moviendo el volumen
};

constexpr int kBarButtons = 7;  // anterior, play, siguiente, me gusta, mezclar, repetir, volumen
constexpr int kVolumeButton = 6;

// Arriba (-1) o abajo (+1). Al bajar de la última fila se entra en la barra (si hay).
// Elige en la fila nueva la columna que queda más cerca en la pantalla.
bool MoveVertical(const std::vector<Row>& rows, std::vector<float>& rowScroll, Focus& f, int dir, bool hasBar);
bool MoveHorizontal(const std::vector<Row>& rows, Focus& f, int dir);
// Mete la selección dentro de lo que hay (los datos pueden encoger).
void Clamp(const std::vector<Row>& rows, Focus& f, bool hasBar);

// Para conservar la selección cuando llegan datos nuevos.
std::string ItemKey(const ytm::Item& item);
struct Anchor {
    std::string section, key;
    int row = 0, col = 0;
};
Anchor MakeAnchor(const std::vector<Row>& rows, const Focus& f);
void Restore(const std::vector<Row>& rows, const Anchor& a, Focus& f);

enum class Tab { Home, Top, Playlists, Queue };
constexpr int kTabs = 4;
bool ChangeTab(Tab& tab, int dir);  // false si ya estás en el extremo

// Convierte los apartados que llegan en filas.
std::vector<Row> Carousels(const std::vector<ytm::Section>& sections);
std::vector<Row> PlaylistGrid(const std::vector<ytm::Section>& sections, const ytm::Item& liked);
std::vector<Row> Songs(const std::vector<ytm::Section>& sections);
// Contenido de una playlist, álbum o artista: canciones en lista y lo demás en filas de portadas.
std::vector<Row> Detail(const std::vector<ytm::Section>& sections);

}  // namespace ytmview
