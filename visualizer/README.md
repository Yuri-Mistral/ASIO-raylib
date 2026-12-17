# Visualiseur spectral temps réel avec raylib (C)

Visualiseur de spectre audio **en temps réel** dans une fenêtre raylib, en C pur.
Même idée que le pipeline d'ASIO (fenêtrage → FFT → bandes logarithmiques → formes),
mais rendu en direct à l'écran au lieu d'encoder une vidéo MP4.

## Principe

1. Le fichier audio est décodé en mémoire par un **parseur WAV minimal** écrit dans `visualizer.c` (WAV PCM 8/16 bits direct). Les autres formats (MP3, FLAC…) passent par un **fallback FFmpeg** (même dépendance qu'ASIO) qui convertit en WAV temporaire — aucune bibliothèque externe embarquée, aucun fichier binaire ajouté au dépôt.
2. raylib joue le même fichier (`LoadMusicStream` + `UpdateMusicStream` à chaque frame).
3. À chaque frame, une fenêtre de 2048 échantillons centrée sur `GetMusicTimePlayed()` est analysée : fenêtrage de Hann → **FFT radix-2 maison** → 96 barres en échelle logarithmique (30 Hz – 16 kHz), normalisées en dB.
4. Lissage attaque rapide / relâchement lent, puis dessin des barres avec `DrawRectangle` (halo factice en alpha derrière chaque barre).

## Compilation

```bash
# Linux (raylib installée, voir learn-raylib) :
gcc visualizer.c -o visualizer -lraylib -lGL -lm -lpthread -ldl -lrt -lX11

# Windows (MSYS2, build raylib from source pour un .exe autonome) :
gcc visualizer.c -o visualizer.exe -I<raylib>/src <raylib>/src/libraylib.a -lopengl32 -lgdi32 -lwinmm -mwindows
```

## Utilisation

```bash
./visualizer musique.wav      # WAV PCM direct ; MP3/FLAC OK si ffmpeg est dans le PATH
```

ESC pour quitter.

## Auto-test du DSP (sans raylib)

```bash
gcc -DVIS_TEST visualizer.c -lm -o vistest && ./vistest
```

Génère un WAV sinus 440 Hz en mémoire, le re-parse, lance la FFT et vérifie que le pic spectral tombe bien vers 440 Hz.

## Note pour une future optimisation CUDA

Tout le DSP tient dans des tableaux de `float` en C pur (`wav_parse`, `fft`,
`compute_bars`). Pour passer sur GPU, remplacez uniquement `fft()` par **cuFFT** —
le reste (fenêtrage, mapping logarithmique, lissage) se porte directement en kernel.
