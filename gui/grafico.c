#include "grafico.h"
#include <stdio.h>

void desenha_grafico_historico(GtkDrawingArea *area,
                               cairo_t *cr,
                               int larg,
                               int alt,
                               gpointer dados) {
    (void)area;
    App *a = dados;

    /* Fundo branco */
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_paint(cr);

    /* Grade horizontal (0%, 25%, 50%, 75%, 100%) */
    cairo_set_source_rgb(cr, 0.88, 0.88, 0.88);
    cairo_set_line_width(cr, 1.0);
    for (int k = 1; k < 4; k++) {
        double y = alt * k / 4.0;
        cairo_move_to(cr, 0, y);
        cairo_line_to(cr, larg, y);
    }
    cairo_stroke(cr);

    /* Linha tracejada do limite de alerta de CPU */
    if (a->limite_cpu > 0.0 && a->limite_cpu <= 100.0) {
        double y_lim = alt - (a->limite_cpu / 100.0) * (alt - 24.0) - 4.0;
        double dashes[] = {4.0, 4.0};
        cairo_set_source_rgb(cr, 0.85, 0.25, 0.25);
        cairo_set_dash(cr, dashes, 2, 0.0);
        cairo_move_to(cr, 0, y_lim);
        cairo_line_to(cr, larg, y_lim);
        cairo_stroke(cr);
        cairo_set_dash(cr, NULL, 0, 0.0);
    }

    if (a->hist_qtd >= 2) {
        double dx = (double)larg / (double)(GUI_HISTORICO_GRAFICO - 1U);
        size_t deslocamento = GUI_HISTORICO_GRAFICO - a->hist_qtd;

        /* Curva de CPU (%) em azul/verde */
        cairo_set_source_rgb(cr, 0.12, 0.55, 0.82);
        cairo_set_line_width(cr, 2.2);
        for (size_t i = 0; i < a->hist_qtd; i++) {
            double cpu = a->hist[i].cpu_percent;
            if (cpu < 0.0) cpu = 0.0;
            if (cpu > 100.0) cpu = 100.0;
            double x = (double)(deslocamento + i) * dx;
            double y = alt - (cpu / 100.0) * (alt - 24.0) - 4.0;
            if (i == 0)
                cairo_move_to(cr, x, y);
            else
                cairo_line_to(cr, x, y);
        }
        cairo_stroke(cr);

        /* Curva de Carga (escalada em 0..4.0) em laranja */
        cairo_set_source_rgb(cr, 0.90, 0.50, 0.10);
        cairo_set_line_width(cr, 1.6);
        for (size_t i = 0; i < a->hist_qtd; i++) {
            double carga_norm = a->hist[i].load / 4.0;
            if (carga_norm < 0.0) carga_norm = 0.0;
            if (carga_norm > 1.0) carga_norm = 1.0;
            double x = (double)(deslocamento + i) * dx;
            double y = alt - carga_norm * (alt - 24.0) - 4.0;
            if (i == 0)
                cairo_move_to(cr, x, y);
            else
                cairo_line_to(cr, x, y);
        }
        cairo_stroke(cr);
    } else {
        cairo_set_source_rgb(cr, 0.45, 0.45, 0.45);
        cairo_move_to(cr, 12, alt / 2.0);
        cairo_show_text(cr, "Coletando amostras do historico...");
    }

    /* Legenda no topo */
    char legenda[128];
    double ult_cpu = (a->hist_qtd > 0) ? a->hist[a->hist_qtd - 1].cpu_percent : 0.0;
    double ult_carga = (a->hist_qtd > 0) ? a->hist[a->hist_qtd - 1].load : 0.0;
    snprintf(legenda, sizeof legenda,
             "Amostras: %zu/%u | Azul: CPU (%.1f%%) | Laranja: Carga (%.2f) | Tracejado: Limite (%.0f%%)",
             a->hist_qtd, GUI_HISTORICO_GRAFICO, ult_cpu, ult_carga, a->limite_cpu);
    cairo_set_source_rgb(cr, 0.2, 0.2, 0.2);
    cairo_move_to(cr, 8, 15);
    cairo_show_text(cr, legenda);
}
