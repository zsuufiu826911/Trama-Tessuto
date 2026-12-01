# Trama — interprete in C.
#
#   make            compila l'eseguibile «trama» nella cartella corrente
#   make prova      esegue i programmi di esempio di ../../示例
#   make pulisci    rimuove i file compilati
#
# Solo C99 e la libreria standard: nessun file host, nessuno script di supporto.

CC      ?= cc
CFLAGS  ?= -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS ?=
LIBS    ?= -lm

SRC = src/tm_util.c \
      src/tm_errore.c \
      src/tm_lessico.c \
      src/tm_parser.c \
      src/tm_decimale.c \
      src/tm_valori.c \
      src/tm_motore.c \
      src/tm_metodi.c \
      src/tm_preludio.c \
      src/tm_biblioteche.c \
      src/tm_console.c \
      src/tm_main.c

OBJ = $(SRC:.c=.o)

trama: $(OBJ)
	$(CC) $(CFLAGS) -o $@ $(OBJ) $(LDFLAGS) $(LIBS)

%.o: %.c
	$(CC) $(CFLAGS) -Isrc -c $< -o $@

prova: trama
	@for f in ../../示例/*.trama; do \
	  echo "== $$f"; \
	  ./trama esegui "$$f" || exit 1; \
	done

pulisci:
	rm -f $(OBJ) trama

.PHONY: prova pulisci
