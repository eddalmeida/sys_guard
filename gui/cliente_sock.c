#include "cliente_sock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    MODO_NENHUM = 0,
    MODO_HISTORICO = 1,
    MODO_PROCESSOS = 2
};

static void desconecta_interno(App *a, const char *motivo) {
    if (a->con != NULL)
        g_io_stream_close(G_IO_STREAM(a->con), NULL, NULL);
    g_clear_object(&a->entrada);
    g_clear_object(&a->con);
    a->conectando = FALSE;
    a->escrevendo = FALSE;
    a->linhas_restantes = 0;
    a->modo_lista = MODO_NENHUM;

    while (!g_queue_is_empty(a->fila_cmds))
        g_free(g_queue_pop_head(a->fila_cmds));
    while (!g_queue_is_empty(a->fila_pendentes))
        g_free(g_queue_pop_head(a->fila_pendentes));

    if (a->buf_hist->len > 0)
        g_array_set_size(a->buf_hist, 0);
    if (a->buf_procs->len > 0)
        g_ptr_array_set_size(a->buf_procs, 0);

    if (motivo != NULL)
        ui_define_estado(a, motivo);
}

static void tenta_enviar_proximo(App *a);

static void ao_escrita_concluida(GObject *fonte, GAsyncResult *res, gpointer dados) {
    App *a = dados;
    GError *erro = NULL;
    if (!g_output_stream_write_all_finish(G_OUTPUT_STREAM(fonte), res, NULL, &erro)) {
        if (!g_error_matches(erro, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
            char msg[160];
            snprintf(msg, sizeof msg, "erro de envio: %s", erro->message);
            desconecta_interno(a, msg);
        }
        g_clear_error(&erro);
        return;
    }
    a->escrevendo = FALSE;
    tenta_enviar_proximo(a);
}

static void tenta_enviar_proximo(App *a) {
    if (a->con == NULL || a->escrevendo || g_queue_is_empty(a->fila_cmds))
        return;

    char *cmd = g_queue_pop_head(a->fila_cmds);
    g_queue_push_tail(a->fila_pendentes, g_strdup(cmd));

    GOutputStream *saida = g_io_stream_get_output_stream(G_IO_STREAM(a->con));
    a->escrevendo = TRUE;
    g_output_stream_write_all_async(saida, cmd, strlen(cmd), G_PRIORITY_DEFAULT,
                                    a->cancel, ao_escrita_concluida, a);
    g_free(cmd);
}

static void processa_linha_recebida(App *a, const char *linha) {
    /* 1. Estamos no meio de uma resposta multilinha (HISTORICO ou PROCESSOS) */
    if (a->linhas_restantes > 0) {
        if (a->modo_lista == MODO_HISTORICO) {
            struct proto_history_item item = {0};
            if (sscanf(linha, "cpu=%lf carga=%lf", &item.cpu_percent, &item.load) == 2) {
                g_array_append_val(a->buf_hist, item);
            }
        } else if (a->modo_lista == MODO_PROCESSOS) {
            int32_t pid = 0;
            char nome[PROTO_MAX_PROCESS_NAME + 1U] = {0};
            double cpu = 0.0;
            unsigned long mem = 0;
            if (sscanf(linha, "%d %64s %lf %lu", &pid, nome, &cpu, &mem) == 4) {
                g_ptr_array_add(a->buf_procs, proc_item_new(pid, nome, cpu, (uint64_t)mem));
            }
        }

        a->linhas_restantes--;
        if (a->linhas_restantes == 0) {
            if (a->modo_lista == MODO_HISTORICO) {
                ui_atualiza_historico(a, (struct proto_history_item *)a->buf_hist->data,
                                      a->buf_hist->len);
                g_array_set_size(a->buf_hist, 0);
            } else if (a->modo_lista == MODO_PROCESSOS) {
                ui_atualiza_processos(a, a->buf_procs);
                g_ptr_array_set_size(a->buf_procs, 0);
            }
            a->modo_lista = MODO_NENHUM;
        }
        return;
    }

    /* 2. Linha de cabecalho correspondente ao comando mais antigo pendente */
    char *cmd_orig = g_queue_pop_head(a->fila_pendentes);
    if (cmd_orig == NULL)
        return;

    if (strncmp(linha, "ERRO", 4) == 0) {
        ui_define_estado(a, linha);
        g_free(cmd_orig);
        return;
    }

    if (strncmp(cmd_orig, CMD_HISTORICO, strlen(CMD_HISTORICO)) == 0) {
        int requisitadas = 0;
        a->mostrar_historico_lista =
            sscanf(cmd_orig, "HISTORICO %d", &requisitadas) == 1 &&
            requisitadas <= (int)GUI_HISTORICO_LISTA;
    }

    if (strncmp(cmd_orig, CMD_STATUS, strlen(CMD_STATUS)) == 0) {
        struct proto_telemetry t = {0};
        unsigned long m_used = 0, m_tot = 0;
        int n = sscanf(linha,
                       "OK cpu=%lf mem_used_mb=%lu mem_tot_mb=%lu carga=%lf temp=%lf bat=%d processos=%u",
                       &t.cpu_percent, &m_used, &m_tot, &t.load,
                       &t.temperature_c, &t.battery_percent, &t.process_count);
        if (n == 7) {
            t.mem_used_mb = m_used;
            t.mem_total_mb = m_tot;
            ui_atualiza_status(a, &t);
        }
    } else if (strncmp(cmd_orig, CMD_HISTORICO, strlen(CMD_HISTORICO)) == 0) {
        int qtd = 0;
        if (sscanf(linha, "OK %d", &qtd) == 1) {
            g_array_set_size(a->buf_hist, 0);
            if (qtd > 0) {
                a->linhas_restantes = qtd;
                a->modo_lista = MODO_HISTORICO;
            } else {
                ui_atualiza_historico(a, NULL, 0);
            }
        }
    } else if (strncmp(cmd_orig, CMD_PROCESSOS, strlen(CMD_PROCESSOS)) == 0) {
        int qtd = 0;
        if (sscanf(linha, "OK %d", &qtd) == 1) {
            g_ptr_array_set_size(a->buf_procs, 0);
            if (qtd > 0) {
                a->linhas_restantes = qtd;
                a->modo_lista = MODO_PROCESSOS;
            } else {
                ui_atualiza_processos(a, a->buf_procs);
            }
        }
    } else if (strncmp(cmd_orig, CMD_LIMITE, strlen(CMD_LIMITE)) == 0) {
        ui_define_estado(a, "Limite configurado com sucesso (OK)");
    } else if (strncmp(cmd_orig, CMD_ENCERRAR, strlen(CMD_ENCERRAR)) == 0) {
        ui_define_estado(a, "Sinal SIGTERM enviado ao processo (OK)");
    }

    g_free(cmd_orig);
}

static void le_proxima_linha(App *a);

static void ao_ler_linha(GObject *fonte, GAsyncResult *res, gpointer dados) {
    App *a = dados;
    GError *erro = NULL;
    char *linha = g_data_input_stream_read_line_finish_utf8(G_DATA_INPUT_STREAM(fonte),
                                                            res, NULL, &erro);
    if (g_error_matches(erro, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
        g_error_free(erro);
        return;
    }
    if (linha == NULL) {
        desconecta_interno(a, erro ? erro->message : "daemon desconectado (tentando reconectar...)");
        g_clear_error(&erro);
        return;
    }

    processa_linha_recebida(a, linha);
    g_free(linha);
    le_proxima_linha(a);
}

static void le_proxima_linha(App *a) {
    if (a->entrada != NULL) {
        g_data_input_stream_read_line_async(a->entrada, G_PRIORITY_DEFAULT, a->cancel,
                                            ao_ler_linha, a);
    }
}

static void ao_conectado(GObject *fonte, GAsyncResult *res, gpointer dados) {
    App *a = dados;
    GError *erro = NULL;
    GSocketConnection *con = g_socket_client_connect_finish(G_SOCKET_CLIENT(fonte), res, &erro);
    a->conectando = FALSE;

    if (con == NULL) {
        if (!g_error_matches(erro, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
            char msg[192];
            snprintf(msg, sizeof msg, "aguardando daemon (%s)...", erro->message);
            ui_define_estado(a, msg);
        }
        g_clear_error(&erro);
        return;
    }

    a->con = con;
    a->entrada = g_data_input_stream_new(g_io_stream_get_input_stream(G_IO_STREAM(con)));

    char caminho[PROTO_SOCKET_PATH_MAX];
    proto_socket_path(caminho, sizeof caminho);
    char msg[192];
    snprintf(msg, sizeof msg, "conectado em %s", caminho);
    ui_define_estado(a, msg);

    le_proxima_linha(a);
    sock_envia_comando(a, "STATUS\n");
    sock_envia_comando(a, "HISTORICO 80\n");
    sock_envia_comando(a, "PROCESSOS 25\n");
}

void sock_conecta(App *a) {
    if (a->con != NULL || a->conectando)
        return;

    char caminho[PROTO_SOCKET_PATH_MAX];
    if (proto_socket_path(caminho, sizeof caminho) < 0) {
        ui_define_estado(a, "erro: caminho do socket invalido");
        return;
    }

    a->conectando = TRUE;
    GSocketAddress *end = g_unix_socket_address_new(caminho);
    GSocketClient *cli = g_socket_client_new();
    g_socket_client_connect_async(cli, G_SOCKET_CONNECTABLE(end), a->cancel, ao_conectado, a);
    g_object_unref(cli);
    g_object_unref(end);
}

void sock_envia_comando(App *a, const char *cmd) {
    if (a->con == NULL) {
        sock_conecta(a);
        return;
    }
    /* Evita acumular comandos repetidos se a fila ja tiver muitos pendentes */
    if (g_queue_get_length(a->fila_cmds) >= 8)
        return;

    g_queue_push_tail(a->fila_cmds, g_strdup(cmd));
    tenta_enviar_proximo(a);
}

void sock_inicia(App *a) {
    a->cancel = g_cancellable_new();
    a->fila_cmds = g_queue_new();
    a->fila_pendentes = g_queue_new();
    a->buf_hist = g_array_new(FALSE, TRUE, sizeof(struct proto_history_item));
    a->buf_procs = g_ptr_array_new_with_free_func(g_object_unref);
}

void sock_finaliza(App *a) {
    g_cancellable_cancel(a->cancel);
    desconecta_interno(a, NULL);
    g_queue_free(a->fila_cmds);
    g_queue_free(a->fila_pendentes);
    g_array_free(a->buf_hist, TRUE);
    g_ptr_array_unref(a->buf_procs);
    g_object_unref(a->cancel);
}
