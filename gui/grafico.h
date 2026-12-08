#ifndef GRAFICO_H
#define GRAFICO_H

#include "app.h"

void desenha_grafico_historico(GtkDrawingArea *area,
                               cairo_t *cr,
                               int larg,
                               int alt,
                               gpointer dados);

#endif
