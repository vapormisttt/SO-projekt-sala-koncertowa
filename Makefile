CC := gcc
CFLAGS := -std=c11 -Wall -Wextra -Wpedantic -D_XOPEN_SOURCE=700 -pthread -Iinclude
LDFLAGS := -pthread

KAT_SRC := src
KAT_INCLUDE := include
KAT_BIN := bin
KAT_LOGI := logi

ZRODLA := $(wildcard $(KAT_SRC)/*.c)
NAGLOWKI := $(wildcard $(KAT_INCLUDE)/*.h)
OBIEKTY := $(ZRODLA:.c=.o)

PROGRAMY :=

.PHONY: all clean test-kompilacji

all: $(KAT_BIN) $(KAT_LOGI) $(OBIEKTY) $(PROGRAMY)
	@if [ -z "$(ZRODLA)" ]; then \
		echo "Brak plikow zrodlowych w $(KAT_SRC)/ - szkielet projektu gotowy."; \
	fi

test-kompilacji: $(OBIEKTY)

$(KAT_BIN) $(KAT_LOGI):
	mkdir -p $@

$(KAT_SRC)/%.o: $(KAT_SRC)/%.c $(NAGLOWKI)
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBIEKTY) $(KAT_SRC)/*.o
	find $(KAT_BIN) -mindepth 1 -maxdepth 1 ! -name '.gitkeep' -exec rm -rf {} +
