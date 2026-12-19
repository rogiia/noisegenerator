CC ?= cc
CFLAGS ?= -Wall -Wextra -O2
WAV ?= audio.wav
PYTHON ?= python3

.PHONY: all test clean

all: noisegenerator

noisegenerator: main.o miniaudio.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

main.o: main.c miniaudio.h
	$(CC) $(CFLAGS) -c -o $@ main.c

miniaudio.o: miniaudio.c miniaudio.h
	$(CC) $(CFLAGS) -c -o $@ miniaudio.c

test: noisegenerator
	./noisegenerator
	$(PYTHON) tests/test_wav.py $(WAV)

clean:
	rm -f noisegenerator $(WAV) *.o
