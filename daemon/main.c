#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <locale.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "../comum/protocolo.h"
#include "protocolo_cmd.h"

#define MAX_CLIENTES 64

volatile sig_atomic_t encerrar = 0;

typedef struct {
    bool ativo;
    int fd;
    pthread_t tid;
} slot_cliente_t;

typedef struct {
    int slot;
    int fd;
} arg_cliente_t;

static pthread_mutex_t clientes_mtx = PTHREAD_MUTEX_INITIALIZER;
static slot_cliente_t clientes[MAX_CLIENTES];

static void ao_sinal(int sig) {
    (void)sig;
    encerrar = 1;
}

static int registra_cliente(int fd, int *slot_out) {
    pthread_mutex_lock(&clientes_mtx);
    for (int i = 0; i < MAX_CLIENTES; i++) {
        if (!clientes[i].ativo) {
            clientes[i].ativo = true;
            clientes[i].fd = fd;
            *slot_out = i;
            pthread_mutex_unlock(&clientes_mtx);
            return 0;
        }
    }
    pthread_mutex_unlock(&clientes_mtx);
    return -1;
}

static void desconecta_todos_clientes(void) {
    pthread_mutex_lock(&clientes_mtx);
    for (int i = 0; i < MAX_CLIENTES; i++) {
        if (clientes[i].ativo && clientes[i].fd >= 0) {
            shutdown(clientes[i].fd, SHUT_RDWR);
        }
    }
    pthread_mutex_unlock(&clientes_mtx);
}

static void aguarda_todos_clientes(void) {
    for (int i = 0; i < MAX_CLIENTES; i++) {
        pthread_mutex_lock(&clientes_mtx);
        bool ativo = clientes[i].ativo;
        pthread_t tid = clientes[i].tid;
        pthread_mutex_unlock(&clientes_mtx);

        if (ativo) {
            pthread_join(tid, NULL);
            pthread_mutex_lock(&clientes_mtx);
            clientes[i].ativo = false;
            clientes[i].fd = -1;
            pthread_mutex_unlock(&clientes_mtx);
        }
    }
}

static void *atende_cliente(void *arg) {
    arg_cliente_t *info = (arg_cliente_t *)arg;
    int slot = info->slot;
    int fd = info->fd;
    free(info);

    char buf[PROTO_MAX_LINE];
    size_t usado = 0;

    while (!encerrar) {
        ssize_t r = read(fd, buf + usado, sizeof buf - usado);
        if (r == 0)
            break;
        if (r < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        usado += (size_t)r;

        char *ini = buf, *fim;
        while ((fim = memchr(ini, '\n', usado - (size_t)(ini - buf))) != NULL) {
            *fim = '\0';
            if (fim > ini && fim[-1] == '\r')
                fim[-1] = '\0';

            if (processa_e_envia_resposta(fd, ini) < 0)
                goto fim;

            ini = fim + 1;
        }

        usado -= (size_t)(ini - buf);
        memmove(buf, ini, usado);

        if (usado == sizeof buf) {
            const char *e = "ERRO linha muito longa\n";
            (void)envia_tudo(fd, e, strlen(e));
            break;
        }
    }

fim:
    close(fd);
    pthread_mutex_lock(&clientes_mtx);
    clientes[slot].fd = -1;
    pthread_mutex_unlock(&clientes_mtx);
    return NULL;
}

static int ja_rodando(const struct sockaddr_un *end) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
        return 0;
    int ok = connect(fd, (const struct sockaddr *)end, sizeof *end) == 0;
    close(fd);
    return ok;
}

int main(void) {
    setlocale(LC_NUMERIC, "C");

    struct sockaddr_un end = { .sun_family = AF_UNIX };
    if (proto_socket_path(end.sun_path, sizeof end.sun_path) < 0) {
        fprintf(stderr, "projetod: caminho do socket invalido\n");
        return 1;
    }

    if (ja_rodando(&end)) {
        fprintf(stderr, "projetod: ja existe um daemon em %s\n", end.sun_path);
        return 1;
    }
    unlink(end.sun_path);

    struct sigaction sa = { .sa_handler = ao_sinal };
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    int srv = socket(AF_UNIX, SOCK_STREAM, 0);
    if (srv < 0) {
        perror("socket");
        return 1;
    }
    if (bind(srv, (struct sockaddr *)&end, sizeof end) < 0) {
        perror("bind");
        close(srv);
        return 1;
    }
    if (listen(srv, 16) < 0) {
        perror("listen");
        close(srv);
        unlink(end.sun_path);
        return 1;
    }

    pthread_t tid_coletora;
    if (pthread_create(&tid_coletora, NULL, thread_coletora, NULL) != 0) {
        fprintf(stderr, "projetod: falha ao criar thread coletora\n");
        close(srv);
        unlink(end.sun_path);
        return 1;
    }

    fprintf(stderr, "projetod: escutando em %s\n", end.sun_path);

    while (!encerrar) {
        int con = accept(srv, NULL, NULL);
        if (con < 0) {
            if (errno == EINTR)
                continue;
            if (!encerrar)
                perror("accept");
            continue;
        }

        int slot = -1;
        if (registra_cliente(con, &slot) < 0) {
            const char *e = "ERRO servidor ocupado\n";
            (void)envia_tudo(con, e, strlen(e));
            close(con);
            continue;
        }

        arg_cliente_t *arg = malloc(sizeof *arg);
        if (arg == NULL) {
            pthread_mutex_lock(&clientes_mtx);
            clientes[slot].ativo = false;
            clientes[slot].fd = -1;
            pthread_mutex_unlock(&clientes_mtx);
            close(con);
            continue;
        }
        arg->slot = slot;
        arg->fd = con;

        pthread_mutex_lock(&clientes_mtx);
        int rc = pthread_create(&clientes[slot].tid, NULL, atende_cliente, arg);
        if (rc != 0) {
            clientes[slot].ativo = false;
            clientes[slot].fd = -1;
            pthread_mutex_unlock(&clientes_mtx);
            free(arg);
            close(con);
            continue;
        }
        pthread_mutex_unlock(&clientes_mtx);
    }

    fprintf(stderr, "projetod: encerrando\n");
    acorda_coletora();
    desconecta_todos_clientes();

    pthread_join(tid_coletora, NULL);
    aguarda_todos_clientes();

    close(srv);
    unlink(end.sun_path);
    return 0;
}
