#ifndef COLETA_H
#define COLETA_H

#include <stddef.h>
#include "../comum/protocolo.h"

#define MAX_PROC_SCAN 2048

/* Coleta todas as metricas atuais (/proc e /sys) e preenche a lista de processos
 * ordenada decrescentemente por uso de CPU. */
void coleta_sistema(struct proto_telemetry *out_tel,
                    struct proto_process *out_procs,
                    size_t max_procs,
                    size_t *out_qtd_procs);

#endif
