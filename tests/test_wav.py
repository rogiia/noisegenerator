#!/usr/bin/env python3
"""Validate the generated WAV file using Python's standard library."""

import struct
import sys
import wave

EXPECTED = {
    "channels": 1,
    "sampwidth": 1,
    "framerate": 11025,
    "comptype": "NONE",
    "nframes": 500000,
}


def main(path: str) -> int:
    # 1. Parse with the standard-library wave reader.
    with wave.open(path, "rb") as wav:
        params = {
            "channels": wav.getnchannels(),
            "sampwidth": wav.getsampwidth(),
            "framerate": wav.getframerate(),
            "comptype": wav.getcomptype(),
            "nframes": wav.getnframes(),
        }
        frames = wav.readframes(wav.getnframes())

    assert params == EXPECTED, f"unexpected wave params: {params} != {EXPECTED}"
    assert len(frames) == EXPECTED["nframes"] * EXPECTED["sampwidth"] * EXPECTED["channels"], (
        f"unexpected frame byte length: {len(frames)}"
    )

    # 2. Independently verify the raw RIFF structure and sizes.
    with open(path, "rb") as f:
        raw = f.read()

    assert raw[:4] == b"RIFF", f"bad RIFF id: {raw[:4]!r}"
    riff_size = struct.unpack_from("<I", raw, 4)[0]
    assert raw[8:12] == b"WAVE", f"bad WAVE id: {raw[8:12]!r}"
    assert riff_size == len(raw) - 8, f"RIFF size {riff_size} != file size - 8 ({len(raw) - 8})"

    pos = 12
    chunks = {}
    while pos + 8 <= len(raw):
        ck_id = raw[pos : pos + 4]
        ck_size = struct.unpack_from("<I", raw, pos + 4)[0]
        chunks[ck_id] = ck_size
        pos += 8 + ck_size + (ck_size & 1)

    assert chunks.get(b"fmt ") == 16, f"bad fmt chunk size: {chunks.get(b'fmt ')}"
    assert chunks.get(b"data") == 500000, f"bad data chunk size: {chunks.get(b'data')}"
    assert pos == len(raw), f"trailing bytes or truncated chunk at offset {pos}"

    # 3. Verify the fmt chunk contents: PCM, mono, 11025 Hz, 8-bit.
    fmt = struct.unpack_from("<HHIIHH", raw, 20)
    assert fmt == (1, 1, 11025, 11025, 1, 8), f"unexpected fmt fields: {fmt}"

    print(f"OK: {path} is a valid WAV ({len(raw)} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else "audio.wav"))
