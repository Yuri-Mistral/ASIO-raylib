# Journal des modifications

Toutes les modifications notables de ce projet sont documentées dans ce fichier.

## [Unreleased]

### Ajouté
- Suite de benchmarks isolés (`benchmarks/bench_pipeline.cpp`, cible optionnelle `ASIO_BUILD_BENCHMARKS`) mesurant l'analyse FFT, le rendu géométrique et le post-traitement sur 720p, 1080p et 4K avec export JSON.
- Option `--draft` en ligne de commande pour générer rapidement des prévisualisations en demi-résolution sans effet de lueur.
- Résolution automatique des préréglages par nom court (`-c bass_boost`) depuis les répertoires locaux, utilisateur (`~/.config/asio/`) et d'installation, accompagnée d'une cible CMake `reinstall`.
- Paramètres géométriques et chromatiques configurables dans la section `visual` : nombre de pics (`spikes`), vitesse de rotation continue (`rotation_speed`) et dégradés internes radiaux ou verticaux (`gradient`).
- Incrustations configurables (titre, artiste avec police TrueType UTF-8, logo redimensionné et barre de progression) via la section `overlay` du JSON et les options CLI (`--title`, `--artist`, `--logo`, `--font`, `--progress-bar`).

### Modifié
- Réutilisation des tampons de travail et du noyau gaussien dans `PostProcessor` entre les frames afin d'éviter les allocations dynamiques répétées.

## [0.1.1] - 2026-12-09

### Ajouté
- Pipeline séquentiel complet en C++20 (`core`, `audio`, `render`, `video`, `cli`).
- Décodage audio via FFmpeg et analyse spectrale logarithmique sur 128 bandes avec PocketFFT.
- Détection d'impacts transitoires sur les basses fréquences (`punch`) et suivi d'enveloppe asymétrique.
- Deux moteurs de rendu en aires pleines empilées (`circle` et `line`) lissées par splines de Catmull-Rom et anticrénelage SDF.
- Post-traitement lumineux (`glow`) par flou gaussien séparable en deux passes.
- Export vidéo MP4 (H.264 / AAC) synchronisé et export d'images fixes (`--frame`, `--time`).
- Chargement et validation stricte des configurations JSON avec cinq préréglages dans `configs/`.
- Suite de tests unitaires et d'intégration avec Catch2 et CTest.