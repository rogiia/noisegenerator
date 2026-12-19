# noisegenerator

A small C program that generates white, pink, or brown noise.

It can either:

- **Play the noise directly** to your speakers indefinitely (default), or
- **Write a WAV file** (`audio.wav`) of a given duration when `-s` is provided.

## Requirements

- A C compiler
- [miniaudio](https://github.com/mackron/miniaudio): already included in this repository as `miniaudio.h` and `miniaudio.c`

## Building

```sh
make
```

This produces the `noisegenerator` binary in the project directory.

To build manually without `make`:

```sh
cc -Wall -Wextra -O2 -c -o main.o main.c
cc -Wall -Wextra -O2 -c -o miniaudio.o miniaudio.c
cc -Wall -Wextra -O2 -o noisegenerator main.o miniaudio.o
```

To remove build artifacts and generated WAV files:

```sh
make clean
```

## Usage

```
noisegenerator [-s <SECONDS>] [-t <white|pink|brown>]
```

### Options

| Option | Description |
| --- | --- |
| `-s <SECONDS>` / `-s=<SECONDS>` | Duration in seconds. When set, writes `audio.wav` instead of playing audio. Must be a positive integer. |
| `-t <TYPE>` / `-t=<TYPE>` | Noise type: `white` (default), `pink`, or `brown`. |

Options can be given in any order.

### Playback (no `-s`)

When `-s` is omitted, the generated noise is played continuously through the
default output device. Press `Ctrl+C` to stop.

```sh
# Play white noise (default)
./noisegenerator

# Play pink noise
./noisegenerator -t pink

# Play brown noise
./noisegenerator -t brown
```

### Writing a WAV file (`-s`)

When `-s` is provided, the program writes `audio.wav` (16-bit PCM, mono,
44100 Hz) to the current directory and exits.

```sh
# 5 seconds of white noise
./noisegenerator -s 5

# 10 seconds of pink noise
./noisegenerator -s 10 -t pink

# 3 seconds of brown noise (equals syntax also works)
./noisegenerator -s=3 -t=brown
```

## Noise types

- **White**: flat power spectrum; equal energy at all frequencies.
- **Pink**: power proportional to `1/f`; more energy at lower frequencies,
  sounds less harsh than white.
- **Brown**: power proportional to `1/f²`; deeper, rumble-like sound.

The generator applies a time-domain filter (Paul Kellet's economy filter for
pink, a leaky integrator for brown) and normalizes output levels so all three
noise types sound roughly equally loud.
