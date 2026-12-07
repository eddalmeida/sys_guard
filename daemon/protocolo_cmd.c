#define _POSIX_C_SOURCE 200809L

#include "protocolo_cmd.h"
#include "coleta.h"
#include "../comum/protocolo.h"

#include <ctype.h>
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static pthread_mutex_t estado_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t encerrar_cond = PTHREAD_COND_INITIALIZER;

static struct proto_telemetry telemetria_atual;
static struct proto_history_item historico[PROTO_MAX_HISTORY];
static size_t hist_inicio = 0;
static size_t hist_qtd = 0;

static struct proto_process lista_processos[MAX_PROC_SCAN];
static size_t num_processos_lista = 0;

static double limite_cpu = 85.0;
static double limite_temp = 80.0;

static void atualiza_amostra_sistema(void) {
    struct proto_telemetry nova = {0};
    static struct proto_process temp_procs[MAX_PROC_SCAN];
    size_t temp_qtd = 0;

    coleta_sistema(&nova, temp_procs, MAX_PROC_SCAN, &temp_qtd);

    pthread_mutex_lock(&estado_mtx);
    telemetria_atual = nova;

    size_t idx = (hist_inicio + hist_qtd) % PROTO_MAX_HISTORY;
    historico[idx].cpu_percent = nova.cpu_percent;
    historico[idx].load = nova.load;
    if (hist_qtd < PROTO_MAX_HISTORY) {
        hist_qtd++;
    } else {
        hist_inicio = (hist_inicio + 1) % PROTO_MAX_HISTORY;
    }

    memcpy(lista_processos, temp_procs, temp_qtd * sizeof(struct proto_process));
    num_processos_lista = temp_qtd;
    pthread_mutex_unlock(&estado_mtx);
}

void *thread_coletora(void *arg) {
    (void)arg;
    atualiza_amostra_sistema();

    while (!encerrar) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += 1;

        pthread_mutex_lock(&estado_mtx);
        if (!encerrar) {
            pthread_cond_timedwait(&encerrar_cond, &estado_mtx, &ts);
        }
        pthread_mutex_unlock(&estado_mtx);

        if (encerrar)
            break;

        atualiza_amostra_sistema();
    }
    return NULL;
}

void acorda_coletora(void) {
    pthread_mutex_lock(&estado_mtx);
    pthread_cond_broadcast(&encerrar_cond);
    pthread_mutex_unlock(&estado_mtx);
}

int envia_tudo(int fd, const char *buf, size_t n) {
    while (n > 0) {
        ssize_t w = write(fd, buf, n);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        buf += w;
        n -= (size_t)w;
    }
    return 0;
}

static bool parse_long_estrito(const char *str, long *out) {
    if (str == NULL || *str == '\0' || isspace((unsigned char)*str))
        return false;
    errno = 0;
    char *end = NULL;
    long val = strtol(str, &end, 10);
    if (errno != 0 || end == str || *end != '\0')
        return false;
    *out = val;
    return true;
}

static bool parse_double_estrito(const char *str, double *out) {
    if (str == NULL || *str == '\0' || isspace((unsigned char)*str))
        return false;
    errno = 0;
    char *end = NULL;
    double val = strtod(str, &end);
    if (errno != 0 || end == str || *end != '\0')
        return false;
    *out = val;
    return true;
}

int processa_e_envia_resposta(int fd, char *linha) {
    char resp[PROTO_MAX_LINE];

    if (strcmp(linha, "PING") == 0) {
        snprintf(resp, sizeof resp, "OK PONG\n");
        return envia_tudo(fd, resp, strlen(resp));
    }

    if (strcmp(linha, CMD_STATUS) == 0) {
        struct proto_telemetry t;
        pthread_mutex_lock(&estado_mtx);
        t = telemetria_atual;
        pthread_mutex_unlock(&estado_mtx);

        snprintf(resp, sizeof resp,
                 "OK cpu=%.1f mem_used_mb=%lu mem_tot_mb=%lu carga=%.2f temp=%.1f bat=%d processos=%u\n",
                 t.cpu_percent,
                 (unsigned long)t.mem_used_mb,
                 (unsigned long)t.mem_total_mb,
                 t.load,
                 t.temperature_c,
                 t.battery_percent,
                 t.process_count);
        return envia_tudo(fd, resp, strlen(resp));
    }

    if (strncmp(linha, CMD_HISTORICO, strlen(CMD_HISTORICO)) == 0 &&
        (linha[strlen(CMD_HISTORICO)] == '\0' || linha[strlen(CMD_HISTORICO)] == ' ')) {
        char *arg = linha + strlen(CMD_HISTORICO);
        while (*arg == ' ') arg++;

        long n_req = 0;
        if (!parse_long_estrito(arg, &n_req) || n_req < 1 || n_req > (long)PROTO_MAX_HISTORY) {
            snprintf(resp, sizeof resp, "ERRO valor invalido\n");
            return envia_tudo(fd, resp, strlen(resp));
        }

        struct proto_history_item copia[PROTO_MAX_HISTORY];
        size_t enviar_qtd = 0;

        pthread_mutex_lock(&estado_mtx);
        enviar_qtd = (hist_qtd < (size_t)n_req) ? hist_qtd : (size_t)n_req;
        size_t offset = hist_qtd - enviar_qtd;
        for (size_t i = 0; i < enviar_qtd; i++) {
            size_t idx = (hist_inicio + offset + i) % PROTO_MAX_HISTORY;
            copia[i] = historico[idx];
        }
        pthread_mutex_unlock(&estado_mtx);

        snprintf(resp, sizeof resp, "OK %zu\n", enviar_qtd);
        if (envia_tudo(fd, resp, strlen(resp)) < 0)
            return -1;

        for (size_t i = 0; i < enviar_qtd; i++) {
            snprintf(resp, sizeof resp, "cpu=%.1f carga=%.2f\n",
                     copia[i].cpu_percent, copia[i].load);
            if (envia_tudo(fd, resp, strlen(resp)) < 0)
                return -1;
        }
        return 0;
    }

    if (strncmp(linha, CMD_PROCESSOS, strlen(CMD_PROCESSOS)) == 0 &&
        (linha[strlen(CMD_PROCESSOS)] == '\0' || linha[strlen(CMD_PROCESSOS)] == ' ')) {
        char *arg = linha + strlen(CMD_PROCESSOS);
        while (*arg == ' ') arg++;

        long n_req = 0;
        if (!parse_long_estrito(arg, &n_req) || n_req < 1 || n_req > (long)PROTO_MAX_PROCESSES) {
            snprintf(resp, sizeof resp, "ERRO valor invalido\n");
            return envia_tudo(fd, resp, strlen(resp));
        }

        struct proto_process copia[PROTO_MAX_PROCESSES];
        size_t enviar_qtd = 0;

        pthread_mutex_lock(&estado_mtx);
        enviar_qtd = (num_processos_lista < (size_t)n_req) ? num_processos_lista : (size_t)n_req;
        memcpy(copia, lista_processos, enviar_qtd * sizeof(struct proto_process));
        pthread_mutex_unlock(&estado_mtx);

        snprintf(resp, sizeof resp, "OK %zu\n", enviar_qtd);
        if (envia_tudo(fd, resp, strlen(resp)) < 0)
            return -1;

        for (size_t i = 0; i < enviar_qtd; i++) {
            snprintf(resp, sizeof resp, "%d %s %.1f %lu\n",
                     copia[i].pid,
                     copia[i].name,
                     copia[i].cpu_percent,
                     (unsigned long)copia[i].mem_mb);
            if (envia_tudo(fd, resp, strlen(resp)) < 0)
                return -1;
        }
        return 0;
    }

    if (strncmp(linha, CMD_LIMITE, strlen(CMD_LIMITE)) == 0 &&
        (linha[strlen(CMD_LIMITE)] == '\0' || linha[strlen(CMD_LIMITE)] == ' ')) {
        char *p = linha + strlen(CMD_LIMITE);
        while (*p == ' ') p++;

        char *espaco = strchr(p, ' ');
        if (!espaco) {
            snprintf(resp, sizeof resp, "ERRO valor invalido\n");
            return envia_tudo(fd, resp, strlen(resp));
        }
        *espaco = '\0';
        char *val_str = espaco + 1;
        while (*val_str == ' ') val_str++;

        double val = 0.0;
        if (!parse_double_estrito(val_str, &val)) {
            snprintf(resp, sizeof resp, "ERRO valor invalido\n");
            return envia_tudo(fd, resp, strlen(resp));
        }

        if (strcmp(p, "cpu") == 0 && val >= 0.0 && val <= 100.0) {
            pthread_mutex_lock(&estado_mtx);
            limite_cpu = val;
            pthread_mutex_unlock(&estado_mtx);
            snprintf(resp, sizeof resp, "OK\n");
        } else if (strcmp(p, "temp") == 0 && val >= 0.0) {
            pthread_mutex_lock(&estado_mtx);
            limite_temp = val;
            pthread_mutex_unlock(&estado_mtx);
            snprintf(resp, sizeof resp, "OK\n");
        } else {
            snprintf(resp, sizeof resp, "ERRO valor invalido\n");
        }
        return envia_tudo(fd, resp, strlen(resp));
    }

    if (strncmp(linha, CMD_ENCERRAR, strlen(CMD_ENCERRAR)) == 0 &&
        (linha[strlen(CMD_ENCERRAR)] == '\0' || linha[strlen(CMD_ENCERRAR)] == ' ')) {
        char *arg = linha + strlen(CMD_ENCERRAR);
        while (*arg == ' ') arg++;

        long pid = 0;
        if (!parse_long_estrito(arg, &pid) || pid <= 0) {
            snprintf(resp, sizeof resp, "ERRO pid invalido\n");
            return envia_tudo(fd, resp, strlen(resp));
        }

        if (kill((pid_t)pid, SIGTERM) == 0) {
            snprintf(resp, sizeof resp, "OK\n");
        } else if (errno == ESRCH) {
            snprintf(resp, sizeof resp, "ERRO processo inexistente\n");
        } else if (errno == EPERM) {
            snprintf(resp, sizeof resp, "ERRO permissao negada\n");
        } else {
            snprintf(resp, sizeof resp, "ERRO falha ao enviar sinal\n");
        }
        return envia_tudo(fd, resp, strlen(resp));
    }

    snprintf(resp, sizeof resp, "ERRO comando desconhecido\n");
    return envia_tudo(fd, resp, strlen(resp));
}
