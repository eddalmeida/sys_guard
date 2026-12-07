#ifndef PROTOCOLO_CMD_H
#define PROTOCOLO_CMD_H

#include <signal.h>

/* Thread periodica que atualiza a telemetria e o historico (Requisito R2). */
void *thread_coletora(void *arg);

/* Acorda a thread coletora durante o encerramento do daemon. */
void acorda_coletora(void);

/* Interpreta uma linha de comando do cliente e envia a resposta pelo socket fd. */
int processa_e_envia_resposta(int fd, char *linha);

int envia_tudo(int fd, const char *buf, size_t n);

/* Flag global compartilhada para encerramento limpo. */
extern volatile sig_atomic_t encerrar;

#endif
