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

test: $(PROGRAM) route-test
	./$(PROGRAM) --test
	SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy ./$(PROGRAM) --smoke
	SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy ./$(PROGRAM) --skip-intro --smoke --skip-flight --god-mode data

build/route_test: tools/route_test.c $(SOURCES) $(HEADERS) Makefile | build
	$(CC) $(CFLAGS) tools/route_test.c $(filter-out src/main.c src/flight.c src/contact.c,$(SOURCES)) -o $@ $(LDLIBS)

.PHONY: route-test
route-test: build/route_test
	./build/route_test data tools/route_inputs.txt
	./build/route_test data --skip-flight
	./build/route_test data tools/dialogue_inputs.txt --dialogue
	./build/route_test data tools/bank_inputs.txt --banks

.PHONY: atari-banks
atari-banks: route-test
	python3 -u tools/atari_banks.py
	./build/route_test data build/atari-banks/banks.txt --banks

.PHONY: atari-route
atari-route: route-test
	python3 -u tools/atari_route.py
	python3 tools/dialogue_trace.py build/atari-route/log > build/atari-route/dialogue.txt
	./build/route_test data build/atari-route/dialogue.txt --dialogue
