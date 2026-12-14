# SysGuard

SPDX-License-Identifier: GPL-3.0-or-later

Monitor de sistema com um daemon em C que coleta dados da maquina e uma
interface grafica GTK4 que se comunica com ele por um socket Unix. O daemon e
independente da interface: varias instancias da GUI ou outros clientes podem
conectar-se ao mesmo tempo.

## Funcionalidades

- Exibe uso de CPU e memoria, carga do sistema, temperatura, bateria e numero
  de processos.
- Mantem historico de CPU e carga e mostra os processos com maior uso de CPU.
- Permite configurar limites de alerta para CPU e temperatura.
- Permite solicitar o encerramento de um processo enviando `SIGTERM`.
- Atende ate 64 conexoes simultaneas.

## Estrutura do projeto

| Caminho | Conteudo |
|---|---|
| `daemon/` | Daemon, coleta de dados e tratamento dos comandos. |
| `gui/` | Interface GTK4 e cliente do socket Unix. |
| `comum/protocolo.h` | Definicoes compartilhadas pelo daemon e clientes C. |
| `systemd/projetod.service.in` | Modelo da unit de usuario do systemd. |
| `PROTOCOLO.md` | Transporte, comandos e respostas para clientes. |

## Requisitos

- Linux.
- GCC ou outro compilador C compativel e GNU Make.
- GTK4 e `pkg-config` para compilar a interface.

No Fedora Silverblue, instale as dependencias dentro de um toolbox:

```bash
toolbox enter
sudo dnf install -y gcc make pkgconf-pkg-config gtk4-devel
```

No Ubuntu:

```bash
sudo apt update
sudo apt install build-essential pkg-config libgtk-4-dev
```

O daemon usa a libc e pthreads. A interface depende de GTK4.

## Compilar

Execute os comandos na raiz do repositorio, onde esta o `Makefile`:

```bash
make
```

Isso compila os dois programas:

- `daemon/projetod` — daemon.
- `gui/projeto-gui` — interface grafica.

Para compilar somente um:

```bash
make daemon/projetod
make gui/projeto-gui
```

Para apagar os binarios gerados:

```bash
make clean
```

## Executar localmente

Abra um terminal e inicie o daemon:

```bash
./daemon/projetod
```

Em outro terminal, inicie a interface:

```bash
./gui/projeto-gui
```

O socket fica em `$XDG_RUNTIME_DIR/projeto.sock`, se `XDG_RUNTIME_DIR` estiver
definido; caso contrario, fica em `/tmp/projeto.sock`. A interface tenta
conectar-se ao daemon quando inicia. Para usar multiplas interfaces, execute
outra instancia da GUI ou conecte outro cliente ao mesmo socket. Nao inicie
varios daemons.

Os limites definidos por `LIMITE` sao globais ao daemon. Os alertas visuais da
interface sao exibidos quando CPU ou temperatura ultrapassam os limites
configurados.

## Executar como servico de usuario

Opcionalmente, instale os binarios em `~/.local/bin` e a unit do daemon em
`~/.config/systemd/user`:

```bash
make install
```

No Fedora Silverblue, os comandos do systemd devem ser executados em um
terminal fora do toolbox:

```bash
systemctl --user daemon-reload
systemctl --user start projetod
systemctl --user status projetod
journalctl --user -u projetod
```

Para iniciar o daemon automaticamente na sessao:

```bash
systemctl --user enable projetod
```

Para desinstalar os arquivos copiados pelo alvo `install`:

```bash
make uninstall
```

## Protocolo e outros clientes

Clientes podem ser escritos em outras linguagens: conecte-se ao socket Unix e
troque mensagens de texto terminadas em `\n`. Cada conexao tem sua propria
sequencia de comandos e respostas. Respostas de historico e processos podem
ter varias linhas; o cliente deve consumir a quantidade indicada pelo daemon.

Veja [PROTOCOLO.md](PROTOCOLO.md) para a especificacao completa. Para um teste
rapido com `nc`:

```bash
printf 'PING\nSTATUS\n' | nc -U "${XDG_RUNTIME_DIR:-/tmp}/projeto.sock"
```

## Licenca e creditos

Este projeto e disponibilizado sob os termos da GNU General Public License,
versao 3 ou, a sua escolha, qualquer versao posterior. Consulte o arquivo
[LICENSE](LICENSE) para o texto completo.
