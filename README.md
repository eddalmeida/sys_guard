# sys_guard

Monitor de sistema para Linux composto por um daemon em C (`sys_guardd`) que coleta métricas do kernel via `/proc` e as expõe através de um Unix Domain Socket para uma aplicação gráfica cliente (`sys_guard-gui`).

## Estrutura
- `daemon/` — Serviço de monitoramento e motor de alertas em C.
- `gui/` — Aplicação gráfica cliente.
- `systemd/` — Arquivo de unidade para gerenciamento como serviço do sistema.

## Licença
Este projeto está licenciado sob a **GNU General Public License v3.0** — veja o arquivo [LICENSE](LICENSE) para mais detalhes.
