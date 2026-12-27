CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -O2 $(shell sdl2-config --cflags)
LDLIBS += $(shell sdl2-config --libs)

PROGRAM := build/blood
SOURCES := $(wildcard src/*.c)
HEADERS := $(wildcard src/*.h)

.PHONY: all blood test
all blood: $(PROGRAM)

$(PROGRAM): $(SOURCES) $(HEADERS) Makefile | build
	$(CC) $(CFLAGS) $(SOURCES) -o $@ $(LDLIBS)

build:
	mkdir -p $@

clean:
	rm -rf build

test: $(PROGRAM)
	./$(PROGRAM) --test
	SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy ./$(PROGRAM) --smoke
	SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy ./$(PROGRAM) --skip-intro --smoke --skip-flight --god-mode data
