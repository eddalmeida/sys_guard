# Protocolo do Monitor do Sistema

Especificacao da comunicacao sob demanda entre `sysmon-ui` e `sysmon-daemon`.
O cliente envia um comando; o daemon responde somente a esse comando. O
cabecalho compartilhado esta em [`comum/protocolo.h`](comum/protocolo.h).

## Transporte e caminho do socket

- Transporte: Unix Domain Socket, `AF_UNIX` com `SOCK_STREAM`.
- O caminho e `$XDG_RUNTIME_DIR/projeto.sock` quando `XDG_RUNTIME_DIR` esta
  definido e nao vazio; caso contrario, e `/tmp/projeto.sock`.
- O caminho efetivo deve caber em `sun_path` de `struct sockaddr_un`.
- `PROTO_SOCKET_PATH` representa o caminho de fallback. O helper
  `proto_socket_path()` monta o caminho efetivo e retorna `0` em sucesso ou
  `-1` se os argumentos forem invalidos ou o buffer for pequeno.

## Enquadramento e codificacao

- Cada mensagem e texto UTF-8/ASCII, composta por exatamente uma linha e
  terminada por `\n` (byte `0x0A`).
- O socket e um fluxo: uma leitura pode conter parte de uma linha, uma linha ou
  varias linhas. Os participantes devem acumular bytes ate `\n` e processar
  cada linha separadamente.
- O limite e `PROTO_MAX_LINE` bytes por linha, incluindo o `\n`. Linhas maiores
  devem ser rejeitadas; o daemon responde com erro quando puder faze-lo sem
  exceder o limite e encerra a conexao se necessario.
- Os campos dos comandos e das respostas sao separados por espacos ASCII.
  Numeros usam ponto como separador decimal e nao incluem separador de milhar.
- O cliente envia um comando por linha. As respostas sao correlacionadas pela
  ordem dos comandos na mesma conexao; nao ha identificador de requisicao.
- Cada conexao tem seu proprio fluxo de comandos e respostas. O daemon atende
  ate 64 conexoes simultaneas; conexoes adicionais recebem
  `ERRO servidor ocupado\n`. Ao desconectar, o cliente libera sua vaga para
  que outra interface possa se conectar.
- Interfaces podem ser executadas em processos independentes e conectar-se ao
  mesmo socket. Leituras compartilham a telemetria do daemon; comandos
  `LIMITE` alteram os limites globais do daemon.

## Respostas do daemon

Toda resposta comeca com `OK` ou `ERRO` e termina com `\n`.

- Sucesso de linha unica: `OK chave=valor chave=valor...\n`.
- Confirmacao sem campos: `OK\n`.
- Erro: `ERRO <mensagem_descritiva>\n`. A mensagem e texto simples, sem quebra
  de linha.
- Sucesso com dados em varias linhas: `OK <N>\n`, seguido exatamente por `N`
  linhas de dados, cada uma terminada por `\n`. `N` informa a quantidade
  efetivamente enviada, que pode ser menor que a quantidade maxima solicitada.
  Nenhuma linha adicional de sucesso ou terminador e enviada depois dos dados.

## Comandos

### `STATUS`

Consulta a telemetria atual:

```text
STATUS\n
OK cpu=<f> mem_used_mb=<lu> mem_tot_mb=<lu> carga=<f> temp=<f> bat=<d> processos=<d>\n
```

`cpu` e `temp` sao valores reais; `mem_used_mb` e `mem_tot_mb` sao inteiros
unsigned long em MiB; `carga` e o load average de 1 minuto; `bat` e o
percentual inteiro da bateria; `processos` e a quantidade inteira de
processos. Os dados devem ser coletados de `/proc` (CPU, memoria, carga e
processos) e `/sys` (temperatura e bateria). Se temperatura ou bateria nao
estiverem disponiveis no sistema, o daemon informa `-1` para o campo
correspondente. Exemplo:

```text
OK cpu=12.5 mem_used_mb=2048 mem_tot_mb=8192 carga=0.42 temp=48.0 bat=76 processos=143
```

### `HISTORICO <N>`

Solicita ate `N` das leituras mais recentes do buffer circular do daemon:

```text
HISTORICO 2\n
OK 2\n
cpu=10.0 carga=0.31\n
cpu=12.5 carga=0.42\n
```

Cada linha de dados tem o formato `cpu=<f> carga=<f>`. Se houver menos de `N`
leituras armazenadas, o daemon informa a quantidade disponivel no `OK <N>` e
envia exatamente essa quantidade de linhas. `N` deve estar entre 1 e
`PROTO_MAX_HISTORY`; caso contrario, a resposta e `ERRO valor invalido\n`.
Uma consulta valida sem leituras pode retornar `OK 0\n`.

### `PROCESSOS <N>`

Solicita ate `N` processos, em ordem decrescente de uso de CPU:

```text
PROCESSOS 2\n
OK 2\n
1234 navegador 8.5 512\n
5678 terminal 1.2 64\n
```

Cada linha tem o formato `<pid> <nome> <cpu%> <mem_mb>`, com PID inteiro
positivo, nome sem espacos, uso de CPU percentual e memoria em MiB. O numero no
cabecalho `OK <N>` e a quantidade efetivamente enviada, podendo ser inferior
ao maximo solicitado se houver menos processos. O argumento deve estar entre
1 e `PROTO_MAX_PROCESSES`; caso contrario, a resposta e
`ERRO valor invalido\n`.

### `LIMITE <recurso> <valor>`

Configura o limite de alerta em memoria no daemon. Recursos aceitos: `cpu`
(percentual de 0 a 100) e `temp` (temperatura Celsius nao negativa):

```text
LIMITE cpu 85.0\n
OK\n
```

Recurso desconhecido, valor fora do intervalo, valor nao numerico ou argumento
ausente resulta em `ERRO valor invalido\n`.

### `ENCERRAR <pid>`

Solicita o envio de `SIGTERM` ao PID indicado:

```text
ENCERRAR 1234\n
OK\n
```

O PID deve ser inteiro positivo. Em caso de PID invalido, processo inexistente
ou falta de permissao, o daemon responde `ERRO <motivo>\n`, por exemplo
`ERRO processo inexistente\n`. Um `OK\n` indica que o sinal foi enviado, nao
que o processo ja terminou.

## Estruturas compartilhadas

`struct proto_telemetry` representa os campos da resposta `STATUS`;
`struct proto_process` representa uma linha de `PROCESSOS`; e
`struct proto_history_item` representa uma amostra do historico. As estruturas
transportam valores tipados dentro dos executaveis: nao sao enviadas
diretamente pelo socket. No fio, vale exclusivamente o formato textual
especificado acima.

## Teste manual com `nc -U`

Com o daemon em execucao, conecte-se ao caminho configurado:

```sh
SOCKET="${XDG_RUNTIME_DIR:-/tmp}/projeto.sock"
nc -U "$SOCKET"
```

Digite cada comando seguido de Enter. Exemplo de sessao (valores dependem da
maquina; cada resposta de lista inclui exatamente o numero anunciado):

```text
STATUS
OK cpu=12.5 mem_used_mb=2048 mem_tot_mb=8192 carga=0.42 temp=48.0 bat=76 processos=143
HISTORICO 2
OK 2
cpu=10.0 carga=0.31
cpu=12.5 carga=0.42
PROCESSOS 2
OK 2
1234 navegador 8.5 512
5678 terminal 1.2 64
LIMITE cpu 85.0
OK
ENCERRAR 1234
OK
```

Feche o cliente com `Ctrl+D`. Um teste de uma unica requisicao tambem pode ser
feito sem modo interativo:

```sh
printf 'STATUS\n' | nc -U "$SOCKET"
```

## Criando outra interface

Uma nova interface deve conectar-se ao caminho descrito acima e implementar
este protocolo textual, sem depender das estruturas internas em C. Pode ser
escrita em outra linguagem ou tecnologia, desde que respeite o enquadramento
por linhas, os limites e a quantidade de linhas anunciada em respostas de
listas. Cada instancia da interface deve manter sua propria conexao; executar
varias instancias nao exige iniciar mais de um daemon.
