# sys_guard

Monitor de sistema para Linux composto por um daemon em C (`sysguardd`) que coleta métricas do kernel via `/proc` e as expõe através de um Unix Domain Socket para uma aplicação gráfica cliente (`sysguard-gui`).

## Estrutura do Projeto

~~~text
sysguard/
├── LICENSE              # Texto oficial da GNU GPLv3
├── README.md            # Documentação, arquitetura e instruções de build
├── Makefile             # Automação da compilação (daemon e GUI)
├── .gitignore           # Ignora binários compilados, objetos (.o) e sockets
├── daemon/              # Código-fonte do serviço em C (sysguardd)
│   ├── main.c
│   ├── metrics.c
│   └── metrics.h
├── gui/                 # Código-fonte da interface gráfica (sysguard-gui)
└── systemd/             # Arquivo de unidade do serviço
    └── sysguard.service
~~~

## Licença
Este projeto está licenciado sob a **GNU General Public License v3.0** — veja o arquivo [LICENSE](LICENSE) para mais detalhes.
