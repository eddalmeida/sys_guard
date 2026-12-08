#ifndef APP_H
#define APP_H

#include <gtk/gtk.h>
#include <gio/gunixsocketaddress.h>
#include <stdbool.h>
#include <stdint.h>

#include "../comum/protocolo.h"

#define GUI_HISTORICO_GRAFICO 80U
#define GUI_HISTORICO_LISTA 20U

/* Item da tabela de processos (GObject para GtkColumnView) */
#define PROC_TYPE_ITEM (proc_item_get_type())
G_DECLARE_FINAL_TYPE(ProcItem, proc_item, PROC, ITEM, GObject)

struct _ProcItem {
    GObject parent;
    int32_t pid;
    char name[PROTO_MAX_PROCESS_NAME + 1U];
    double cpu_percent;
    uint64_t mem_mb;
};

ProcItem *proc_item_new(int32_t pid, const char *name, double cpu_percent, uint64_t mem_mb);

typedef struct {
    GtkWidget *janela;
    GtkWidget *rot_estado;
    guint id_timer;
    gboolean atualizacao_continua;

    /* Limites locais para destaque visual de alerta */
    double limite_cpu;
    double limite_temp;
    guint alertas_ativos;

    /* Aba 1: Painel & Historico */
    GtkWidget *rot_cpu, *bar_cpu;
    GtkWidget *rot_mem, *bar_mem;
    GtkWidget *rot_carga;
    GtkWidget *rot_temp;
    GtkWidget *rot_bat;
    GtkWidget *rot_procs_tot;
    GtkWidget *rot_alerta;
    GtkWidget *grafico;
    GtkWidget *spin_hist;
    GtkWidget *bt_atualizar_status;
    struct proto_history_item hist[PROTO_MAX_HISTORY];
    size_t hist_qtd;
    gboolean mostrar_historico_lista;

    /* Aba 2: Processos */
    GListStore *store_procs;
    GtkSingleSelection *selecao_procs;
    GtkWidget *rot_sel_proc;
    GtkWidget *spin_procs;

    /* Aba 3: Configuracao */
    GtkWidget *spin_lim_cpu;
    GtkWidget *spin_lim_temp;

    /* Rede assincrona (GIO) */
    GSocketConnection *con;
    GDataInputStream *entrada;
    GCancellable *cancel;
    gboolean conectando;
    gboolean escrevendo;
    GQueue *fila_cmds;        /* strings aguardando envio */
    GQueue *fila_pendentes;   /* comandos ja enviados aguardando resposta */
    int linhas_restantes;     /* > 0 quando lendo resposta multilinha */
    int modo_lista;           /* 1 = HISTORICO, 2 = PROCESSOS */
    GArray *buf_hist;
    GPtrArray *buf_procs;
} App;

/* Callbacks de atualizacao da UI chamados pelo modulo de rede */
void ui_atualiza_status(App *a, const struct proto_telemetry *t);
void ui_atualiza_historico(App *a, const struct proto_history_item *itens, size_t qtd);
void ui_atualiza_processos(App *a, GPtrArray *novos);
void ui_define_estado(App *a, const char *msg);

#endif
