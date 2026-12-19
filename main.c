#include "miniaudio.h"
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef uint16_t WORD;
typedef uint32_t DWORD;
typedef unsigned char BYTE;

typedef DWORD FOURCC;

typedef FOURCC CKID;
typedef DWORD CKSIZE;

#define FILENAME "audio.wav"

typedef struct {
	CKID ckID; // Chunk type identifier
	CKSIZE ckSize; // Chunk size field (size of ckData)
	BYTE* ckData; // Chunk data
} CK;

typedef WORD WAVEFORMAT;
typedef struct {
	WAVEFORMAT wFormatTag; // Format category
	WORD wChannels; // Number of channels
	DWORD dwSamplesPerSec; // Sampling rate
	DWORD dwAvgBytesPerSec; // For buffer estimation
	WORD wBlockAlign; // Data block size
} WaveCommonFields;

static const WAVEFORMAT WAVE_FORMAT_PCM = 0x0001;

typedef struct {
	WORD wBitsPerSample; // Sample size
} PCMFormatSpecificFields;
typedef union {
	PCMFormatSpecificFields pcm;
} FormatSpecificFields;
typedef struct {
	WaveCommonFields commonFields;
	FormatSpecificFields formatSpecificFields;
} WaveFormatConfig;

typedef enum { NOISE_WHITE, NOISE_PINK, NOISE_BROWN } NoiseType;

typedef struct {
	NoiseType type;
	double pink[7];
	double brown;
} NoiseFilterState;

typedef struct {
	NoiseFilterState* filterStates;
	int channels;
	double scale;
} PlaybackState;

// A FOURCC is represented as a sequence of one to four ASCII alphanumeric characters, padded
// on the right with blank characters (ASCII character value 32) as required, with no embedded
// blanks
// Reference: https://www.aelius.com/njh/wavemetatools/doc/riffmci.pdf
FOURCC string_to_fourcc(const char* str) {
	unsigned char chars[4] = { ' ', ' ', ' ', ' ' };
	size_t i = 0;
	while (i < 4 && str[i] != '\0') {
		chars[i] = (unsigned char)str[i];
		i++;
	}
	return (FOURCC)chars[0] | ((FOURCC)chars[1] << 8) | ((FOURCC)chars[2] << 16)
		| ((FOURCC)chars[3] << 24);
}

static void put_word_le(BYTE* p, WORD v) {
	p[0] = (BYTE)(v & 0xFF);
	p[1] = (BYTE)((v >> 8) & 0xFF);
}

static void put_dword_le(BYTE* p, DWORD v) {
	p[0] = (BYTE)(v & 0xFF);
	p[1] = (BYTE)((v >> 8) & 0xFF);
	p[2] = (BYTE)((v >> 16) & 0xFF);
	p[3] = (BYTE)((v >> 24) & 0xFF);
}

DWORD write_wave_fmt_chunk(WaveFormatConfig config, BYTE* dst) {
	DWORD p = 0;
	const DWORD fmtSize = 16;

	put_dword_le(dst + p, string_to_fourcc("fmt"));
	p += 4;

	put_dword_le(dst + p, fmtSize);
	p += 4;

	put_word_le(dst + p, config.commonFields.wFormatTag);
	p += 2;
	put_word_le(dst + p, config.commonFields.wChannels);
	p += 2;
	put_dword_le(dst + p, config.commonFields.dwSamplesPerSec);
	p += 4;
	put_dword_le(dst + p, config.commonFields.dwAvgBytesPerSec);
	p += 4;
	put_word_le(dst + p, config.commonFields.wBlockAlign);
	p += 2;
	put_word_le(dst + p, config.formatSpecificFields.pcm.wBitsPerSample);
	p += 2;

	return p;
}

DWORD write_wave_data_chunk(const BYTE* data, BYTE* dst, DWORD dataSize) {
	DWORD p = 0;

	put_dword_le(dst + p, string_to_fourcc("data"));
	p += 4;

	put_dword_le(dst + p, dataSize);
	p += 4;

	memcpy(dst + p, data, dataSize);
	p += dataSize;

	if (dataSize % 2 == 1) {
		dst[p] = 0;
		p += 1;
	}

	return p;
}

bool build_riff_wave_chunk(WaveFormatConfig config, const BYTE* data, size_t dataBytes, CK* out) {
	if (dataBytes > UINT32_MAX) {
		return false;
	}

	DWORD audioSize = (DWORD)dataBytes;
	DWORD pad = audioSize & 1;
	uint64_t total = 4ULL + (8ULL + 16ULL) + (8ULL + (uint64_t)audioSize + (uint64_t)pad);
	if (total > UINT32_MAX) {
		return false;
	}
	DWORD size = (DWORD)total;

	BYTE* chunkData = malloc((size_t)size);
	if (chunkData == NULL) {
		return false;
	}

	DWORD p = 0;
	memcpy(chunkData + p, "WAVE", 4);
	p += 4;

	p += write_wave_fmt_chunk(config, chunkData + p);

	p += write_wave_data_chunk(data, chunkData + p, audioSize);

	out->ckID = string_to_fourcc("RIFF");
	out->ckSize = size;
	out->ckData = chunkData;
	return true;
}

bool write_chunk_to_file(CK chunk, FILE* file, size_t* totalWritten) {
	BYTE headerBuffer[8];
	put_dword_le(headerBuffer, chunk.ckID);
	put_dword_le(headerBuffer + 4, chunk.ckSize);

	size_t c = 0;
	size_t h = fwrite(headerBuffer, 1, sizeof(headerBuffer), file);
	if (h != sizeof(headerBuffer)) {
		return false;
	}
	c += h;

	if (chunk.ckSize > 0) {
		size_t written = fwrite(chunk.ckData, 1, chunk.ckSize, file);
		c += written;
		if (written != chunk.ckSize) {
			return false;
		}
		if (chunk.ckSize % 2 == 1) {
			if (fputc(0, file) == EOF) {
				return false;
			}
			c += 1;
		}
	}

	*totalWritten = c;
	return true;
}

static uint32_t rng_state;

static uint32_t rng_next(void) {
	uint32_t x = rng_state;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	rng_state = x;
	return x;
}

static void rng_seed(void) {
	rng_state = (uint32_t)time(NULL) ^ (uint32_t)clock();
	if (rng_state == 0) {
		rng_state = 0x9e3779b9u;
	}
}

static void filter_init(NoiseFilterState* st, NoiseType type) {
	memset(st, 0, sizeof(*st));
	st->type = type;
}

static double filter_sample(NoiseFilterState* st, double white) {
	switch (st->type) {
	case NOISE_PINK: {
		// Reference for pink filter:
		// https://www.musicdsp.org/en/latest/_downloads/84bf8a1271c6bb0b3c88253c0546ae0f/pink.txt
		double* b = st->pink;
		b[0] = 0.99886 * b[0] + white * 0.0555179;
		b[1] = 0.99332 * b[1] + white * 0.0750759;
		b[2] = 0.96900 * b[2] + white * 0.1538520;
		b[3] = 0.86650 * b[3] + white * 0.3104856;
		b[4] = 0.55000 * b[4] + white * 0.5329522;
		b[5] = -0.7616 * b[5] - white * 0.0168980;
		double pink = b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + white * 0.5362;
		b[6] = white * 0.115926;
		return pink * 0.33;
	}
	case NOISE_BROWN:
		st->brown = (st->brown + 0.02 * white) / 1.02;
		return st->brown * 10.0;
	case NOISE_WHITE:
	default:
		return white;
	}
}

bool create_noise_w(BYTE* buffer, size_t numFrames, int channels, int bytesPerSample, int vol_perc,
	NoiseType type) {
	if (bytesPerSample != 2 || channels <= 0 || vol_perc < 0 || vol_perc > 100) {
		return false;
	}

	NoiseFilterState* states = calloc((size_t)channels, sizeof(*states));
	if (states == NULL) {
		return false;
	}
	for (int c = 0; c < channels; c++) {
		filter_init(&states[c], type);
	}

	const double scale = (vol_perc / 100.0) * 32767.0;
	size_t numSamples = numFrames * (size_t)channels;
	for (size_t i = 0; i < numSamples; i++) {
		double white = ((double)(rng_next() & 0xFFFF) / 32768.0) - 1.0;
		double shaped = filter_sample(&states[i % (size_t)channels], white);
		double scaled = shaped * scale;
		if (scaled > 32767.0) {
			scaled = 32767.0;
		} else if (scaled < -32768.0) {
			scaled = -32768.0;
		}
		int32_t val = (int32_t)(scaled >= 0.0 ? scaled + 0.5 : scaled - 0.5);
		put_word_le(buffer + i * (size_t)bytesPerSample, (WORD)(int16_t)val);
	}

	free(states);
	return true;
}

static void print_usage(void) {
	printf("Usage: noisegenerator [-s <SECONDS>] [-t <white|pink|brown>]\n");
}

static bool parse_noise_type(const char* str, NoiseType* out) {
	if (strcmp(str, "white") == 0) {
		*out = NOISE_WHITE;
	} else if (strcmp(str, "pink") == 0) {
		*out = NOISE_PINK;
	} else if (strcmp(str, "brown") == 0) {
		*out = NOISE_BROWN;
	} else {
		return false;
	}
	return true;
}

static bool parse_seconds(const char* str, long* out) {
	errno = 0;
	char* end = NULL;
	long v = strtol(str, &end, 10);
	if (errno != 0 || end == str || *end != '\0' || v <= 0) {
		return false;
	}
	*out = v;
	return true;
}

int create_wav_file(const int channels, const int bitsPerSample, const DWORD sampleRate,
	long seconds, const int vol_perc, NoiseType noise_type) {
	const int bytesPerSample = bitsPerSample / 8;
	const int blockAlign = channels * bytesPerSample;
	const uint64_t riffOverhead = 4ULL + 8ULL + 16ULL + 8ULL + 1ULL;
	const uint64_t maxDataBytes = (uint64_t)UINT32_MAX - riffOverhead;
	const uint64_t bytesPerSecond = (uint64_t)sampleRate * (uint64_t)blockAlign;
	if ((uint64_t)seconds > maxDataBytes / bytesPerSecond) {
		fprintf(stderr, "Error: requested duration is too large for a WAV file\n");
		return 1;
	}

	uint64_t frames = (uint64_t)seconds * (uint64_t)sampleRate;
	uint64_t dataBytes64 = frames * (uint64_t)blockAlign;
	if (dataBytes64 > SIZE_MAX) {
		fprintf(stderr, "Error: requested duration is too large\n");
		return 1;
	}
	size_t dataBytes = (size_t)dataBytes64;

	WaveFormatConfig config = { .commonFields = { .wFormatTag = WAVE_FORMAT_PCM,
									.wChannels = channels,
									.dwSamplesPerSec = sampleRate,
									.dwAvgBytesPerSec = sampleRate * blockAlign,
									.wBlockAlign = blockAlign },
		.formatSpecificFields = { .pcm = { .wBitsPerSample = bitsPerSample } } };

	BYTE* data = malloc(dataBytes > 0 ? dataBytes : 1);
	if (data == NULL) {
		perror("cannot allocate memory for audio data");
		return 2;
	}
	if (!create_noise_w(data, (size_t)frames, channels, bytesPerSample, vol_perc, noise_type)) {
		fprintf(stderr, "Error: could not create noise data\n");
		free(data);
		return 2;
	}

	CK riffChunk;
	if (!build_riff_wave_chunk(config, data, dataBytes, &riffChunk)) {
		perror("cannot build RIFF WAVE chunk");
		free(data);
		return 2;
	}

	FILE* fd = fopen(FILENAME, "wb");
	if (fd == NULL) {
		perror("Error opening file");
		free(riffChunk.ckData);
		free(data);
		return 3;
	}

	size_t expected = 8 + (size_t)riffChunk.ckSize + (riffChunk.ckSize % 2);
	size_t written = 0;
	bool ok = write_chunk_to_file(riffChunk, fd, &written);
	if (!ok || written != expected) {
		perror("could not write complete chunk");
		fclose(fd);
		remove(FILENAME);
		free(riffChunk.ckData);
		free(data);
		return 2;
	}

	free(riffChunk.ckData);
	free(data);
	if (fclose(fd) != 0) {
		perror("could not close file");
		remove(FILENAME);
		return 2;
	}
	return 0;
}

static volatile sig_atomic_t g_stop_requested = 0;

static void handle_signal(int sig) {
	(void)sig;
	g_stop_requested = 1;
}

static void data_callback(ma_device* device, void* out, const void* in, ma_uint32 frames) {
	(void)in;
	PlaybackState* ps = (PlaybackState*)device->pUserData;
	float* dst = (float*)out;

	for (ma_uint32 i = 0; i < frames; i++) {
		for (int c = 0; c < ps->channels; c++) {
			double white = ((double)(rng_next() & 0xFFFF) / 32768.0) - 1.0;
			double shaped = filter_sample(&ps->filterStates[c], white);
			double scaled = shaped * ps->scale;
			if (scaled > 1.0) {
				scaled = 1.0;
			} else if (scaled < -1.0) {
				scaled = -1.0;
			}
			dst[i * (ma_uint32)ps->channels + (ma_uint32)c] = (float)scaled;
		}
	}
}

int play_noise(
	const int channels, const DWORD sampleRate, const int vol_perc, NoiseType noise_type) {
	if (channels <= 0 || vol_perc < 0 || vol_perc > 100) {
		return 1;
	}

	PlaybackState state;
	state.channels = channels;
	state.scale = vol_perc / 100.0;
	state.filterStates = calloc((size_t)channels, sizeof(*state.filterStates));
	if (state.filterStates == NULL) {
		fprintf(stderr, "Error: cannot allocate memory for filter state\n");
		return 2;
	}
	for (int c = 0; c < channels; c++) {
		filter_init(&state.filterStates[c], noise_type);
	}

	ma_device_config deviceConfig = ma_device_config_init(ma_device_type_playback);
	deviceConfig.playback.format = ma_format_f32;
	deviceConfig.playback.channels = (ma_uint32)channels;
	deviceConfig.sampleRate = sampleRate;
	deviceConfig.dataCallback = data_callback;
	deviceConfig.pUserData = &state;

	ma_device device;
	ma_result result = ma_device_init(NULL, &deviceConfig, &device);
	if (result != MA_SUCCESS) {
		fprintf(stderr, "Error: failed to initialize audio device: %s\n",
			ma_result_description(result));
		free(state.filterStates);
		return 2;
	}

	result = ma_device_start(&device);
	if (result != MA_SUCCESS) {
		fprintf(stderr, "Error: failed to start audio device: %s\n", ma_result_description(result));
		ma_device_uninit(&device);
		free(state.filterStates);
		return 2;
	}

	const char* name = noise_type == NOISE_PINK ? "pink"
		: noise_type == NOISE_BROWN				? "brown"
												: "white";
	printf("Playing %s noise. Press Ctrl+C to stop.\n", name);
	fflush(stdout);

	signal(SIGINT, handle_signal);
	signal(SIGTERM, handle_signal);

	while (!g_stop_requested) {
		struct timespec ts = { 0, 100 * 1000 * 1000 };
		nanosleep(&ts, NULL);
	}

	ma_device_uninit(&device);
	free(state.filterStates);
	return 0;
}

int main(int argc, char** argv) {
	long seconds = 0;
	bool have_seconds = false;
	NoiseType noise_type = NOISE_WHITE;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
			if (!parse_seconds(argv[++i], &seconds)) {
				print_usage();
				return 1;
			}
			have_seconds = true;
		} else if (strncmp(argv[i], "-s=", 3) == 0) {
			if (!parse_seconds(argv[i] + 3, &seconds)) {
				print_usage();
				return 1;
			}
			have_seconds = true;
		} else if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
			if (!parse_noise_type(argv[++i], &noise_type)) {
				print_usage();
				return 1;
			}
		} else if (strncmp(argv[i], "-t=", 3) == 0) {
			if (!parse_noise_type(argv[i] + 3, &noise_type)) {
				print_usage();
				return 1;
			}
		} else {
			print_usage();
			return 1;
		}
	}

	const int channels = 1;
	const int bitsPerSample = 16;
	const DWORD sampleRate = 44100;
	const int volume_perc = 10;

	rng_seed();

	if (have_seconds) {
		return create_wav_file(
			channels, bitsPerSample, sampleRate, seconds, volume_perc, noise_type);
	}

	return play_noise(channels, sampleRate, volume_perc, noise_type);
}
