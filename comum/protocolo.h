/* Definicoes compartilhadas pelo daemon e pela interface. */
#ifndef PROTOCOLO_H
#define PROTOCOLO_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/un.h>

#define PROTO_MAX_LINE          512U
#define PROTO_MAX_HISTORY       256U
#define PROTO_MAX_PROCESSES     256U
#define PROTO_MAX_PROCESS_NAME  64U
#define PROTO_SOCKET_NAME       "projeto.sock"
#define PROTO_SOCKET_PATH       "/tmp/" PROTO_SOCKET_NAME
#define PROTO_SOCKET_PATH_MAX   (sizeof(((struct sockaddr_un *)0)->sun_path))

#define CMD_STATUS      "STATUS"
#define CMD_HISTORICO   "HISTORICO"
#define CMD_PROCESSOS   "PROCESSOS"
#define CMD_LIMITE      "LIMITE"
#define CMD_ENCERRAR    "ENCERRAR"

#define RESP_OK         "OK"
#define RESP_ERRO       "ERRO"

/* Compatibilidade com o esqueleto existente do daemon e da interface. */
#define MAX_LINHA PROTO_MAX_LINE
#define NOME_SOCKET PROTO_SOCKET_NAME

enum {
    ERRO_COMANDO_DESCONHECIDO = 1,
    ERRO_ARGUMENTOS = 2,
    ERRO_INTERNO = 9
};

struct proto_telemetry {
    double cpu_percent;
    uint64_t mem_used_mb;
    uint64_t mem_total_mb;
    double load;
    double temperature_c;
    int32_t battery_percent;
    uint32_t process_count;
};

struct proto_process {
    int32_t pid;
    char name[PROTO_MAX_PROCESS_NAME + 1U];
    double cpu_percent;
    uint64_t mem_mb;
};

struct proto_history_item {
    double cpu_percent;
    double load;
};

static inline int proto_socket_path(char *buf, size_t size)
{
    const char *runtime_dir = getenv("XDG_RUNTIME_DIR");
    const char *dir = (runtime_dir != NULL && runtime_dir[0] != '\0')
                          ? runtime_dir
                          : "/tmp";
    int written;

    if (buf == NULL || size == 0U)
        return -1;

    written = snprintf(buf, size, "%s/%s", dir, PROTO_SOCKET_NAME);
    if (written < 0 || (size_t)written >= size)
        return -1;

    return 0;
}

/* Mantem a API usada pelo esqueleto atual; prefira verificar o retorno acima. */
static inline void caminho_socket(char *buf, size_t size)
{
    (void)proto_socket_path(buf, size);
}

#endif
