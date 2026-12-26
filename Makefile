# İşletim Sistemleri Projesi - Üretici/Tüketici ve Kilitlenme Tespiti
CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra -Wpedantic -D_GNU_SOURCE -Isrc -pthread
LDFLAGS += -pthread

SRC := $(wildcard src/*.c src/common/*.c)
OBJ := $(SRC:src/%.c=build/%.o)
BIN := bin/uretici_tuketici

.PHONY: all run run-detay deney test tsan clean

all: $(BIN)

$(BIN): $(OBJ)
	@mkdir -p $(@D)
	$(CC) $(LDFLAGS) $^ -o $@

build/%.o: src/%.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

# Ödevdeki örnek yapılandırma (ayrıntılar logs/ornek.log içinde)
run: all
	@mkdir -p logs
	./$(BIN) -s -l logs/ornek.log config/ornek.conf

# Tüm olayları ekrana yazarak çalıştır
run-detay: all
	./$(BIN) config/ornek.conf

# Tüm deneyler (her biri 60 sn, toplam yaklaşık 9 dakika)
deney: all
	sh scripts/deneyler.sh

# Kısa doğruluk testleri
test: all
	sh scripts/test.sh ./$(BIN)

# ThreadSanitizer ile veri yarışı denetimi
tsan:
	@mkdir -p bin
	$(CC) -std=c11 -O1 -g -fsanitize=thread -D_GNU_SOURCE -Isrc -pthread $(SRC) -o bin/tsan
	sh scripts/test.sh ./bin/tsan

clean:
	rm -rf build bin logs

-include $(OBJ:.o=.d)
