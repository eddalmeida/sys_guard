#ifndef CLIENTE_SOCK_H
#define CLIENTE_SOCK_H

#include "app.h"

void sock_inicia(App *a);
void sock_finaliza(App *a);
void sock_conecta(App *a);
void sock_envia_comando(App *a, const char *cmd);

#endif
