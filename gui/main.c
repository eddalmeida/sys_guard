#include <gtk/gtk.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "cliente_sock.h"
#include "grafico.h"

/* ================= Implementacao do GObject ProcItem ================= */

G_DEFINE_TYPE(ProcItem, proc_item, G_TYPE_OBJECT)

static void proc_item_class_init(ProcItemClass *klass) { (void)klass; }
static void proc_item_init(ProcItem *self) { (void)self; }

ProcItem *proc_item_new(int32_t pid, const char *name, double cpu_percent, uint64_t mem_mb) {
    ProcItem *p = g_object_new(PROC_TYPE_ITEM, NULL);
    p->pid = pid;
    g_strlcpy(p->name, name, sizeof p->name);
    p->cpu_percent = cpu_percent;
    p->mem_mb = mem_mb;
    return p;
}

/* ================= Callbacks de Atualizacao da Interface ================= */

void ui_define_estado(App *a, const char *msg) {
    if (a->rot_estado != NULL && msg != NULL) {
        gtk_label_set_text(GTK_LABEL(a->rot_estado), msg);
    }
}

static void ao_fechar_alerta(GtkButton *botao, gpointer dados) {
    (void)botao;
    gtk_window_destroy(GTK_WINDOW(dados));
}

static void mostra_historico_lista(App *a,
                                   const struct proto_history_item *itens,
                                   size_t qtd) {
    if (a->janela == NULL)
        return;

    GtkWidget *janela_lista = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(janela_lista), "Histórico de CPU e carga");
    gtk_window_set_default_size(GTK_WINDOW(janela_lista), 380, 420);
    gtk_window_set_transient_for(GTK_WINDOW(janela_lista), GTK_WINDOW(a->janela));
    gtk_window_set_destroy_with_parent(GTK_WINDOW(janela_lista), TRUE);
    gtk_window_set_modal(GTK_WINDOW(janela_lista), TRUE);

    char titulo[64];
    snprintf(titulo, sizeof titulo, "Amostras recebidas: %zu", qtd);
    GtkWidget *rotulo_titulo = gtk_label_new(titulo);
    gtk_label_set_xalign(GTK_LABEL(rotulo_titulo), 0.0f);

    GtkWidget *lista = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(lista), GTK_SELECTION_NONE);
    if (qtd == 0) {
        gtk_list_box_append(GTK_LIST_BOX(lista), gtk_label_new("Nenhuma amostra disponível."));
    } else {
        for (size_t i = 0; i < qtd; i++) {
            char linha[96];
            snprintf(linha, sizeof linha, "Amostra %zu  |  CPU: %.1f%%  |  Carga: %.2f",
                     i + 1, itens[i].cpu_percent, itens[i].load);
            GtkWidget *rotulo = gtk_label_new(linha);
            gtk_label_set_xalign(GTK_LABEL(rotulo), 0.0f);
            gtk_widget_set_margin_start(rotulo, 8);
            gtk_widget_set_margin_end(rotulo, 8);
            gtk_widget_set_margin_top(rotulo, 6);
            gtk_widget_set_margin_bottom(rotulo, 6);
            gtk_list_box_append(GTK_LIST_BOX(lista), rotulo);
        }
    }

    GtkWidget *rolagem = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(rolagem), lista);
    gtk_widget_set_vexpand(rolagem, TRUE);

    GtkWidget *botao_fechar = gtk_button_new_with_label("Fechar");
    gtk_widget_set_halign(botao_fechar, GTK_ALIGN_END);
    g_signal_connect(botao_fechar, "clicked", G_CALLBACK(ao_fechar_alerta), janela_lista);

    GtkWidget *caixa = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_box_append(GTK_BOX(caixa), rotulo_titulo);
    gtk_box_append(GTK_BOX(caixa), rolagem);
    gtk_box_append(GTK_BOX(caixa), botao_fechar);
    gtk_widget_set_margin_start(caixa, 12);
    gtk_widget_set_margin_end(caixa, 12);
    gtk_widget_set_margin_top(caixa, 12);
    gtk_widget_set_margin_bottom(caixa, 12);
    gtk_window_set_child(GTK_WINDOW(janela_lista), caixa);
    gtk_window_present(GTK_WINDOW(janela_lista));
}

static void mostra_alerta(App *a, const char *mensagem) {
    if (a->janela == NULL)
        return;

    GtkWidget *janela_alerta = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(janela_alerta), "Alerta do SysGuard");
    gtk_window_set_default_size(GTK_WINDOW(janela_alerta), 360, -1);
    gtk_window_set_transient_for(GTK_WINDOW(janela_alerta), GTK_WINDOW(a->janela));
    gtk_window_set_destroy_with_parent(GTK_WINDOW(janela_alerta), TRUE);
    gtk_window_set_modal(GTK_WINDOW(janela_alerta), TRUE);

    GtkWidget *icone = gtk_image_new_from_icon_name("dialog-warning");
    gtk_widget_set_valign(icone, GTK_ALIGN_START);
    GtkWidget *rotulo = gtk_label_new(mensagem);
    gtk_label_set_wrap(GTK_LABEL(rotulo), TRUE);
    gtk_label_set_xalign(GTK_LABEL(rotulo), 0.0f);

    GtkWidget *conteudo = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_append(GTK_BOX(conteudo), icone);
    gtk_box_append(GTK_BOX(conteudo), rotulo);

    GtkWidget *botao_fechar = gtk_button_new_with_label("Fechar");
    gtk_widget_set_halign(botao_fechar, GTK_ALIGN_END);
    g_signal_connect(botao_fechar, "clicked", G_CALLBACK(ao_fechar_alerta), janela_alerta);

    GtkWidget *caixa = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    gtk_box_append(GTK_BOX(caixa), conteudo);
    gtk_box_append(GTK_BOX(caixa), botao_fechar);
    gtk_widget_set_margin_start(caixa, 20);
    gtk_widget_set_margin_end(caixa, 20);
    gtk_widget_set_margin_top(caixa, 20);
    gtk_widget_set_margin_bottom(caixa, 20);
    gtk_window_set_child(GTK_WINDOW(janela_alerta), caixa);
    gtk_window_present(GTK_WINDOW(janela_alerta));
}

void ui_atualiza_status(App *a, const struct proto_telemetry *t) {
    char buf[128];

    snprintf(buf, sizeof buf, "CPU: %.1f%%", t->cpu_percent);
    gtk_label_set_text(GTK_LABEL(a->rot_cpu), buf);
    double frac_cpu = t->cpu_percent / 100.0;
    if (frac_cpu < 0.0) frac_cpu = 0.0;
    if (frac_cpu > 1.0) frac_cpu = 1.0;
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(a->bar_cpu), frac_cpu);

    double frac_mem = (t->mem_total_mb > 0)
                          ? ((double)t->mem_used_mb / (double)t->mem_total_mb)
                          : 0.0;
    snprintf(buf, sizeof buf, "RAM: %lu / %lu MiB (%.0f%%)",
             (unsigned long)t->mem_used_mb,
             (unsigned long)t->mem_total_mb,
             frac_mem * 100.0);
    gtk_label_set_text(GTK_LABEL(a->rot_mem), buf);
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(a->bar_mem), frac_mem);

    snprintf(buf, sizeof buf, "Carga (1 min): %.2f", t->load);
    gtk_label_set_text(GTK_LABEL(a->rot_carga), buf);

    if (t->temperature_c < 0.0)
        snprintf(buf, sizeof buf, "Temperatura: N/D");
    else
        snprintf(buf, sizeof buf, "Temperatura: %.1f °C", t->temperature_c);
    gtk_label_set_text(GTK_LABEL(a->rot_temp), buf);

    if (t->battery_percent < 0)
        snprintf(buf, sizeof buf, "Bateria: N/D (AC)");
    else
        snprintf(buf, sizeof buf, "Bateria: %d%%", t->battery_percent);
    gtk_label_set_text(GTK_LABEL(a->rot_bat), buf);

    snprintf(buf, sizeof buf, "Processos ativos: %u", t->process_count);
    gtk_label_set_text(GTK_LABEL(a->rot_procs_tot), buf);

    /* Verifica limites de alerta */
    gboolean alerta_cpu = (t->cpu_percent >= a->limite_cpu);
    gboolean alerta_temp = (t->temperature_c >= 0.0 && t->temperature_c >= a->limite_temp);
    guint alertas = (alerta_cpu ? 1u : 0u) | (alerta_temp ? 2u : 0u);
    guint novos_alertas = alertas & ~a->alertas_ativos;
    a->alertas_ativos = alertas;

    if (alerta_cpu && alerta_temp) {
        gtk_label_set_text(GTK_LABEL(a->rot_alerta), "ALERTA: CPU e Temperatura acima do limite!");
    } else if (alerta_cpu) {
        gtk_label_set_text(GTK_LABEL(a->rot_alerta), "ALERTA: Uso de CPU acima do limite!");
    } else if (alerta_temp) {
        gtk_label_set_text(GTK_LABEL(a->rot_alerta), "ALERTA: Temperatura acima do limite!");
    } else {
        gtk_label_set_text(GTK_LABEL(a->rot_alerta), "Estado térmico e CPU normais");
    }

    if (novos_alertas != 0) {
        if (alerta_cpu && alerta_temp)
            mostra_alerta(a, "Uso de CPU e temperatura acima dos limites configurados.");
        else if (alerta_cpu)
            mostra_alerta(a, "Uso de CPU acima do limite configurado.");
        else
            mostra_alerta(a, "Temperatura acima do limite configurado.");
    }
}

void ui_atualiza_historico(App *a, const struct proto_history_item *itens, size_t qtd) {
    if (a->mostrar_historico_lista) {
        a->mostrar_historico_lista = FALSE;
        mostra_historico_lista(a, itens, qtd);
        return;
    }

    if (qtd > GUI_HISTORICO_GRAFICO)
        qtd = GUI_HISTORICO_GRAFICO;
    if (qtd > 0 && itens != NULL) {
        memcpy(a->hist, itens, qtd * sizeof(struct proto_history_item));
    }
    a->hist_qtd = qtd;
    gtk_widget_queue_draw(a->grafico);
}

static int32_t pid_selecionado(App *a) {
    ProcItem *p = gtk_single_selection_get_selected_item(a->selecao_procs);
    return p ? p->pid : -1;
}

static void reseleciona_pid(App *a, int32_t pid) {
    if (pid <= 0)
        return;
    GListModel *m = G_LIST_MODEL(a->selecao_procs);
    guint n = g_list_model_get_n_items(m);
    for (guint i = 0; i < n; i++) {
        ProcItem *p = g_list_model_get_item(m, i);
        gboolean achou = (p->pid == pid);
        g_object_unref(p);
        if (achou) {
            gtk_single_selection_set_selected(a->selecao_procs, i);
            return;
        }
    }
}

void ui_atualiza_processos(App *a, GPtrArray *novos) {
    int32_t sel = pid_selecionado(a);
    guint antigos = g_list_model_get_n_items(G_LIST_MODEL(a->store_procs));
    g_list_store_splice(a->store_procs, 0, antigos, novos->pdata, novos->len);
    reseleciona_pid(a, sel);
}

/* ================= Solicitacoes Sob Demanda e Timer Continuo ================= */

static void solicita_status_agora(App *a) {
    sock_envia_comando(a, "STATUS\n");
}

static void solicita_historico_agora(App *a) {
    int n = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(a->spin_hist));
    char cmd[64];
    snprintf(cmd, sizeof cmd, "HISTORICO %d\n", n);
    sock_envia_comando(a, cmd);
}

static void solicita_historico_grafico(App *a) {
    char cmd[64];
    snprintf(cmd, sizeof cmd, "HISTORICO %u\n", GUI_HISTORICO_GRAFICO);
    sock_envia_comando(a, cmd);
}

static void solicita_processos_agora(App *a) {
    int n = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(a->spin_procs));
    char cmd[64];
    snprintf(cmd, sizeof cmd, "PROCESSOS %d\n", n);
    sock_envia_comando(a, cmd);
}

static gboolean ao_tick_continuo(gpointer dados) {
    App *a = dados;
    if (a->con == NULL) {
        sock_conecta(a);
        return G_SOURCE_CONTINUE;
    }
    if (a->atualizacao_continua) {
        solicita_status_agora(a);
        solicita_historico_grafico(a);
        solicita_processos_agora(a);
    }
    return G_SOURCE_CONTINUE;
}

static void ao_clicar_historico(GtkButton *bt, gpointer dados) {
    (void)bt;
    solicita_historico_agora((App *)dados);
}

static void ao_clicar_status(GtkButton *bt, gpointer dados) {
    (void)bt;
    solicita_status_agora((App *)dados);
}

static void ao_clicar_processos(GtkButton *bt, gpointer dados) {
    (void)bt;
    solicita_processos_agora((App *)dados);
}

static void ao_alternar_continuo(GtkCheckButton *chk, gpointer dados) {
    App *a = dados;
    a->atualizacao_continua = gtk_check_button_get_active(chk);
    gtk_widget_set_sensitive(a->bt_atualizar_status, !a->atualizacao_continua);
}

static void ao_encerrar_processo(GtkButton *bt, gpointer dados) {
    (void)bt;
    App *a = dados;
    int32_t pid = pid_selecionado(a);
    if (pid <= 0) {
        ui_define_estado(a, "Selecione um processo na tabela antes de encerrar");
        return;
    }
    char cmd[64];
    snprintf(cmd, sizeof cmd, "ENCERRAR %d\n", pid);
    sock_envia_comando(a, cmd);
    solicita_processos_agora(a);
}

static void ao_aplicar_limite_cpu(GtkButton *bt, gpointer dados) {
    (void)bt;
    App *a = dados;
    double val = gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->spin_lim_cpu));
    a->limite_cpu = val;
    char cmd[64];
    snprintf(cmd, sizeof cmd, "LIMITE cpu %.1f\n", val);
    sock_envia_comando(a, cmd);
    gtk_widget_queue_draw(a->grafico);
}

static void ao_aplicar_limite_temp(GtkButton *bt, gpointer dados) {
    (void)bt;
    App *a = dados;
    double val = gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->spin_lim_temp));
    a->limite_temp = val;
    char cmd[64];
    snprintf(cmd, sizeof cmd, "LIMITE temp %.1f\n", val);
    sock_envia_comando(a, cmd);
}

/* ================= Montagem das Telas ================= */

static GtkWidget *monta_tela_principal(App *a) {
    a->rot_cpu = gtk_label_new("CPU: --");
    gtk_label_set_xalign(GTK_LABEL(a->rot_cpu), 0.0f);
    a->bar_cpu = gtk_progress_bar_new();

    a->rot_mem = gtk_label_new("RAM: --");
    gtk_label_set_xalign(GTK_LABEL(a->rot_mem), 0.0f);
    a->bar_mem = gtk_progress_bar_new();

    a->rot_carga = gtk_label_new("Carga (1 min): --");
    gtk_label_set_xalign(GTK_LABEL(a->rot_carga), 0.0f);
    a->rot_temp = gtk_label_new("Temperatura: --");
    gtk_label_set_xalign(GTK_LABEL(a->rot_temp), 0.0f);
    a->rot_bat = gtk_label_new("Bateria: --");
    gtk_label_set_xalign(GTK_LABEL(a->rot_bat), 0.0f);
    a->rot_procs_tot = gtk_label_new("Processos ativos: --");
    gtk_label_set_xalign(GTK_LABEL(a->rot_procs_tot), 0.0f);

    a->rot_alerta = gtk_label_new("Estado térmico e CPU normais");
    gtk_label_set_xalign(GTK_LABEL(a->rot_alerta), 0.0f);

    /* Barra de controles individuais e toggle de atualizacao continua */
    GtkWidget *chk_cont = gtk_check_button_new_with_label("Atualizar continuamente (1s)");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(chk_cont), TRUE);
    g_signal_connect(chk_cont, "toggled", G_CALLBACK(ao_alternar_continuo), a);

    a->spin_hist = gtk_spin_button_new_with_range(1, GUI_HISTORICO_LISTA, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->spin_hist), GUI_HISTORICO_LISTA);
    GtkWidget *bt_hist = gtk_button_new_with_label("Listar CPU/Carga");
    g_signal_connect(bt_hist, "clicked", G_CALLBACK(ao_clicar_historico), a);

    a->bt_atualizar_status = gtk_button_new_with_label("Atualizar STATUS");
    gtk_widget_set_sensitive(a->bt_atualizar_status, FALSE);
    g_signal_connect(a->bt_atualizar_status, "clicked", G_CALLBACK(ao_clicar_status), a);

    GtkWidget *barra_acoes = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(barra_acoes), chk_cont);
    gtk_box_append(GTK_BOX(barra_acoes), a->bt_atualizar_status);
    gtk_box_append(GTK_BOX(barra_acoes), gtk_label_new("Amostras:"));
    gtk_box_append(GTK_BOX(barra_acoes), a->spin_hist);
    gtk_box_append(GTK_BOX(barra_acoes), bt_hist);

    /* Grade de metricas */
    GtkWidget *grade = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grade), 6);
    gtk_grid_set_column_spacing(GTK_GRID(grade), 16);
    gtk_widget_set_hexpand(a->bar_cpu, TRUE);
    gtk_widget_set_hexpand(a->bar_mem, TRUE);

    gtk_grid_attach(GTK_GRID(grade), a->rot_cpu, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grade), a->bar_cpu, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grade), a->rot_mem, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grade), a->bar_mem, 1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grade), a->rot_carga, 0, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(grade), a->rot_temp, 1, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(grade), a->rot_bat, 0, 3, 1, 1);
    gtk_grid_attach(GTK_GRID(grade), a->rot_procs_tot, 1, 3, 1, 1);

    /* Area do grafico continuo */
    a->grafico = gtk_drawing_area_new();
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(a->grafico), 520);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(a->grafico), 220);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(a->grafico),
                                   desenha_grafico_historico, a, NULL);
    gtk_widget_set_vexpand(a->grafico, TRUE);

    GtkWidget *caixa = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_box_append(GTK_BOX(caixa), barra_acoes);
    gtk_box_append(GTK_BOX(caixa), grade);
    gtk_box_append(GTK_BOX(caixa), a->rot_alerta);
    gtk_box_append(GTK_BOX(caixa), a->grafico);
    gtk_widget_set_margin_start(caixa, 10);
    gtk_widget_set_margin_end(caixa, 10);
    gtk_widget_set_margin_top(caixa, 8);
    gtk_widget_set_margin_bottom(caixa, 8);
    return caixa;
}

enum { COL_PID, COL_NOME, COL_CPU, COL_MEM };

static void ao_criar_celula(GtkSignalListItemFactory *f, GtkListItem *item, gpointer col) {
    (void)f;
    GtkWidget *rot = gtk_label_new(NULL);
    gtk_label_set_xalign(GTK_LABEL(rot), GPOINTER_TO_INT(col) == COL_NOME ? 0.0f : 1.0f);
    gtk_list_item_set_child(item, rot);
}

static void ao_ligar_celula(GtkSignalListItemFactory *f, GtkListItem *item, gpointer col) {
    (void)f;
    ProcItem *p = gtk_list_item_get_item(item);
    GtkLabel *rot = GTK_LABEL(gtk_list_item_get_child(item));
    char txt[32];
    switch (GPOINTER_TO_INT(col)) {
    case COL_PID:
        snprintf(txt, sizeof txt, "%d", p->pid);
        gtk_label_set_text(rot, txt);
        break;
    case COL_NOME:
        gtk_label_set_text(rot, p->name);
        break;
    case COL_CPU:
        snprintf(txt, sizeof txt, "%.1f%%", p->cpu_percent);
        gtk_label_set_text(rot, txt);
        break;
    default:
        snprintf(txt, sizeof txt, "%lu MiB", (unsigned long)p->mem_mb);
        gtk_label_set_text(rot, txt);
    }
}

static int cmp_pid(gconstpointer x, gconstpointer y, gpointer u) {
    (void)u;
    const ProcItem *a = x, *b = y;
    return (a->pid > b->pid) - (a->pid < b->pid);
}

static int cmp_nome(gconstpointer x, gconstpointer y, gpointer u) {
    (void)u;
    const ProcItem *a = x, *b = y;
    return g_ascii_strcasecmp(a->name, b->name);
}

static int cmp_cpu(gconstpointer x, gconstpointer y, gpointer u) {
    (void)u;
    const ProcItem *a = x, *b = y;
    if (a->cpu_percent > b->cpu_percent) return 1;
    if (a->cpu_percent < b->cpu_percent) return -1;
    return 0;
}

static int cmp_mem(gconstpointer x, gconstpointer y, gpointer u) {
    (void)u;
    const ProcItem *a = x, *b = y;
    return (a->mem_mb > b->mem_mb) - (a->mem_mb < b->mem_mb);
}

static GtkColumnViewColumn *nova_coluna(GtkColumnView *cv, const char *titulo,
                                        int col, GCompareDataFunc cmp) {
    GtkListItemFactory *f = gtk_signal_list_item_factory_new();
    g_signal_connect(f, "setup", G_CALLBACK(ao_criar_celula), GINT_TO_POINTER(col));
    g_signal_connect(f, "bind", G_CALLBACK(ao_ligar_celula), GINT_TO_POINTER(col));
    GtkColumnViewColumn *c = gtk_column_view_column_new(titulo, f);
    GtkSorter *ord = GTK_SORTER(gtk_custom_sorter_new(cmp, NULL, NULL));
    gtk_column_view_column_set_sorter(c, ord);
    g_object_unref(ord);
    gtk_column_view_column_set_expand(c, col == COL_NOME);
    gtk_column_view_append_column(cv, c);
    g_object_unref(c);
    return c;
}

static void ao_selecionar_proc(GtkSingleSelection *s, GParamSpec *ps, gpointer dados) {
    (void)ps;
    App *a = dados;
    ProcItem *p = gtk_single_selection_get_selected_item(s);
    char txt[128];
    if (p == NULL)
        snprintf(txt, sizeof txt, "Nenhum processo selecionado");
    else
        snprintf(txt, sizeof txt, "Selecionado: PID %d (%s)", p->pid, p->name);
    gtk_label_set_text(GTK_LABEL(a->rot_sel_proc), txt);
}

static GtkWidget *monta_tela_processos(App *a) {
    a->store_procs = g_list_store_new(PROC_TYPE_ITEM);
    GtkWidget *cv = gtk_column_view_new(NULL);
    nova_coluna(GTK_COLUMN_VIEW(cv), "PID", COL_PID, cmp_pid);
    nova_coluna(GTK_COLUMN_VIEW(cv), "Nome", COL_NOME, cmp_nome);
    GtkColumnViewColumn *c_cpu = nova_coluna(GTK_COLUMN_VIEW(cv), "CPU (%)", COL_CPU, cmp_cpu);
    nova_coluna(GTK_COLUMN_VIEW(cv), "Memória", COL_MEM, cmp_mem);

    GtkSorter *ord = g_object_ref(gtk_column_view_get_sorter(GTK_COLUMN_VIEW(cv)));
    GtkSortListModel *ordenado = gtk_sort_list_model_new(G_LIST_MODEL(a->store_procs), ord);
    a->selecao_procs = gtk_single_selection_new(G_LIST_MODEL(ordenado));
    gtk_single_selection_set_autoselect(a->selecao_procs, FALSE);
    gtk_single_selection_set_can_unselect(a->selecao_procs, TRUE);
    g_signal_connect(a->selecao_procs, "notify::selected", G_CALLBACK(ao_selecionar_proc), a);
    gtk_column_view_set_model(GTK_COLUMN_VIEW(cv), GTK_SELECTION_MODEL(a->selecao_procs));
    gtk_column_view_sort_by_column(GTK_COLUMN_VIEW(cv), c_cpu, GTK_SORT_DESCENDING);

    /* Topo: solicitar quantidade N de processos sob demanda */
    a->spin_procs = gtk_spin_button_new_with_range(1, PROTO_MAX_PROCESSES, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->spin_procs), 25);
    GtkWidget *bt_listar = gtk_button_new_with_label("Pedir PROCESSOS");
    g_signal_connect(bt_listar, "clicked", G_CALLBACK(ao_clicar_processos), a);

    GtkWidget *topo = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(topo), gtk_label_new("Quantidade:"));
    gtk_box_append(GTK_BOX(topo), a->spin_procs);
    gtk_box_append(GTK_BOX(topo), bt_listar);

    GtkWidget *rolagem = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(rolagem), cv);
    gtk_widget_set_vexpand(rolagem, TRUE);

    /* Rodape: encerrar processo selecionado */
    a->rot_sel_proc = gtk_label_new("Nenhum processo selecionado");
    gtk_widget_set_hexpand(a->rot_sel_proc, TRUE);
    gtk_label_set_xalign(GTK_LABEL(a->rot_sel_proc), 0.0f);
    GtkWidget *bt_kill = gtk_button_new_with_label("Encerrar (SIGTERM)");
    g_signal_connect(bt_kill, "clicked", G_CALLBACK(ao_encerrar_processo), a);

    GtkWidget *rodape = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(rodape), a->rot_sel_proc);
    gtk_box_append(GTK_BOX(rodape), bt_kill);

    GtkWidget *caixa = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_box_append(GTK_BOX(caixa), topo);
    gtk_box_append(GTK_BOX(caixa), rolagem);
    gtk_box_append(GTK_BOX(caixa), rodape);
    gtk_widget_set_margin_start(caixa, 10);
    gtk_widget_set_margin_end(caixa, 10);
    gtk_widget_set_margin_top(caixa, 8);
    gtk_widget_set_margin_bottom(caixa, 8);
    return caixa;
}

static GtkWidget *monta_tela_config(App *a) {
    a->spin_lim_cpu = gtk_spin_button_new_with_range(0.0, 100.0, 1.0);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->spin_lim_cpu), a->limite_cpu);
    GtkWidget *bt_cpu = gtk_button_new_with_label("Aplicar Limite CPU");
    g_signal_connect(bt_cpu, "clicked", G_CALLBACK(ao_aplicar_limite_cpu), a);

    a->spin_lim_temp = gtk_spin_button_new_with_range(0.0, 150.0, 1.0);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->spin_lim_temp), a->limite_temp);
    GtkWidget *bt_temp = gtk_button_new_with_label("Aplicar Limite Temp");
    g_signal_connect(bt_temp, "clicked", G_CALLBACK(ao_aplicar_limite_temp), a);

    GtkWidget *grade = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grade), 12);
    gtk_grid_set_column_spacing(GTK_GRID(grade), 10);

    gtk_grid_attach(GTK_GRID(grade), gtk_label_new("Limite de alerta CPU (%):"), 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grade), a->spin_lim_cpu, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grade), bt_cpu, 2, 0, 1, 1);

    gtk_grid_attach(GTK_GRID(grade), gtk_label_new("Limite de alerta Temperatura (°C):"), 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grade), a->spin_lim_temp, 1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grade), bt_temp, 2, 1, 1, 1);

    gtk_widget_set_margin_start(grade, 16);
    gtk_widget_set_margin_top(grade, 16);
    return grade;
}

/* ================= Ciclo de Vida da Janela ================= */

static void ao_destruir(GtkWidget *w, gpointer dados) {
    (void)w;
    App *a = dados;
    if (a->id_timer > 0) {
        g_source_remove(a->id_timer);
        a->id_timer = 0;
    }
    sock_finaliza(a);
}

static void ao_ativar(GtkApplication *app, gpointer dados) {
    setlocale(LC_NUMERIC, "C");
    App *a = dados;
    if (a->janela != NULL) {
        gtk_window_present(GTK_WINDOW(a->janela));
        return;
    }

    a->janela = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(a->janela), "SysGuard - Monitor do Sistema");
    gtk_window_set_default_size(GTK_WINDOW(a->janela), 680, 520);

    GtkWidget *pilha = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(pilha), GTK_STACK_TRANSITION_TYPE_SLIDE_LEFT_RIGHT);
    gtk_stack_add_titled(GTK_STACK(pilha), monta_tela_principal(a), "principal", "Painel & Gráfico");
    gtk_stack_add_titled(GTK_STACK(pilha), monta_tela_processos(a), "processos", "Processos");
    gtk_stack_add_titled(GTK_STACK(pilha), monta_tela_config(a), "config", "Configuração");

    GtkWidget *troca = gtk_stack_switcher_new();
    gtk_stack_switcher_set_stack(GTK_STACK_SWITCHER(troca), GTK_STACK(pilha));
    GtkWidget *barra = gtk_header_bar_new();
    gtk_header_bar_set_title_widget(GTK_HEADER_BAR(barra), troca);
    gtk_window_set_titlebar(GTK_WINDOW(a->janela), barra);

    a->rot_estado = gtk_label_new("Iniciando conexão com o daemon...");
    gtk_label_set_xalign(GTK_LABEL(a->rot_estado), 0.0f);
    gtk_widget_set_margin_start(a->rot_estado, 10);
    gtk_widget_set_margin_bottom(a->rot_estado, 6);

    GtkWidget *caixa = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_box_append(GTK_BOX(caixa), pilha);
    gtk_box_append(GTK_BOX(caixa), a->rot_estado);
    gtk_window_set_child(GTK_WINDOW(a->janela), caixa);

    g_signal_connect(a->janela, "destroy", G_CALLBACK(ao_destruir), a);

    sock_conecta(a);
    a->id_timer = g_timeout_add_seconds(1, ao_tick_continuo, a);
    gtk_window_present(GTK_WINDOW(a->janela));
}

int main(int argc, char *argv[]) {
    setlocale(LC_NUMERIC, "C");

    App a = { 0 };
    a.atualizacao_continua = TRUE;
    a.limite_cpu = 85.0;
    a.limite_temp = 80.0;
    sock_inicia(&a);

    GtkApplication *app = gtk_application_new("br.edu.ifsc.psl.sysguard",
                                              G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(app, "activate", G_CALLBACK(ao_ativar), &a);
    int status = g_application_run(G_APPLICATION(app), argc, argv);

    g_clear_object(&a.selecao_procs);
    g_clear_object(&a.store_procs);
    g_object_unref(app);
    return status;
}
