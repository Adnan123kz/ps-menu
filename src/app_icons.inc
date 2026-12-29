// ===========================================================================
// Iconos propios de PS Menu, dibujados con GDI+ (se incluye desde app_main.cpp).
// Todos son dibujos genéricos nuestros. Se dibujan en una caja de 43 unidades
// centrada en (0, 0), con trazo fino de 3,5 unidades y uniones redondas.
// ===========================================================================
static const float kStroke = 3.5f;

struct IconPen {
    G::Graphics& g;
    G::Pen pen;
    G::SolidBrush fill;
    IconPen(G::Graphics& gr, const G::Color& c) : g(gr), pen(c, kStroke), fill(c) {
        pen.SetLineJoin(G::LineJoinRound);
        pen.SetStartCap(G::LineCapRound);
        pen.SetEndCap(G::LineCapRound);
    }
    void Line(float x1, float y1, float x2, float y2) { g.DrawLine(&pen, x1, y1, x2, y2); }
    void Lines(std::initializer_list<G::PointF> p) { g.DrawLines(&pen, p.begin(), static_cast<INT>(p.size())); }
    void Circle(float cx, float cy, float r) { g.DrawEllipse(&pen, cx - r, cy - r, 2 * r, 2 * r); }
    void Dot(float cx, float cy, float r) { g.FillEllipse(&fill, cx - r, cy - r, 2 * r, 2 * r); }
    void Arc(float cx, float cy, float r, float from, float sweep) {
        g.DrawArc(&pen, cx - r, cy - r, 2 * r, 2 * r, from, sweep);
    }
    // Forma rellena con las esquinas redondeadas (relleno + contorno fino).
    void Solid(std::initializer_list<G::PointF> p, float round = 3.0f) {
        G::GraphicsPath path;
        path.AddPolygon(p.begin(), static_cast<INT>(p.size()));
        g.FillPath(&fill, &path);
        if (round > 0) {
            const float w = pen.GetWidth();
            pen.SetWidth(round);
            g.DrawPath(&pen, &path);
            pen.SetWidth(w);
        }
    }
    void Box(float x, float y, float w, float h, float r) {
        G::GraphicsPath p;
        RoundPath(p, x, y, w, h, r);
        g.DrawPath(&pen, &p);
    }
    void SolidBox(float x, float y, float w, float h, float r) {
        G::GraphicsPath p;
        RoundPath(p, x, y, w, h, r);
        g.FillPath(&fill, &p);
    }
};

// Mando sencillo y simétrico (48 x 32): contorno fino, cruceta y dos botones.
// "stroke" va en las mismas medidas que w y h.
static void PadShape(G::Graphics& g, const G::Color& c, float cx, float cy, float w, float h, float stroke) {
    G::GraphicsPath p;
    p.StartFigure();
    p.AddLine(-12.0f, -16.0f, 12.0f, -16.0f);
    p.AddBezier(12.0f, -16.0f, 19.0f, -16.0f, 21.0f, -10.0f, 22.5f, -2.0f);
    p.AddBezier(22.5f, -2.0f, 24.0f, 6.0f, 25.0f, 16.0f, 18.0f, 16.0f);
    p.AddBezier(18.0f, 16.0f, 14.0f, 16.0f, 12.0f, 10.0f, 8.0f, 7.0f);
    p.AddLine(8.0f, 7.0f, -8.0f, 7.0f);
    p.AddBezier(-8.0f, 7.0f, -12.0f, 10.0f, -14.0f, 16.0f, -18.0f, 16.0f);
    p.AddBezier(-18.0f, 16.0f, -25.0f, 16.0f, -24.0f, 6.0f, -22.5f, -2.0f);
    p.AddBezier(-22.5f, -2.0f, -21.0f, -10.0f, -19.0f, -16.0f, -12.0f, -16.0f);
    p.CloseFigure();
    // Dentro: cruceta a la izquierda y dos puntos a la derecha.
    G::GraphicsPath in(G::FillModeWinding);
    const G::PointF cross[12] = {{-13.0f, -10.5f}, {-10.0f, -10.5f}, {-10.0f, -7.5f}, {-7.0f, -7.5f},
                                 {-7.0f, -4.5f},   {-10.0f, -4.5f},  {-10.0f, -1.5f}, {-13.0f, -1.5f},
                                 {-13.0f, -4.5f},  {-16.0f, -4.5f},  {-16.0f, -7.5f}, {-13.0f, -7.5f}};
    in.AddPolygon(cross, 12);
    in.AddEllipse(5.5f, -6.0f, 6.0f, 6.0f);
    in.AddEllipse(11.5f, -11.0f, 6.0f, 6.0f);
    const G::GraphicsState st = g.Save();
    g.TranslateTransform(cx, cy);
    const float k = w / 48.0f;
    g.ScaleTransform(k, h / 32.0f);
    const float line = stroke / k;
    G::Pen pen(c, line);
    pen.SetLineJoin(G::LineJoinRound);
    G::SolidBrush b(c);
    const G::GraphicsState inner = g.Save();
    g.ScaleTransform(1.0f - line / 50.0f, 1.0f - line / 34.0f);  // para no crecer con el trazo
    g.DrawPath(&pen, &p);
    g.Restore(inner);
    g.FillPath(&b, &in);
    g.Restore(st);
}

static void Speaker(IconPen& p, float x, float y, float s) {  // (x, y): centro del altavoz
    p.Solid({{x - 7 * s, y - 6 * s}, {x - 1 * s, y - 6 * s}, {x + 8 * s, y - 15 * s}, {x + 8 * s, y + 15 * s},
             {x - 1 * s, y + 6 * s}, {x - 7 * s, y + 6 * s}},
            2.0f);
}

static void Heart(IconPen& p, bool solid) {
    G::GraphicsPath h;
    h.AddBezier(0.0f, 18.0f, -16.0f, 7.0f, -21.0f, -1.0f, -20.0f, -8.0f);
    h.AddBezier(-20.0f, -8.0f, -19.0f, -20.0f, -4.0f, -21.0f, 0.0f, -9.0f);
    h.AddBezier(0.0f, -9.0f, 4.0f, -21.0f, 19.0f, -20.0f, 20.0f, -8.0f);
    h.AddBezier(20.0f, -8.0f, 21.0f, -1.0f, 16.0f, 7.0f, 0.0f, 18.0f);
    h.CloseFigure();
    if (solid) p.g.FillPath(&p.fill, &h);
    p.g.DrawPath(&p.pen, &h);
}

// Dibuja el icono "name" en (0, 0). false si no existe.
static bool VectorIcon(G::Graphics& g, const std::wstring& name, const G::Color& c) {
    IconPen p(g, c);
    if (name == L"cerrar") {
        p.Circle(0, 0, 18.3f);
        p.Line(-6.5f, -6.5f, 6.5f, 6.5f);
        p.Line(6.5f, -6.5f, -6.5f, 6.5f);
    } else if (name == L"dispositivos") {  // altavoz con dos ondas y un mando abajo a la derecha
        Speaker(p, -20, -6, 0.93f);
        p.Arc(-11.5f, -6, 8.5f, -52, 104);
        p.Arc(-11.5f, -6, 17.0f, -52, 68);
        PadShape(g, c, 14.0f, 11.0f, 30, 20, 3.0f);
    } else if (name == L"sonido") {
        Speaker(p, -13, 0, 1.1f);
        p.Arc(-4, 0, 9.5f, -52, 104);
        p.Arc(-4, 0, 19.0f, -50, 100);
    } else if (name == L"silencio") {
        Speaker(p, -12, 0, 1.1f);
        p.Line(4, -8, 20, 8);
        p.Line(20, -8, 4, 8);
    } else if (name == L"musica") {
        p.Solid({{-7, -14}, {17, -20}, {17, -15}, {-7, -9}}, 2.0f);
        p.Line(-6, -13, -6, 14);
        p.Line(16, -18, 16, 9);
        p.Dot(-12, 14, 6.5f);
        p.Dot(10, 9, 6.5f);
    } else if (name == L"party") {  // auriculares con micrófono
        p.Arc(0, -2.5f, 19.5f, 180, 180);
        p.SolidBox(-23.0f, -4, 8, 16, 4);
        p.SolidBox(15.0f, -4, 8, 16, 4);
        G::GraphicsPath boom;
        boom.AddBezier(18.0f, 11.0f, 18.0f, 18.0f, 13.0f, 20.0f, 3.0f, 20.0f);
        g.DrawPath(&p.pen, &boom);
        p.Dot(2, 20, 3.4f);
    } else if (name == L"capturas") {  // cámara
        p.Box(-21.5f, -11, 43, 30, 5);
        p.Solid({{-10, -13}, {-6, -18}, {6, -18}, {10, -13}}, 4.0f);
        p.Circle(0, 4, 8);
    } else if (name == L"energia") {  // símbolo de encendido
        p.Arc(0, 2.5f, 19, -54, 288);
        p.Line(0, -22, 0, -1);
    } else if (name == L"personalizar") {  // dos reguladores
        p.Line(-22, -11, 22, -11);
        p.Line(-22, 11, 22, 11);
        p.Dot(8, -11, 6.0f);
        p.Dot(-8, 11, 6.0f);
    } else if (name == L"ayuda") {  // interrogación en un círculo
        p.Circle(0, 0, 19.0f);
        p.Arc(0, -4.5f, 6.0f, 190.0f, 260.0f);
        p.Line(0, 1.5f, 0, 4.0f);
        p.Dot(0, 10.5f, 2.6f);
    } else if (name == L"idioma") {  // globo del mundo
        p.Circle(0, 0, 19.0f);
        p.Lines({{-19, 0}, {19, 0}});
        p.Lines({{0, -19}, {-7, -12}, {-10, 0}, {-7, 12}, {0, 19}});
        p.Lines({{0, -19}, {7, -12}, {10, 0}, {7, 12}, {0, 19}});
    } else if (name == L"colores") {  // paleta de pintor
        G::GraphicsPath pal;
        pal.AddArc(-20.0f, -20.0f, 40.0f, 40.0f, 40.0f, 320.0f);
        pal.AddBezier(20.0f, 0.0f, 20.0f, 8.0f, 6.0f, 3.0f, 6.0f, 10.0f);
        pal.AddBezier(6.0f, 10.0f, 6.0f, 15.0f, 16.0f, 15.0f, 15.3f, 12.9f);
        g.DrawPath(&p.pen, &pal);
        p.Dot(-10, -4, 3.6f);
        p.Dot(-1, -11, 3.6f);
        p.Dot(10, -7, 3.6f);
        p.Dot(-6, 8, 3.6f);
    } else if (name == L"mando") {
        PadShape(g, c, 0, 0, 46, 32, kStroke);
    } else if (name == L"forzar") {
        p.Lines({{0, -18}, {21, 18}, {-21, 18}, {0, -18}});
        p.Line(0, -5, 0, 5);
        p.Dot(0, 12, 2.3f);
    } else if (name == L"aplicaciones") {
        for (int i = 0; i < 4; ++i) p.Box((i % 2) ? 4.0f : -18.0f, (i / 2) ? 4.0f : -18.0f, 14, 14, 2);
    } else if (name == L"ventana") {
        p.Box(-20, -17, 40, 34, 4);
        p.Line(-20, -7, 20, -7);
    } else if (name == L"microfono") {
        p.SolidBox(-7, -21, 14, 28, 7);
        p.Arc(0, -2, 15, 0, 180);
        p.Line(0, 13, 0, 20);
        p.Line(-9, 20, 9, 20);
    } else if (name == L"altavoz") {
        p.Box(-15, -21, 30, 42, 5);
        p.Circle(0, 7, 6.5f);
        p.Dot(0, -11, 3.0f);
    } else if (name == L"suspender") {  // luna
        G::GraphicsPath m;
        m.AddArc(-20.0f, -20.0f, 40.0f, 40.0f, 17.0f, 251.0f);
        m.AddArc(-7.0f, -23.0f, 32.0f, 32.0f, 235.0f, -187.0f);
        m.CloseFigure();
        g.FillPath(&p.fill, &m);
        p.pen.SetWidth(2.5f);
        g.DrawPath(&p.pen, &m);
    } else if (name == L"reiniciar") {
        p.Arc(0, 1, 18, -35, 295);
        p.Solid({{3, -24}, {16, -16}, {3, -9}}, 2.0f);
    } else if (name == L"reproducir") {
        p.Solid({{-10, -17}, {18, 0}, {-10, 17}}, 5.0f);
    } else if (name == L"pausa") {
        p.SolidBox(-12, -17, 7, 34, 2);
        p.SolidBox(5, -17, 7, 34, 2);
    } else if (name == L"siguiente" || name == L"anterior") {
        const float d = name == L"siguiente" ? 1.0f : -1.0f;
        p.Solid({{-16 * d, -15}, {7 * d, 0}, {-16 * d, 15}}, 4.0f);
        p.Line(16 * d, -15, 16 * d, 15);
    } else if (name == L"video") {
        p.Box(-21, -13, 28, 26, 4);
        p.Solid({{12, -3}, {21, -11}, {21, 11}, {12, 3}}, 3.0f);
    } else if (name == L"grabar") {
        p.Circle(0, 0, 19);
        p.Dot(0, 0, 8.0f);
    } else if (name == L"candado") {
        p.SolidBox(-16, -4, 32, 24, 4);
        p.Arc(0, -8, 10, 180, 180);
        p.Line(-10, -8, -10, -3);
        p.Line(10, -8, 10, -3);
    } else if (name == L"tamano") {
        p.Lines({{-19, -8}, {-19, -19}, {-8, -19}});
        p.Lines({{8, -19}, {19, -19}, {19, -8}});
        p.Lines({{19, 8}, {19, 19}, {8, 19}});
        p.Lines({{-8, 19}, {-19, 19}, {-19, 8}});
    } else if (name == L"tiempo") {
        p.Circle(0, 0, 19);
        p.Lines({{0, -10}, {0, 0}, {8, 4}});
    } else if (name == L"sistema" || name == L"pantalla") {
        p.Box(-21, -17, 42, 29, 4);
        p.Line(0, 13, 0, 19);
        p.Line(-10, 19, 10, 19);
    } else if (name == L"carpeta") {
        p.Lines({{-20, 16}, {-20, -16}, {-6, -16}, {0, -9}, {20, -9}, {20, 16}, {-20, 16}});
    } else if (name == L"descargar") {
        p.Line(0, -20, 0, 6);
        p.Lines({{-10, -3}, {0, 7}, {10, -3}});
        p.Lines({{-19, 11}, {-19, 19}, {19, 19}, {19, 11}});
    } else if (name == L"abrir") {
        p.Lines({{-4, -15}, {-19, -15}, {-19, 19}, {15, 19}, {15, 4}});
        p.Lines({{5, -19}, {19, -19}, {19, -5}});
        p.Line(18, -18, -1, 1);
    } else if (name == L"corazon") {
        Heart(p, false);
    } else if (name == L"corazonlleno") {
        Heart(p, true);
    } else if (name == L"mezclar") {
        G::GraphicsPath a, b;
        a.AddBezier(-20.0f, 12.0f, -4.0f, 12.0f, 2.0f, -12.0f, 19.0f, -12.0f);
        b.AddBezier(-20.0f, -12.0f, -4.0f, -12.0f, 2.0f, 12.0f, 19.0f, 12.0f);
        g.DrawPath(&p.pen, &a);
        g.DrawPath(&p.pen, &b);
        p.Lines({{13, -18}, {20, -12}, {13, -6}});
        p.Lines({{13, 6}, {20, 12}, {13, 18}});
    } else if (name == L"repetir" || name == L"repetir1") {
        p.Lines({{-19, 1}, {-19, -11}, {17, -11}});
        p.Lines({{19, -1}, {19, 11}, {-17, 11}});
        p.Lines({{11, -18}, {18, -11}, {11, -4}});
        p.Lines({{-11, 4}, {-18, 11}, {-11, 18}});
        if (name == L"repetir1") p.Lines({{-3, -3}, {1, -5}, {1, 5}});
    } else {
        return false;
    }
    return true;
}
