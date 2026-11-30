# FIFA 12 for Apple Silicon

## Requirements

- Apple Silicon M1 and above
- macOS 27.x
- 15 GiB free on the install drive after downloading
- Xcode Command Line Tools (Python 3, Make, Clang). If prompted, install them and reopen Setup.

## Release files

- [FIFA-12-Setup.zip](https://github.com/eshdev11/fifa12-native-mac/releases/latest/download/FIFA-12-Setup.zip) installs the game from your archive.
- [FIFA-12-Settings.zip](https://github.com/eshdev11/fifa12-native-mac/releases/latest/download/FIFA-12-Settings.zip) changes graphics settings (optional).

The [release](https://github.com/eshdev11/fifa12-native-mac/releases/latest) also includes source code for developers. Gatekeeper may block the apps pending Apple notarization.

## Install and play

1. Download **FIFA 12.7z** from [Internet Archive](https://archive.org/details/fifa-12_202603). Keep it compressed.
2. Unzip Setup, open **FIFA 12 Setup.app**, drop in **FIFA 12.7z**, and click **Install**.
3. Open **FIFA 12** from Applications.

**M5 MacBook Air install time: 16 min 48 sec**, including 22 sec for extraction, 5 min 55 sec for compilation, and 7 min 43 sec for ThinLTO linking and bundling.

## Graphics settings

Quit FIFA, unzip Settings, and open **FIFA 12 Settings.app**. Choose resolution, quality, MSAA (Off, 2×, 4×), and VSync. Click **Save** and relaunch FIFA.

## Repository layout

- [port/fifa12](port/fifa12/) — launcher and build configuration
- [port/x86recomp](port/x86recomp/) — x86 translation, graphics, audio, and input
- [tools/macos](tools/macos/) — Swift apps and packaging
- [tools](tools/) — analysis scripts · [patches](patches/) — x86recomp reference changes

Developer checks: a full translation and Setup packaging verify FIFA jump tables against the original executable. Unclassified sites are listed in `switch_review.txt` in the generated directory or release build directory.
