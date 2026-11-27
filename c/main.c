#include <stdio.h>
#include <stdlib.h>
#include <endian.h>
#include <stdint.h>

typedef uint32_t DWORD; // 32-bit unsigned integer
typedef unsigned char BYTE;

typedef DWORD FOURCC; // Four-character code

typedef FOURCC CKID; // Four-character-code chunk identifier
typedef DWORD CKSIZE; // 32-bit unsigned size value

typedef struct { // Chunk structure
	CKID ckID; // Chunk type identifier
	CKSIZE ckSize; // Chunk size field (size of ckData)
	BYTE* ckData; // Chunk data
} CK;

// Converts a string of at most 4 characters into a FOURCC.
// Strings shorter than 4 characters are right-padded with spaces.
// Bytes are packed little-endian: the first character goes in the
// least significant byte, so writing the value with fwrite() (or with
// htole32() on a little-endian machine) stores the characters in file order.
FOURCC string_to_fourcc(const char *str) {
	unsigned char chars[4] = { ' ', ' ', ' ', ' ' };
	size_t i = 0;
	while (i < 4 && str[i] != '\0') {
		chars[i] = (unsigned char)str[i];
		i++;
	}
	return (FOURCC)chars[0]
	     | ((FOURCC)chars[1] << 8)
	     | ((FOURCC)chars[2] << 16)
	     | ((FOURCC)chars[3] << 24);
}

CK build_riff_chunk(CKID ckID, BYTE* data, CKSIZE size) {
	CK chunk = {
		ckID,
		size,
		data
	};
	return chunk;
}

typedef struct {
	uint16_t wFormatTag; // Format category
	uint16_t wChannels; // Number of channels
	uint32_t dwSamplesPerSec; // Sampling rate
	uint32_t dwAvgBytesPerSec; // For buffer estimation
	uint16_t wBlockAlign; // Data block siz
} WaveCommonFields;

int main(void) {
	FILE* fd;
	fd = fopen("audio.wav", "w");
	if (fd == NULL) {
		printf("Error opening file");
	}

	BYTE *data = 0;
	CK riff_chunk = build_riff_chunk(string_to_fourcc("RIFF"), data, (CKSIZE)sizeof(&data));
	//fputc(htole32(0), fd);
	fputs("WAVE", fd);
	fputs("fmt ", fd);
	WaveCommonFields common_fields;
	common_fields.wFormatTag = 0;
	fclose(fd);
	return 0;
}
