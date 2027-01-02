CC := gcc
CFLAGS := -std=c11 -Wall -Wextra -Wpedantic -D_XOPEN_SOURCE=700 -pthread -Iinclude
LDFLAGS := -pthread -lm

KAT_SRC := src
KAT_WSPOLNE := $(KAT_SRC)/wspolne
KAT_INCLUDE := include
KAT_TESTS := tests
KAT_BIN := bin
KAT_LOGI := logi

ZRODLA_WSPOLNE := $(wildcard $(KAT_WSPOLNE)/*.c)
ZRODLA := $(wildcard $(KAT_SRC)/*.c)
NAGLOWKI := $(wildcard $(KAT_INCLUDE)/*.h)
OBIEKTY_WSPOLNE := $(ZRODLA_WSPOLNE:.c=.o)
OBIEKTY := $(OBIEKTY_WSPOLNE) $(ZRODLA:.c=.o)

PROGRAMY := $(KAT_BIN)/rezerwacja $(KAT_BIN)/kasa $(KAT_BIN)/posrednik

.PHONY: all clean test-kompilacji test-ipc

all: $(KAT_BIN) $(KAT_LOGI) $(OBIEKTY) $(PROGRAMY)
	@if [ -z "$(ZRODLA_WSPOLNE)$(ZRODLA)" ]; then \
		echo "Brak plikow zrodlowych w $(KAT_SRC)/ - szkielet projektu gotowy."; \
	fi

test-kompilacji: $(OBIEKTY_WSPOLNE)

$(KAT_BIN)/rezerwacja: $(KAT_SRC)/rezerwacja.o $(OBIEKTY_WSPOLNE) | $(KAT_BIN)
	$(CC) $(CFLAGS) $< $(OBIEKTY_WSPOLNE) -o $@ $(LDFLAGS)

$(KAT_BIN)/kasa: $(KAT_SRC)/kasa.o $(OBIEKTY_WSPOLNE) | $(KAT_BIN)
	$(CC) $(CFLAGS) $< $(OBIEKTY_WSPOLNE) -o $@ $(LDFLAGS)

$(KAT_BIN)/posrednik: $(KAT_SRC)/posrednik.o $(OBIEKTY_WSPOLNE) | $(KAT_BIN)
	$(CC) $(CFLAGS) $< $(OBIEKTY_WSPOLNE) -o $@ $(LDFLAGS)

$(KAT_BIN)/test_ipc: $(KAT_TESTS)/test_ipc.c $(OBIEKTY_WSPOLNE) $(NAGLOWKI) | $(KAT_BIN)
	$(CC) $(CFLAGS) $< $(OBIEKTY_WSPOLNE) -o $@ $(LDFLAGS)

test-ipc: $(KAT_BIN)/test_ipc $(KAT_LOGI)
	./$(KAT_BIN)/test_ipc
	ipcs -m -s -q

$(KAT_BIN) $(KAT_LOGI):
	mkdir -p $@

$(KAT_WSPOLNE)/%.o: $(KAT_WSPOLNE)/%.c $(NAGLOWKI)
	$(CC) $(CFLAGS) -c $< -o $@

$(KAT_SRC)/%.o: $(KAT_SRC)/%.c $(NAGLOWKI)
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBIEKTY) $(KAT_WSPOLNE)/*.o $(KAT_SRC)/*.o
	find $(KAT_BIN) -mindepth 1 -maxdepth 1 ! -name '.gitkeep' -exec rm -rf {} +
