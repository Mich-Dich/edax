#!/usr/bin/env bash
# Makes the files of the benchmarks that read data. The sound files of the audio benchmarks: 60 seconds of stereo music-like sound (chords of
# sines with vibrato and a little noise) at 44.1 kHz, as FLAC, MP3 (LAME, with its gapless frame)
# and Ogg Vorbis; a 1920x1080 RGB picture with some noise as PNG and as JPEG (4:2:0, quality about
# 90); 24 MB of word-like text compressed with zlib. Needs ffmpeg, flac, lame, oggenc and python3
# (apt: ffmpeg flac lame vorbis-tools python3).
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
ffmpeg -loglevel error -y -f lavfi -i "aevalsrc='0.25*sin(2*PI*220*t+3*sin(2*PI*5*t))+0.2*sin(2*PI*277.2*t)+0.15*sin(2*PI*329.6*t*(1+0.001*sin(t)))+0.02*(random(0)-0.5)|0.25*sin(2*PI*110*t)+0.2*sin(2*PI*440*t+2*sin(2*PI*3*t))+0.1*sin(2*PI*659.3*t)+0.02*(random(1)-0.5)':s=44100:d=60" -bitexact -map_metadata -1 -c:a pcm_s16le music.wav
flac --silent -f -5 -o music.flac music.wav
lame --quiet -V 2 music.wav music.mp3
oggenc --quiet -q 5 -o music.ogg music.wav
rm music.wav
ffmpeg -loglevel error -y -f lavfi -i testsrc2=size=1920x1080:rate=1 -vf noise=alls=12:all_seed=7 -frames:v 1 -pix_fmt rgb24 -bitexact picture.png
ffmpeg -loglevel error -y -i picture.png -q:v 3 -pix_fmt yuvj420p -bitexact picture.jpg
python3 - <<'PY'
import random, zlib
r = random.Random(7)
words = ["".join(r.choice("etaoinshrdlucmfwypvbgkjqxz") for _ in range(r.randint(2, 9))) for _ in range(4000)]
text = " ".join(r.choice(words) for _ in range(4_000_000)).encode()[:24_000_000]
open("text.z", "wb").write(zlib.compress(text, 6))
PY
ls -l music.* picture.png picture.jpg text.z
