CC ?= cc
CFLAGS ?= -Wall -Wextra -O2
WAV ?= audio.wav
PYTHON ?= python3

.PHONY: all test clean

all: noisegenerator

noisegenerator: main.c
	$(CC) $(CFLAGS) -o $@ $<

test: noisegenerator
	./noisegenerator
	$(PYTHON) tests/test_wav.py $(WAV)

clean:
	rm -f noisegenerator $(WAV)
