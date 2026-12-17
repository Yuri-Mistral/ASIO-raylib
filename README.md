# ASIO — audio spectrum image orchestrator

Générateur en ligne de commande de visualisations audio animées au format MP4 et d'aperçus d'images fixes, écrit en C++20.

![CI](https://github.com/TytoAlbaGuttata/ASIO/actions/workflows/ci.yml/badge.svg)
![Standard C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?style=flat-square&logo=cplusplus)
![Build CMake](https://img.shields.io/badge/CMake-3.20%2B-064F8C?style=flat-square&logo=cmake)
![FFmpeg](https://img.shields.io/badge/FFmpeg-requis-007808?style=flat-square&logo=ffmpeg)
![Tests Catch2](https://img.shields.io/badge/tests-Catch2%20v3-2E8B57?style=flat-square)
![Statut](https://img.shields.io/badge/statut-v0.1.0-informational?style=flat-square)

ASIO analyse le contenu fréquentiel d'un fichier audio (MP3, WAV, FLAC) image par image et génère une vidéo H.264 synchronisée ou une image fixe dans laquelle trois bandes de fréquences (basses, médiums, aigus) pilotent des formes géométriques pleines et empilées.

---

## Visualiseur temps réel avec raylib (C)

Ce dépôt contient aussi un **visualiseur spectral temps réel en C avec raylib** dans [`visualizer/`](visualizer/) : fenêtre raylib + lecture du même fichier WAV + FFT maison (fenêtre de 2048 échantillons, échelle logarithmique, 96 barres). Voir [`visualizer/README.md`](visualizer/README.md) pour la compilation et l'utilisation.

- **Zéro donnée ajoutée** : parseur WAV minimal et FFT radix-2 écrits directement dans `visualizer.c`, aucun fichier binaire embarqué.
- **Prêt pour CUDA** : le DSP est du C pur sur des tableaux de `float` — pour une future optimisation GPU, il suffit de remplacer `fft()` par cuFFT.

---

## Sommaire

- [Aperçu visuel](#aperçu-visuel)
- [Visualiseur temps réel avec raylib (C)](#visualiseur-temps-réel-avec-raylib-c)
- [Présentation du projet](#présentation-du-projet)
- [Fonctionnalités](#fonctionnalités)
- [Spécifications techniques](#spécifications-techniques)
- [Choix techniques et dépendances](#choix-techniques-et-dépendances)
- [Architecture du dépôt](#architecture-du-dépôt)
- [Prérequis et installation](#prérequis-et-installation)
- [Utilisation](#utilisation)
- [Tests et validation](#tests-et-validation)
- [Benchmarks](#benchmarks)
- [Pistes d'évolution](#pistes-dévolution)
- [Contribution](#contribution)
- [Licence](#licence)

---

## Aperçu visuel

| Rendu circulaire (`configs/default.json`) | Impact basses (`configs/bass_boost.json`) | Ondes mates (`configs/minimal_pastel.json`) |
| :---: | :---: | :---: |
| ![Aperçu rendu circulaire par défaut](img/preview_default.png) | ![Aperçu rendu circulaire haute amplitude](img/preview_bass.png) | ![Aperçu rendu en ondes mates sans lueur](img/preview_pastel.png) |

---

## Présentation du projet

ASIO transforme une piste audio en animation vidéo ou en image fixe paramétrable depuis le terminal, sans interface graphique ni dépendance à des ressources externes. Le logiciel est conçu autour d'un pipeline linéaire découpé en modules indépendants (`core`, `audio`, `render`, `video`, `cli`) qui communiquent uniquement par des structures de données simples en mémoire.

Cette séparation garantit que chaque étape (décodage du signal, transformée de Fourier, tracé des formes, post-traitement et encodage) peut être testée isolément et étendue (ajout de nouveaux moteurs de rendu ou de nouveaux filtres) sans modifier le reste de l'application.

---

## Fonctionnalités

- **Analyse spectrale synchronisée :** découpage du signal audio centré sur chaque image vidéo, fenêtrage de Hann, extraction d'un spectre logarithmique sur 128 bandes (25 Hz à 16 kHz) et calcul d'énergie sur trois bandes configurables (`low`, `mid`, `high`).
- **Détection d'impacts :** suivi d'enveloppe asymétrique (attaque rapide, relâchement progressif) couplé à un détecteur de transitoires sur les basses fréquences pour accentuer les percussions.
- **Deux modes de rendu en aires pleines empilées :**
  - `circle` : trois couches radiales concentriques où l'expansion des basses repousse les couronnes des médiums et des aigus.
  - `line` : trois couches horizontales cumulatives empilées depuis le bas de l'image.
- **Courbes lissées :** interpolation par splines de Catmull-Rom sur des sommets spectraux répartis sur toute la largeur ou le périmètre, avec anticrénelage par fonction de distance signée (SDF).
- **Post-traitement lumineux :** effet de lueur (*glow*) par flou gaussien séparable en deux passes avec rayon et intensité réglables.
- **Export d'images fixes :** rendu d'une frame unique ciblée par index (`--frame`) ou par horodatage en secondes (`--time`) aux formats PNG, JPEG ou WebP pour tester rapidement les réglages visuels.
- **Configuration hybride :** paramétrage complet par fichier JSON avec possibilité de surcharger les options principales directement en ligne de commande.
- **Export MP4 prêt à diffuser :** encodage vidéo H.264 (`yuv420p`) et audio AAC avec réalignement temporel automatique des flux.

---

## Spécifications techniques

### Étapes du pipeline

| Étape | Entrée | Sortie | Traitement principal |
| :--- | :--- | :--- | :--- |
| 1. Décodage audio | Fichier audio (`.mp3`, `.wav`, `.flac`) | `AudioData` (`float` mono, 44,1 kHz) | Conversion PCM 32 bits via sous-processus FFmpeg |
| 2. Analyse FFT | `AudioData` + `RenderConfig` | `std::vector<SpectrumFrame>` | FFT réelle, échelle logarithmique, lissage asymétrique et détection de transitoires |
| 3. Rendu géométrique | `SpectrumFrame` + `RenderConfig` | `ImageBuffer` (RGBA 8 bits) | Évaluation des profils Catmull-Rom et remplissage SDF anticrénelé |
| 4. Post-traitement | `ImageBuffer` + `RenderConfig` | `ImageBuffer` (RGBA 8 bits) | Convolution gaussienne séparable et composition additive |
| 5. Encodage de sortie | Flux `ImageBuffer` (+ piste audio) | Fichier `.mp4` ou image (`.png`, `.jpg`, `.webp`) | Encodage `libx264` (CRF 18) / AAC 192 kbps ou export image unique via pipe FFmpeg |

### Paramètres et bornes

| Paramètre | Plage valide |
| :--- | :--- |
| Dimensions vidéo (`width`, `height`) | Entiers pairs positifs jusqu'à 16 384 px (plafond à 16 mégapixels au total) |
| Fréquence d'images (`fps`) | `1` à `1000` |
| Fréquence d'échantillonnage audio | `40` Hz à `768 000` Hz |
| Taille de fenêtre FFT (`fft_size`) | Entier pair positif jusqu'à `1 048 576` ($2^{20}$) |
| Coupures fréquentielles (`low_max_hz`, `mid_max_hz`) | `20` Hz à `20 000` Hz (inférieures à la fréquence de Nyquist) |
| Lissage (`smoothing`) | `[0.0, 0.99]` |
| Rayon de lueur (`glow.radius`) | `0` à `1024` |
| Sélection de frame (`--frame`, `--time`) | Index entier dans `[0, total_frames - 1]` ou horodatage dans `[0.0, durée_audio]` |

### Paramètres par défaut

- **Vidéo :** 1920 x 1080 pixels, 60 images par seconde, format de pixels interne RGBA contigu (4 octets par pixel).
- **Audio :** fréquence d'échantillonnage interne de 44 100 Hz, fenêtre FFT de 2048 échantillons, coupures fréquentielles à 250 Hz (basses/médiums) et 4000 Hz (médiums/aigus).
- **Sortie :** conteneur MP4 compatible avec les lecteurs standards (QuickTime, navigateurs web, VLC) ou image `output.png` en mode image unique.

---

## Choix techniques et dépendances

Toutes les bibliothèques C++ sont récupérées et configurées automatiquement par CMake via `FetchContent` lors de la première compilation.

| Outil / Bibliothèque | Version | Rôle | Justification |
| :--- | :--- | :--- | :--- |
| **C++20** | ISO/IEC 14882:2020 | Langage principal | Gestion mémoire déterministe (RAII), `std::span`, `std::filesystem` et constantes mathématiques standardisées. |
| **CMake** | 3.20+ | Système de compilation | Découpage modulaire en bibliothèques statiques, gestion automatique des dépendances et intégration native avec CTest. |
| **PocketFFT** | branche `cpp` | Transformée de Fourier | Bibliothèque C++ *header-only* légère, précise et sans fichier de configuration CMake tiers susceptible d'introduire des avertissements. |
| **nlohmann/json** | v3.11.3 | Lecture de configuration | Syntaxe claire, gestion fine des valeurs par défaut et validation explicite des types. |
| **FFmpeg / ffprobe** | 6.0+ (système) | Décodage audio, encodage MP4 et images | Prise en charge universelle des codecs audio, encodage H.264/AAC et export PNG/JPEG/WebP via flux POSIX sans liaison complexe de bibliothèques C. |
| **Catch2** | v3.7.1 | Tests unitaires et d'intégration | Découverte automatique des cas de test dans CTest et assertions expressives sur les valeurs flottantes. |

---

## Architecture du dépôt

```text
ASIO/
├── CMakeLists.txt                  # Configuration de compilation et des cibles de test
├── README.md                       # Documentation du projet
├── CHANGELOG.md
├── .github/workflows/ci.yml
├── .gitignore
├── .gitattributes
├── .clang-format
├── img/                            # Aperçus visuels intégrés à la documentation
│   ├── preview_default.png
│   ├── preview_bass.png
│   └── preview_pastel.png
├── configs/                        # Préréglages visuels JSON
│   ├── default.json                # Rendu circulaire équilibré
│   ├── wave.json                   # Rendu en ondes horizontales avec lueur
│   ├── bass_boost.json             # Rendu circulaire haute amplitude et halo large
│   ├── minimal_pastel.json         # Ondes horizontales douces sans effet de lueur
│   └── cyber_fine.json             # Format carré 1080x1080 à faible amplitude
├── include/asio/                   # En-têtes publics organisés par module
│   ├── core/
│   │   ├── types.hpp               # Structures centrales (Color, ImageBuffer, AudioData, RenderConfig)
│   │   └── config_loader.hpp       # Chargement et validation des fichiers JSON
│   ├── audio/
│   │   ├── audio_loader.hpp        # Extraction PCM via FFmpeg
│   │   └── spectrum_analyzer.hpp   # Analyse FFT et extraction des bandes d'énergie
│   ├── render/
│   │   ├── renderer.hpp            # Interface abstraite IRenderer et fabrique
│   │   ├── canvas.hpp              # Primitives de dessin SDF et remplissage d'aires
│   │   ├── circle_renderer.hpp     # Rendu radial concentrique
│   │   ├── line_renderer.hpp       # Rendu en couches horizontales
│   │   ├── post_processor.hpp      # Effet de lueur gaussien
│   │   └── image_writer.hpp        # Export d'image unique via pipe FFmpeg
│   ├── video/
│   │   └── video_writer.hpp        # Encodage vidéo par pipe vers FFmpeg
│   └── cli/
│       └── cli.hpp                 # Analyse des arguments de la ligne de commande
├── src/                            # Implémentations (.cpp) et utilitaires internes
│   ├── main.cpp                    # Orchestration du pipeline et mesure des temps d'exécution
│   ├── core/
│   │   ├── types.cpp
│   │   ├── config_loader.cpp
│   │   └── shell_escape.hpp        # Échappement sécurisé des chemins pour les sous-processus
│   ├── audio/
│   │   ├── audio_loader.cpp
│   │   ├── spectrum_analyzer.cpp
│   │   └── audio_validation.hpp    # Validation de la fréquence d'échantillonnage
│   ├── render/
│   │   ├── canvas.cpp
│   │   ├── circle_renderer.cpp
│   │   ├── line_renderer.cpp
│   │   ├── post_processor.cpp
│   │   ├── image_writer.cpp
│   │   └── render_utils.hpp        # Utilitaires partagés de rendu et validation des frames
│   ├── video/
│   │   └── video_writer.cpp
│   └── cli/
│       └── cli.cpp
├── benchmarks/                     # 
│   └── bench_pipeline.cpp
└── tests/                          # Suite de tests unitaires et d'intégration
    ├── test_helpers.hpp            # Génération synthétique de signaux et fichiers WAV
    ├── test_core.cpp
    ├── test_audio.cpp
    ├── test_render.cpp
    ├── test_video.cpp
    ├── test_cli_config.cpp
    └── test_integration.cpp
```

---

## Prérequis et installation

### Prérequis système

- **Compilateur C++20 :** AppleClang 15+, Clang 15+ ou GCC 12+.
- **CMake :** version 3.20 ou supérieure.
- **FFmpeg :** accessible dans le `PATH` système (fournit `ffmpeg` et `ffprobe`).
- **Connexion internet** lors de la première configuration CMake pour télécharger les dépendances via `FetchContent`.

Installation des outils sous macOS via Homebrew :

```bash
brew install cmake ffmpeg
```

Installation des outils sous Ubuntu / Debian :

```bash
sudo apt update && sudo apt install -y build-essential cmake ffmpeg git
```

### Compilation

Compiler impérativement en mode `Release` afin d'activer les optimisations du compilateur sur les boucles de rendu pixel par pixel :

```bash
git clone <url-du-depot>
cd ASIO
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Les binaires générés se trouvent dans `build/asio` (application) et `build/asio_tests` (suite de tests).

### Installation locale dans le PATH et réinstallation

Pour exécuter `asio` depuis n'importe quel répertoire sans préfixer le chemin vers `build/asio` :

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$HOME/.local"
cmake --build build -j
cmake --install build
```

Ajouter `~/.local/bin` à la variable `PATH` dans `~/.zshrc` (ou `~/.bashrc`) s'il n'y figure pas déjà :

```bash
echo 'export PATH="$HOME/.local/bin:$PATH"' >> ~/.zshrc
source ~/.zshrc
```

Après toute modification du code source ou ajout de préréglages dans `configs/`, recompiler et mettre à jour l'installation en une seule commande :

```bash
cmake --build build --target reinstall
```

### Packaging

Générer des archives de distribution (`.tar.gz` et `.zip`) prêtes à être jointes à une release :

```bash
cpack --config build/CPackConfig.cmake -B dist
```

---

## Utilisation

### Syntaxe de la ligne de commande

```bash
./build/asio -i <fichier_audio> [-o <sortie>] [-c <config.json>] [-s circle|line] \
  [--title <texte>] [--artist <texte>] [--logo <image>] [--font <ttf>] [--progress-bar] \
  [--frame <index> | --time <sec>] [--no-glow] [--draft]

```

| Option | Forme longue | Description | Valeur par défaut |
| --- | --- | --- | --- |
| `-i <chemin>` | `--input <chemin>` | Fichier audio en entrée (obligatoire) | — |
| `-o <chemin>` | `--output <chemin>` | Chemin du fichier généré (`.mp4`, `.png`, `.jpg`, `.webp`) | `output.mp4` (ou `output.png` en mode image) |
| `-c <chemin>` | `--config <chemin>` | Fichier de configuration JSON ou nom de préréglage | Valeurs internes |
| `-s <forme>` | `--shape <forme>` | Force la forme visuelle (`circle` ou `line`) | Selon JSON (`circle`) |
| — | `--title <texte>` | Incruste le titre du morceau | — |
| — | `--artist <texte>` | Incruste le nom de l'artiste | — |
| — | `--logo <chemin>` | Incruste un logo (`.png`, `.jpg`) | — |
| — | `--font <chemin>` | Police TrueType (`.ttf`) utilisée pour les textes | Police système |
| — | `--progress-bar` | Affiche une barre de progression de lecture | Désactivée |
| — | `--frame <index>` | Exporte uniquement la frame d'index donné (base 0) | — |
| — | `--time <secondes>` | Exporte uniquement la frame correspondant à l'instant donné | — |
| — | `--no-glow` | Désactive le post-traitement lumineux | Activé |
| — | `--draft` | Mode brouillon : divise la résolution par deux et désactive la lueur | Désactivé |
| `-h` | `--help` | Affiche l'aide du programme | — |

### Exemples d'exécution

Générer une vidéo complète avec le rendu circulaire par défaut :

```bash
./build/asio -i files/demo.mp3 -c configs/default.json -o visualisation_cercle.mp4
```

Générer une vidéo en ondes empilées sans effet de lueur :

```bash
./build/asio -i files/demo.mp3 -c configs/wave.json --no-glow -o visualisation_onde.mp4
```

Générer rapidement des aperçus PNG à un instant précis pour comparer les différents préréglages :

```bash
./build/asio -i files/demo.mp3 -c configs/default.json --time 15.5 -o img/preview_default.png
./build/asio -i files/demo.mp3 -c configs/bass_boost.json --time 15.5 -o img/preview_bass.png
./build/asio -i files/demo.mp3 -c configs/minimal_pastel.json --time 15.5 -o img/preview_pastel.png
./build/asio -i files/demo.mp3 -c configs/cyber_fine.json --frame 450 -o apercu_cyber.png
```

```bash
# Générer rapidement un brouillon vidéo en demi-résolution sans effet de lueur
./build/asio -i files/demo.mp3 -c configs/default.json --draft -o brouillon.mp4
```

À la fin du traitement, le programme affiche le détail du temps passé dans chaque module :

```text
Exported visualisation_cercle.mp4 (5160 frames, 1920x1080 @ 60 fps)
  Audio decode : 142.30 ms
  FFT analysis : 89.45 ms
  Shape render : 18420.10 ms
  Glow effect  : 42310.80 ms
  Video encode : 6120.40 ms
  Total        : 67083.05 ms (1.28x realtime)
```

### Préréglages disponibles et structure JSON

Tous les champs du fichier JSON sont optionnels : toute clé absente conserve sa valeur par défaut. Les dimensions vidéo doivent être des entiers pairs positifs (contrainte du format `yuv420p` en H.264).

Lorsqu'un nom court est passé à `-c` (par exemple `-c bass_boost` ou `-c bass_boost.json`), ASIO recherche automatiquement le fichier dans le répertoire courant, `./configs/`, `~/.config/asio/` puis le répertoire d'installation (`~/.local/share/asio/configs/`).

| Fichier | Forme | Caractéristiques principales |
| :--- | :--- | :--- |
| `configs/default.json` | `circle` | Équilibre général (1080p, 28 pics, rotation lente, dégradé radial). |
| `configs/wave.json` | `line` | Ondes horizontales empilées à amplitude élevée (`1.45`) avec dégradé vertical. |
| `configs/bass_boost.json` | `circle` | Étoile large à 14 pics, rotation marquée, dégradé radial chaud et halo large. |
| `configs/minimal_pastel.json` | `line` | Ondes douces à 18 pics, lissage élevé (`0.88`) et rendu mat sans dégradé ni lueur. |
| `configs/cyber_fine.json` | `circle` | Format carré `1080x1080`, couronne finement dentelée (48 à 96 pics) et rotation inverse. |

#### Paramètres de la section `visual` du JSON

| Clé | Type | Description | Défaut |
| :--- | :--- | :--- | :--- |
| `shape` | `string` | Forme du rendu (`"circle"` ou `"line"`). | `"circle"` |
| `background_color` | `string` | Couleur de fond hexadécimale (`#RRGGBB` ou `#RRGGBBAA`). | `"#0D0D12"` |
| `colors` | `object` | Couleurs de base des trois bandes (`low`, `mid`, `high`). | Rose, vert, bleu |
| `gradient.type` | `string` | Mode de dégradé interne (`"none"`, `"radial"` ou `"vertical"`). | `"none"` |
| `gradient.colors_end` | `object` | Couleurs d'arrivée optionnelles (`low`, `mid`, `high`). | Dérivées automatiquement |
| `spikes` | `int` ou `object` | Nombre de sommets (entier global ou `{ "low", "mid", "high" }`). | `28` / `40` / `52` |
| `rotation_speed` | `float` | Vitesse de rotation continue du cercle en rad/s. | `0.0` |
| `line_thickness` | `float` | Épaisseur du liseré de crête en pixels. | `4.0` |
| `amplitude` | `float` | Multiplicateur de hauteur des pics spectraux. | `1.0` |
| `glow` | `object` | Paramètres du halo (`enabled`, `radius`, `intensity`). | Activé (`12`, `0.8`) |

#### Paramètres de la section `overlay` du JSON

Les incrustations sont dessinées après le halo lumineux (`glow`) afin de préserver la netteté du texte, du logo et de la barre de progression.

| Clé | Type | Description | Défaut |
| :--- | :--- | :--- | :--- |
| `title` | `string` | Titre du morceau (UTF-8 supporté). | `""` |
| `artist` | `string` | Nom de l'artiste affiché sous le titre. | `""` |
| `font` | `string` | Chemin vers une police TrueType (`.ttf`). | Police système sans-serif |
| `text.position` | `string` | Ancrage du bloc texte (`top-left`, `top-center`, `top-right`, `bottom-left`, `bottom-center`, `bottom-right`). | `"bottom-left"` |
| `text.title_size` | `int` | Taille de police du titre en pixels (`6` à `512`). | `44` |
| `text.artist_size` | `int` | Taille de police de l'artiste en pixels (`6` à `512`). | `28` |
| `text.color` | `string` | Couleur hexadécimale du titre. | `"#FFFFFF"` |
| `text.artist_color` | `string` | Couleur hexadécimale de l'artiste. | `"#FFFFFFB8"` |
| `text.shadow` | `bool` | Active l'ombre portée sous le texte. | `true` |
| `text.margin` | `int` | Marge intérieure depuis les bords en pixels. | `48` |
| `logo.path` | `string` | Chemin vers une image logo (`.png`, `.jpg`). | `""` |
| `logo.position` | `string` | Ancrage du logo (`top-left`, `top-center`, `top-right`, `bottom-left`, `bottom-center`, `bottom-right`, `center`). | `"top-right"` |
| `logo.size` | `int` | Dimension maximale du logo en pixels (proportions conservées). | `96` |
| `logo.opacity` | `float` | Opacité du logo entre `0.0` et `1.0`. | `0.9` |
| `logo.margin` | `int` | Marge intérieure du logo en pixels. | `48` |
| `progress_bar.enabled` | `bool` | Active l'affichage de la barre de progression. | `false` |
| `progress_bar.position` | `string` | Emplacement de la barre (`"bottom"` ou `"top"`). | `"bottom"` |
| `progress_bar.height` | `int` | Épaisseur de la barre en pixels (`1` à `256`). | `6` |
| `progress_bar.color` | `string` | Couleur hexadécimale de la progression. | `visual.colors.low` |
| `progress_bar.background_color` | `string` | Couleur hexadécimale de l'arrière-plan de la barre. | `"#FFFFFF33"` |

#### Exemple de configuration

```json
{
  "video": {
    "width": 1920,
    "height": 1080,
    "fps": 60
  },
  "audio": {
    "fft_size": 2048,
    "smoothing": 0.75,
    "low_max_hz": 250.0,
    "mid_max_hz": 4000.0
  },
  "visual": {
    "shape": "circle",
    "background_color": "#0D0D12",
    "colors": {
      "low": "#FF3366",
      "mid": "#33FF99",
      "high": "#3399FF"
    },
    "gradient": {
      "type": "radial"
    },
    "spikes": 28,
    "rotation_speed": 0.25,
    "line_thickness": 4.0,
    "amplitude": 1.0,
    "glow": {
      "enabled": true,
      "radius": 12,
      "intensity": 0.8
    }
  }
}
```

---

## Tests et validation

Le projet embarque une suite de tests automatisés écrite avec Catch2, sans aucun fichier binaire stocké dans le dépôt : les signaux sinusoïdaux et fichiers WAV temporaires sont générés dynamiquement pendant l'exécution.

Exécuter l'ensemble des tests :

```bash
ctest --test-dir build --output-on-failure
```

Couverture actuelle :

- **`core` :** conversion des couleurs hexadécimales RGB/RGBA, gestion des bornes de `ImageBuffer`, chargement et validation stricte des règles JSON.
- **`audio` :** isolation des trois bandes fréquentielles sur ondes pures (100 Hz, 1000 Hz, 8000 Hz), réponse au silence, détection des impacts de basses et décodage de fichiers WAV.
- **`render` :** mélange alpha des pixels, remplissage des aires empilées, déplacement des couches supérieures lors d'un pic de basses, diffusion lumineuse du `PostProcessor` et export d'image fixe via `ImageWriter`.
- **`video` et `cli` :** construction des commandes FFmpeg, écriture de flux vidéo, sémantique de déplacement (`move`) et validation des arguments du terminal (dont `--frame` et `--time`).
- **`integration` :** exécution complète du pipeline sur signal composite jusqu'à la vérification des flux vidéo H.264 et audio AAC via `ffprobe`.

---

## Benchmarks

Le projet inclut un programme de mesure de performances isolées (`benchmarks/bench_pipeline.cpp`) permettant d'évaluer la latence et le débit de l'analyse FFT, des moteurs de rendu et du post-traitement lumineux sans dépendre des entrées/sorties disque ni de FFmpeg.

La compilation des benchmarks est désactivée par défaut (`ASIO_BUILD_BENCHMARKS=OFF`). Pour compiler et exécuter la suite de mesures :

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DASIO_BUILD_BENCHMARKS=ON
cmake --build build --target asio_bench -j
./build/asio_bench
```

Options disponibles :

- `-n, --iterations <nombre>` : définit le nombre d'itérations mesurées par résolution (défaut : `40`).
- `--json <chemin>` : exporte les statistiques (moyenne, médiane, P95, FPS et mégapixels par seconde) au format JSON.

---

## Pistes d'évolution

- Ajout de nouveaux moteurs de rendu (barres spectrales, grille symétrique) en implémentant l'interface `asio::IRenderer`.
- Prise en charge de dégradés de couleurs verticaux ou radiaux à l'intérieur de chaque aire empilée.

---

## Contribution

Ce dépôt correspond à un projet personnel et académique. Les contributions externes, *pull requests* et demandes d'ajout de fonctionnalités ne sont pas acceptées.

---

## Licence

Aucune licence open source n'est actuellement attribuée à ce projet. Sauf mention contraire ultérieure, tous les droits sont réservés et la réutilisation ou redistribution du code sans autorisation explicite n'est pas autorisée.