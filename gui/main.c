#include <gtk/gtk.h>
#include <gio/gunixsocketaddress.h>

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../comum/protocolo.h"

#define HIST_PONTOS 60

typedef enum {
    REQ_STATUS,
    REQ_HISTORICO,
    REQ_PROCESSOS,
    REQ_LIMITE,
    REQ_ENCERRAR
} TipoReq;

typedef struct {
    TipoReq tipo;
    char *comando;
} Pedido;

typedef struct {
    struct App *app;
    TipoReq tipo;
    char *comando;
    GSocketConnection *con;
    GDataInputStream *entrada;
    GPtrArray *linhas;
    guint restantes;
} Operacao;

typedef struct App {
    GtkWidget *janela;
    GtkWidget *estado;

    GtkWidget *cpu;
    GtkWidget *memoria;
    GtkWidget *carga;
    GtkWidget *temperatura;
    GtkWidget *bateria;
    GtkWidget *n_processos;

    GtkStringList *processos;
    GtkSingleSelection *selecao_processos;

    GtkWidget *grafico;
    double hist_cpu[HIST_PONTOS];
    double hist_carga[HIST_PONTOS];
    guint n_hist;

    GtkWidget *entrada_limite_cpu;
    GtkWidget *entrada_limite_temp;

    GQueue *fila;
    GCancellable *cancel;
    gboolean ocupado;
    gboolean fechando;

    guint timer_status;
    guint timer_listas;
} App;

/* ---------- Utilitários de interface e requisições ---------- */

static void define_estado(App *a, const char *texto)
{
    if (!a->fechando && a->estado != NULL)
        gtk_label_set_text(GTK_LABEL(a->estado), texto);
}

static void libera_pedido(gpointer dados)
{
    Pedido *p = dados;
    if (p == NULL)
        return;

    g_free(p->comando);
    g_free(p);
}

static void enfileira(App *a, TipoReq tipo, const char *comando)
{
    if (a->fechando)
        return;

    Pedido *p = g_new0(Pedido, 1);
    p->tipo = tipo;
    p->comando = g_strdup(comando);
    g_queue_push_tail(a->fila, p);

    define_estado(a, "Aguardando comunicação com o daemon...");
    /* A função é definida mais abaixo. */
    extern void processa_fila(App *);
    processa_fila(a);
}

static gboolean parse_uint(const char *texto, guint *valor)
{
    char *fim = NULL;
    errno = 0;
    unsigned long n = strtoul(texto, &fim, 10);

    if (errno != 0 || fim == texto || *fim != '\0' || n > G_MAXUINT)
        return FALSE;

    *valor = (guint)n;
    return TRUE;
}

static gboolean parse_campo_double(const char *linha, const char *chave,
                                   double *valor)
{
    char **campos = g_strsplit(linha, " ", -1);
    gboolean achou = FALSE;
    size_t tamanho = strlen(chave);

    for (guint i = 0; campos[i] != NULL; i++) {
        if (strncmp(campos[i], chave, tamanho) == 0 &&
            campos[i][tamanho] == '=') {
            char *fim = NULL;
            double n = g_ascii_strtod(campos[i] + tamanho + 1, &fim);
            if (fim != campos[i] + tamanho + 1 && *fim == '\0') {
                *valor = n;
                achou = TRUE;
            }
            break;
        }
    }

    g_strfreev(campos);
    return achou;
}

static gboolean parse_campo_u64(const char *linha, const char *chave,
                                guint64 *valor)
{
    char **campos = g_strsplit(linha, " ", -1);
    gboolean achou = FALSE;
    size_t tamanho = strlen(chave);

    for (guint i = 0; campos[i] != NULL; i++) {
        if (strncmp(campos[i], chave, tamanho) == 0 &&
            campos[i][tamanho] == '=') {
            char *fim = NULL;
            errno = 0;
            guint64 n = g_ascii_strtoull(campos[i] + tamanho + 1, &fim, 10);
            if (errno == 0 && fim != campos[i] + tamanho + 1 && *fim == '\0') {
                *valor = n;
                achou = TRUE;
            }
            break;
        }
    }

    g_strfreev(campos);
    return achou;
}

static gboolean parse_campo_int(const char *linha, const char *chave, int *valor)
{
    char **campos = g_strsplit(linha, " ", -1);
    gboolean achou = FALSE;
    size_t tamanho = strlen(chave);

    for (guint i = 0; campos[i] != NULL; i++) {
        if (strncmp(campos[i], chave, tamanho) == 0 &&
            campos[i][tamanho] == '=') {
            char *fim = NULL;
            long n = strtol(campos[i] + tamanho + 1, &fim, 10);
            if (fim != campos[i] + tamanho + 1 && *fim == '\0' &&
                n >= G_MININT && n <= G_MAXINT) {
                *valor = (int)n;
                achou = TRUE;
            }
            break;
        }
    }

    g_strfreev(campos);
    return achou;
}

static gboolean parse_linha_historico(const char *linha, double *cpu,
                                      double *carga)
{
    return parse_campo_double(linha, "cpu", cpu) &&
           parse_campo_double(linha, "carga", carga);
}

/* ---------- Histórico desenhado com Cairo ---------- */

static void desenha_linha(cairo_t *cr, int largura, int altura,
                          const double *valores, guint n, double maximo,
                          double r, double g, double b)
{
    if (n < 2)
        return;

    double dx = (double)largura / (HIST_PONTOS - 1);
    cairo_set_source_rgb(cr, r, g, b);
    cairo_set_line_width(cr, 2);

    for (guint i = 0; i < n; i++) {
        double x = (HIST_PONTOS - n + i) * dx;
        double y = altura - (valores[i] / maximo) * (altura - 24);

        if (i == 0)
            cairo_move_to(cr, x, y);
        else
            cairo_line_to(cr, x, y);
    }

    cairo_stroke(cr);
}

static void desenha_grafico(GtkDrawingArea *area, cairo_t *cr,
                            int largura, int altura, gpointer dados)
{
    (void)area;
    App *a = dados;

    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);

    cairo_set_source_rgb(cr, 0.85, 0.85, 0.85);
    cairo_set_line_width(cr, 1);
    for (int i = 1; i < 4; i++) {
        cairo_move_to(cr, 0, altura * i / 4.0);
        cairo_line_to(cr, largura, altura * i / 4.0);
    }
    cairo_stroke(cr);

    double max_carga = 1.0;
    for (guint i = 0; i < a->n_hist; i++) {
        if (a->hist_carga[i] > max_carga)
            max_carga = a->hist_carga[i];
    }

    desenha_linha(cr, largura, altura, a->hist_cpu, a->n_hist,
                  100.0, 0.15, 0.35, 0.85);
    desenha_linha(cr, largura, altura, a->hist_carga, a->n_hist,
                  max_carga, 0.18, 0.60, 0.25);

    cairo_set_source_rgb(cr, 0.15, 0.15, 0.15);
    cairo_move_to(cr, 8, 15);
    cairo_show_text(cr, "CPU (%) em azul; carga em verde");
}

static void atualiza_historico(App *a, GPtrArray *linhas)
{
    a->n_hist = 0;

    for (guint i = 1; i < linhas->len && a->n_hist < HIST_PONTOS; i++) {
        const char *linha = g_ptr_array_index(linhas, i);
        double cpu, carga;

        if (parse_linha_historico(linha, &cpu, &carga)) {
            a->hist_cpu[a->n_hist] = cpu;
            a->hist_carga[a->n_hist] = carga;
            a->n_hist++;
        }
    }

    gtk_widget_queue_draw(a->grafico);
}

/* ---------- Aplicação das respostas ---------- */

static void atualiza_status(App *a, const char *linha)
{
    double cpu, carga, temp;
    guint64 mem_usada, mem_total, processos;
    int bateria;

    if (!parse_campo_double(linha, "cpu", &cpu) ||
        !parse_campo_u64(linha, "mem_used_mb", &mem_usada) ||
        !parse_campo_u64(linha, "mem_tot_mb", &mem_total) ||
        !parse_campo_double(linha, "carga", &carga) ||
        !parse_campo_double(linha, "temp", &temp) ||
        !parse_campo_int(linha, "bat", &bateria) ||
        !parse_campo_u64(linha, "processos", &processos)) {
        define_estado(a, "Resposta STATUS inválida.");
        return;
    }

    char texto[128];

    g_snprintf(texto, sizeof texto, "CPU: %.1f%%", cpu);
    gtk_label_set_text(GTK_LABEL(a->cpu), texto);

    g_snprintf(texto, sizeof texto, "Memória: %" G_GUINT64_FORMAT
               " / %" G_GUINT64_FORMAT " MiB", mem_usada, mem_total);
    gtk_label_set_text(GTK_LABEL(a->memoria), texto);

    g_snprintf(texto, sizeof texto, "Carga (1 min): %.2f", carga);
    gtk_label_set_text(GTK_LABEL(a->carga), texto);

    if (temp < 0)
        gtk_label_set_text(GTK_LABEL(a->temperatura), "Temperatura: indisponível");
    else {
        g_snprintf(texto, sizeof texto, "Temperatura: %.1f °C", temp);
        gtk_label_set_text(GTK_LABEL(a->temperatura), texto);
    }

    if (bateria < 0)
        gtk_label_set_text(GTK_LABEL(a->bateria), "Bateria: indisponível");
    else {
        g_snprintf(texto, sizeof texto, "Bateria: %d%%", bateria);
        gtk_label_set_text(GTK_LABEL(a->bateria), texto);
    }

    g_snprintf(texto, sizeof texto, "Processos: %" G_GUINT64_FORMAT, processos);
    gtk_label_set_text(GTK_LABEL(a->n_processos), texto);
}

static void atualiza_processos(App *a, GPtrArray *linhas)
{
    guint existentes = g_list_model_get_n_items(G_LIST_MODEL(a->processos));
    gtk_string_list_splice(a->processos, 0, existentes, NULL);

    for (guint i = 1; i < linhas->len; i++) {
        const char *linha = g_ptr_array_index(linhas, i);
        gtk_string_list_append(a->processos, linha);
    }
}

static void aplica_resposta(Operacao *op)
{
    App *a = op->app;

    if (op->linhas->len == 0) {
        define_estado(a, "O daemon não enviou resposta.");
        return;
    }

    const char *cabecalho = g_ptr_array_index(op->linhas, 0);

    if (g_str_has_prefix(cabecalho, "ERRO")) {
        define_estado(a, cabecalho);
        return;
    }

    if (!g_str_has_prefix(cabecalho, "OK")) {
        define_estado(a, "Resposta desconhecida do daemon.");
        return;
    }

    switch (op->tipo) {
    case REQ_STATUS:
        atualiza_status(a, cabecalho);
        define_estado(a, "Status atualizado.");
        break;

    case REQ_HISTORICO:
        atualiza_historico(a, op->linhas);
        define_estado(a, "Histórico atualizado.");
        break;

    case REQ_PROCESSOS:
        atualiza_processos(a, op->linhas);
        define_estado(a, "Lista de processos atualizada.");
        break;

    case REQ_LIMITE:
        define_estado(a, cabecalho);
        break;

    case REQ_ENCERRAR:
        define_estado(a, cabecalho);
        break;
    }
}

/* ---------- Cliente assíncrono do socket ---------- */

static void finaliza_operacao(Operacao *op)
{
    App *a = op->app;

    if (op->entrada != NULL)
        g_object_unref(op->entrada);
    if (op->con != NULL) {
        g_io_stream_close(G_IO_STREAM(op->con), NULL, NULL);
        g_object_unref(op->con);
    }

    g_ptr_array_unref(op->linhas);
    g_free(op->comando);
    g_free(op);

    a->ocupado = FALSE;

    if (!a->fechando) {
        extern void processa_fila(App *);
        processa_fila(a);
    }
}

static void erro_operacao(Operacao *op, GError *erro)
{
    if (!op->app->fechando &&
        !g_error_matches(erro, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
        char texto[256];
        g_snprintf(texto, sizeof texto, "Falha na comunicação: %.210s",
                   erro->message);
        define_estado(op->app, texto);
    }

    g_clear_error(&erro);
    finaliza_operacao(op);
}

static void le_proxima_linha(Operacao *op);

static void ao_ler_linha(GObject *fonte, GAsyncResult *resultado,
                         gpointer dados)
{
    Operacao *op = dados;
    GError *erro = NULL;

    char *linha = g_data_input_stream_read_line_finish_utf8(
        G_DATA_INPUT_STREAM(fonte), resultado, NULL, &erro);

    if (linha == NULL) {
        if (erro == NULL)
            erro = g_error_new(G_IO_ERROR, G_IO_ERROR_CLOSED,
                               "conexão encerrada antes do fim da resposta");
        erro_operacao(op, erro);
        return;
    }

    if (strlen(linha) + 1 > PROTO_MAX_LINE) {
        g_free(linha);
        erro = g_error_new(G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                           "linha recebida excede PROTO_MAX_LINE");
        erro_operacao(op, erro);
        return;
    }

    if (op->linhas->len == 0) {
        if (g_str_has_prefix(linha, "ERRO")) {
            g_ptr_array_add(op->linhas, linha);
            aplica_resposta(op);
            finaliza_operacao(op);
            return;
        }

        if (op->tipo == REQ_HISTORICO || op->tipo == REQ_PROCESSOS) {
            guint n;
            if (sscanf(linha, "OK %u", &n) != 1) {
                g_free(linha);
                erro = g_error_new(G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                   "cabeçalho de lista inválido");
                erro_operacao(op, erro);
                return;
            }

            guint limite = (op->tipo == REQ_HISTORICO)
                               ? PROTO_MAX_HISTORY : PROTO_MAX_PROCESSES;
            if (n > limite) {
                g_free(linha);
                erro = g_error_new(G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                   "quantidade de linhas fora do limite");
                erro_operacao(op, erro);
                return;
            }

            op->restantes = n;
            g_ptr_array_add(op->linhas, linha);

            if (op->restantes == 0) {
                aplica_resposta(op);
                finaliza_operacao(op);
            } else {
                le_proxima_linha(op);
            }
            return;
        }
    } else if (op->restantes > 0) {
        op->restantes--;
    }

    g_ptr_array_add(op->linhas, linha);

    if (op->restantes == 0) {
        aplica_resposta(op);
        finaliza_operacao(op);
    } else {
        le_proxima_linha(op);
    }
}

static void le_proxima_linha(Operacao *op)
{
    g_data_input_stream_read_line_async(op->entrada, G_PRIORITY_DEFAULT,
                                        op->app->cancel, ao_ler_linha, op);
}

static void ao_escrever(GObject *fonte, GAsyncResult *resultado,
                        gpointer dados)
{
    Operacao *op = dados;
    GError *erro = NULL;

    if (!g_output_stream_write_all_finish(G_OUTPUT_STREAM(fonte), resultado,
                                          NULL, &erro)) {
        erro_operacao(op, erro);
        return;
    }

    le_proxima_linha(op);
}

static void ao_conectar(GObject *fonte, GAsyncResult *resultado,
                        gpointer dados)
{
    Operacao *op = dados;
    GError *erro = NULL;

    GSocketConnection *con = g_socket_client_connect_finish(
        G_SOCKET_CLIENT(fonte), resultado, &erro);

    if (con == NULL) {
        erro_operacao(op, erro);
        return;
    }

    op->con = con;
    op->entrada = g_data_input_stream_new(
        g_io_stream_get_input_stream(G_IO_STREAM(con)));

    GOutputStream *saida =
        g_io_stream_get_output_stream(G_IO_STREAM(con));
    char *mensagem = g_strconcat(op->comando, "\n", NULL);

    g_output_stream_write_all_async(saida, mensagem, strlen(mensagem),
                                    G_PRIORITY_DEFAULT, op->app->cancel,
                                    ao_escrever, op);
    g_free(mensagem);
}

static void inicia_operacao(App *a, Pedido *p)
{
    char caminho[PROTO_SOCKET_PATH_MAX];

    if (proto_socket_path(caminho, sizeof caminho) != 0) {
        define_estado(a, "Não foi possível montar o caminho do socket.");
        libera_pedido(p);
        return;
    }

    Operacao *op = g_new0(Operacao, 1);
    op->app = a;
    op->tipo = p->tipo;
    op->comando = g_strdup(p->comando);
    op->linhas = g_ptr_array_new_with_free_func(g_free);
    libera_pedido(p);

    GSocketAddress *endereco = g_unix_socket_address_new(caminho);
    GSocketClient *cliente = g_socket_client_new();

    g_socket_client_connect_async(cliente, G_SOCKET_CONNECTABLE(endereco),
                                  a->cancel, ao_conectar, op);

    g_object_unref(cliente);
    g_object_unref(endereco);
}

void processa_fila(App *a)
{
    if (a->fechando || a->ocupado)
        return;

    Pedido *p = g_queue_pop_head(a->fila);
    if (p == NULL)
        return;

    a->ocupado = TRUE;
    inicia_operacao(a, p);
}

/* ---------- Ações da interface ---------- */

static void ao_atualizar_status(GtkButton *botao, gpointer dados)
{
    (void)botao;
    enfileira(dados, REQ_STATUS, CMD_STATUS);
}

static void ao_atualizar_listas(GtkButton *botao, gpointer dados)
{
    (void)botao;
    App *a = dados;

    char caminho[64];
    g_snprintf(caminho, sizeof caminho, "%s %u",
               CMD_HISTORICO, PROTO_MAX_HISTORY);
    enfileira(a, REQ_HISTORICO, caminho);

    g_snprintf(caminho, sizeof caminho, "%s %u",
               CMD_PROCESSOS, PROTO_MAX_PROCESSES);
    enfileira(a, REQ_PROCESSOS, caminho);
}

static void ao_definir_limite_cpu(GtkButton *botao, gpointer dados)
{
    (void)botao;
    App *a = dados;
    const char *texto = gtk_editable_get_text(
        GTK_EDITABLE(a->entrada_limite_cpu));

    char *fim = NULL;
    double valor = g_ascii_strtod(texto, &fim);
    if (fim == texto || *fim != '\0' || valor < 0 || valor > 100) {
        define_estado(a, "Digite um limite de CPU entre 0 e 100.");
        return;
    }

    char numero[G_ASCII_DTOSTR_BUF_SIZE];
    g_ascii_formatd(numero, sizeof numero, "%.2f", valor);

    char comando[96];
    g_snprintf(comando, sizeof comando, "LIMITE cpu %s", numero);
    enfileira(a, REQ_LIMITE, comando);
}

static void ao_definir_limite_temp(GtkButton *botao, gpointer dados)
{
    (void)botao;
    App *a = dados;
    const char *texto = gtk_editable_get_text(
        GTK_EDITABLE(a->entrada_limite_temp));

    char *fim = NULL;
    double valor = g_ascii_strtod(texto, &fim);
    if (fim == texto || *fim != '\0' || valor < 0) {
        define_estado(a, "Digite uma temperatura não negativa.");
        return;
    }

    char numero[G_ASCII_DTOSTR_BUF_SIZE];
    g_ascii_formatd(numero, sizeof numero, "%.2f", valor);

    char comando[96];
    g_snprintf(comando, sizeof comando, "LIMITE temp %s", numero);
    enfileira(a, REQ_LIMITE, comando);
}

static void ao_encerrar_processo(GtkButton *botao, gpointer dados)
{
    (void)botao;
    App *a = dados;

    guint selecionado =
        gtk_single_selection_get_selected(a->selecao_processos);
    if (selecionado == GTK_INVALID_LIST_POSITION) {
        define_estado(a, "Selecione um processo primeiro.");
        return;
    }

    GtkStringObject *objeto = g_list_model_get_item(
        G_LIST_MODEL(a->processos), selecionado);
    if (objeto == NULL)
        return;

    const char *linha = gtk_string_object_get_string(objeto);
    guint pid;

    if (sscanf(linha, "%u", &pid) != 1 || pid == 0) {
        define_estado(a, "Não foi possível obter o PID selecionado.");
        g_object_unref(objeto);
        return;
    }

    char comando[64];
    g_snprintf(comando, sizeof comando, "%s %u", CMD_ENCERRAR, pid);
    enfileira(a, REQ_ENCERRAR, comando);
    g_object_unref(objeto);
}

/* ---------- Widgets GTK ---------- */

static void ao_criar_item(GtkSignalListItemFactory *f, GtkListItem *item,
                          gpointer dados)
{
    (void)f;
    (void)dados;

    GtkWidget *rotulo = gtk_label_new(NULL);
    gtk_label_set_xalign(GTK_LABEL(rotulo), 0.0f);
    gtk_list_item_set_child(item, rotulo);
}

static void ao_ligar_item(GtkSignalListItemFactory *f, GtkListItem *item,
                          gpointer dados)
{
    (void)f;
    (void)dados;

    GtkStringObject *objeto = gtk_list_item_get_item(item);
    GtkWidget *rotulo = gtk_list_item_get_child(item);

    gtk_label_set_text(GTK_LABEL(rotulo),
                       gtk_string_object_get_string(objeto));
}

static GtkWidget *cria_pagina_status(App *a)
{
    GtkWidget *caixa = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_top(caixa, 12);
    gtk_widget_set_margin_start(caixa, 12);
    gtk_widget_set_margin_end(caixa, 12);
    gtk_widget_set_margin_bottom(caixa, 12);

    a->cpu = gtk_label_new("CPU: --");
    a->memoria = gtk_label_new("Memória: --");
    a->carga = gtk_label_new("Carga (1 min): --");
    a->temperatura = gtk_label_new("Temperatura: --");
    a->bateria = gtk_label_new("Bateria: --");
    a->n_processos = gtk_label_new("Processos: --");

    GtkWidget *itens[] = {
        a->cpu, a->memoria, a->carga, a->temperatura,
        a->bateria, a->n_processos
    };

    for (guint i = 0; i < G_N_ELEMENTS(itens); i++) {
        gtk_label_set_xalign(GTK_LABEL(itens[i]), 0.0f);
        gtk_box_append(GTK_BOX(caixa), itens[i]);
    }

    GtkWidget *botao = gtk_button_new_with_label("Atualizar status");
    g_signal_connect(botao, "clicked",
                     G_CALLBACK(ao_atualizar_status), a);
    gtk_box_append(GTK_BOX(caixa), botao);

    a->grafico = gtk_drawing_area_new();
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(a->grafico), 440);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(a->grafico), 220);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(a->grafico),
                                   desenha_grafico, a, NULL);
    gtk_widget_set_vexpand(a->grafico, TRUE);
    gtk_box_append(GTK_BOX(caixa), a->grafico);

    return caixa;
}

static GtkWidget *cria_pagina_processos(App *a)
{
    GtkWidget *caixa = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_top(caixa, 8);
    gtk_widget_set_margin_start(caixa, 8);
    gtk_widget_set_margin_end(caixa, 8);
    gtk_widget_set_margin_bottom(caixa, 8);

    a->processos = gtk_string_list_new(NULL);
    a->selecao_processos = gtk_single_selection_new(
        G_LIST_MODEL(g_object_ref(a->processos)));
    gtk_single_selection_set_autoselect(a->selecao_processos, FALSE);
    gtk_single_selection_set_can_unselect(a->selecao_processos, TRUE);

    GtkListItemFactory *f = gtk_signal_list_item_factory_new();
    g_signal_connect(f, "setup", G_CALLBACK(ao_criar_item), NULL);
    g_signal_connect(f, "bind", G_CALLBACK(ao_ligar_item), NULL);

    GtkWidget *lista = gtk_list_view_new(
        GTK_SELECTION_MODEL(g_object_ref(a->selecao_processos)), f);

    GtkWidget *rolagem = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(rolagem), lista);
    gtk_widget_set_vexpand(rolagem, TRUE);
    gtk_box_append(GTK_BOX(caixa), rolagem);

    GtkWidget *botoes = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *atualizar = gtk_button_new_with_label("Atualizar listas");
    GtkWidget *encerrar = gtk_button_new_with_label("Encerrar selecionado");

    g_signal_connect(atualizar, "clicked",
                     G_CALLBACK(ao_atualizar_listas), a);
    g_signal_connect(encerrar, "clicked",
                     G_CALLBACK(ao_encerrar_processo), a);

    gtk_box_append(GTK_BOX(botoes), atualizar);
    gtk_box_append(GTK_BOX(botoes), encerrar);
    gtk_box_append(GTK_BOX(caixa), botoes);

    return caixa;
}

static GtkWidget *cria_pagina_limites(App *a)
{
    GtkWidget *caixa = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_top(caixa, 12);
    gtk_widget_set_margin_start(caixa, 12);
    gtk_widget_set_margin_end(caixa, 12);

    GtkWidget *rot_cpu = gtk_label_new("Limite de CPU (0–100%)");
    gtk_label_set_xalign(GTK_LABEL(rot_cpu), 0.0f);
    a->entrada_limite_cpu = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(a->entrada_limite_cpu), "85.0");

    GtkWidget *bt_cpu = gtk_button_new_with_label("Aplicar limite de CPU");
    g_signal_connect(bt_cpu, "clicked",
                     G_CALLBACK(ao_definir_limite_cpu), a);

    GtkWidget *rot_temp = gtk_label_new("Limite de temperatura (°C)");
    gtk_label_set_xalign(GTK_LABEL(rot_temp), 0.0f);
    a->entrada_limite_temp = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(a->entrada_limite_temp), "80.0");

    GtkWidget *bt_temp = gtk_button_new_with_label("Aplicar limite de temperatura");
    g_signal_connect(bt_temp, "clicked",
                     G_CALLBACK(ao_definir_limite_temp), a);

    gtk_box_append(GTK_BOX(caixa), rot_cpu);
    gtk_box_append(GTK_BOX(caixa), a->entrada_limite_cpu);
    gtk_box_append(GTK_BOX(caixa), bt_cpu);
    gtk_box_append(GTK_BOX(caixa), rot_temp);
    gtk_box_append(GTK_BOX(caixa), a->entrada_limite_temp);
    gtk_box_append(GTK_BOX(caixa), bt_temp);

    return caixa;
}

/* ---------- Janela e ciclo de vida ---------- */

static gboolean timer_status(gpointer dados)
{
    App *a = dados;
    enfileira(a, REQ_STATUS, CMD_STATUS);
    return G_SOURCE_CONTINUE;
}

static gboolean timer_listas(gpointer dados)
{
    App *a = dados;
    ao_atualizar_listas(NULL, a);
    return G_SOURCE_CONTINUE;
}

static void ao_destruir(GtkWidget *widget, gpointer dados)
{
    (void)widget;
    App *a = dados;

    a->fechando = TRUE;

    if (a->timer_status != 0)
        g_source_remove(a->timer_status);
    if (a->timer_listas != 0)
        g_source_remove(a->timer_listas);

    g_cancellable_cancel(a->cancel);

    while (!g_queue_is_empty(a->fila))
        libera_pedido(g_queue_pop_head(a->fila));
}

static void ao_ativar(GtkApplication *app, gpointer dados)
{
    App *a = dados;

    if (a->janela != NULL) {
        gtk_window_present(GTK_WINDOW(a->janela));
        return;
    }

    a->janela = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(a->janela), "Monitor do Sistema");
    gtk_window_set_default_size(GTK_WINDOW(a->janela), 680, 520);

    GtkWidget *pilha = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(pilha),
                                  GTK_STACK_TRANSITION_TYPE_SLIDE_LEFT_RIGHT);
    gtk_stack_add_titled(GTK_STACK(pilha), cria_pagina_status(a),
                         "status", "Status e histórico");
    gtk_stack_add_titled(GTK_STACK(pilha), cria_pagina_processos(a),
                         "processos", "Processos");
    gtk_stack_add_titled(GTK_STACK(pilha), cria_pagina_limites(a),
                         "limites", "Limites");

    GtkWidget *troca = gtk_stack_switcher_new();
    gtk_stack_switcher_set_stack(GTK_STACK_SWITCHER(troca), GTK_STACK(pilha));

    GtkWidget *barra = gtk_header_bar_new();
    gtk_header_bar_set_title_widget(GTK_HEADER_BAR(barra), troca);
    gtk_window_set_titlebar(GTK_WINDOW(a->janela), barra);

    a->estado = gtk_label_new("Conectando ao daemon...");
    gtk_label_set_xalign(GTK_LABEL(a->estado), 0.0f);
    gtk_widget_set_margin_start(a->estado, 8);
    gtk_widget_set_margin_end(a->estado, 8);
    gtk_widget_set_margin_bottom(a->estado, 6);

    GtkWidget *caixa = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_box_append(GTK_BOX(caixa), pilha);
    gtk_box_append(GTK_BOX(caixa), a->estado);
    gtk_window_set_child(GTK_WINDOW(a->janela), caixa);

    g_signal_connect(a->janela, "destroy", G_CALLBACK(ao_destruir), a);

    a->timer_status = g_timeout_add_seconds(3, timer_status, a);
    a->timer_listas = g_timeout_add_seconds(10, timer_listas, a);

    enfileira(a, REQ_STATUS, CMD_STATUS);
    ao_atualizar_listas(NULL, a);

    gtk_window_present(GTK_WINDOW(a->janela));
}

int main(int argc, char *argv[])
{
    App a = { 0 };

    a.fila = g_queue_new();
    a.cancel = g_cancellable_new();

    GtkApplication *app = gtk_application_new(
        "br.edu.ifsc.psl.sysguard", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(app, "activate", G_CALLBACK(ao_ativar), &a);

    int status = g_application_run(G_APPLICATION(app), argc, argv);

    a.fechando = TRUE;
    g_cancellable_cancel(a.cancel);

    while (!g_queue_is_empty(a.fila))
        libera_pedido(g_queue_pop_head(a.fila));

    g_queue_free(a.fila);
    g_object_unref(a.cancel);
    g_clear_object(&a.selecao_processos);
    g_clear_object(&a.processos);
    g_object_unref(app);

    return status;
}