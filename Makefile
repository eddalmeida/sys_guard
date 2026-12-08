# Makefile do projeto -- daemon (so libc + pthreads) e interface GTK4
#
#   make                 compila os dois programas
#   make install         instala em ~/.local e a unit em ~/.config/systemd/user
#   make uninstall       desfaz o install
#   make clean           apaga o que foi compilado

CC      ?= gcc
CFLAGS  ?= -Wall -Wextra -O2 -g
PREFIX  ?= $(HOME)/.local
BINDIR  := $(PREFIX)/bin
UNITDIR ?= $(HOME)/.config/systemd/user

# TODO: troque "projeto" pelo nome do seu sistema (e renomeie a unit)
DAEMON      := daemon/projetod
DAEMON_SRCS := daemon/main.c daemon/coleta.c daemon/protocolo_cmd.c
DAEMON_HDRS := daemon/coleta.h daemon/protocolo_cmd.h comum/protocolo.h

GUI     := gui/projeto-gui
UNIT    := systemd/projetod.service

GTK_CFLAGS := $(shell pkg-config --cflags gtk4)
GTK_LIBS   := $(shell pkg-config --libs gtk4)

all: $(DAEMON) $(GUI)

$(DAEMON): $(DAEMON_SRCS) $(DAEMON_HDRS)
	$(CC) $(CFLAGS) -o $@ $(DAEMON_SRCS) -pthread

GUI      := gui/projeto-gui
GUI_SRCS := gui/main.c gui/cliente_sock.c gui/grafico.c
GUI_HDRS := gui/app.h gui/cliente_sock.h gui/grafico.h comum/protocolo.h

$(GUI): $(GUI_SRCS) $(GUI_HDRS)
	$(CC) $(CFLAGS) $(GTK_CFLAGS) -o $@ $(GUI_SRCS) $(GTK_LIBS)

install: all
	install -D -m 755 $(DAEMON) $(BINDIR)/projetod
	install -D -m 755 $(GUI) $(BINDIR)/projeto-gui
	mkdir -p $(UNITDIR)
	sed 's|@BINDIR@|$(BINDIR)|' $(UNIT).in > $(UNITDIR)/projetod.service
	@echo "Agora, num terminal FORA do toolbox:"
	@echo "  systemctl --user daemon-reload && systemctl --user start projetod"

uninstall:
	rm -f $(BINDIR)/projetod $(BINDIR)/projeto-gui $(UNITDIR)/projetod.service

clean:
	rm -f $(DAEMON) $(GUI)

.PHONY: all install uninstall clean
