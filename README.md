# FIFA 12 for Apple Silicon

## Requirements

- **Apple Silicon Mac running macOS 27.x** — M1, M2, M3, M4, or M5 families, including Pro, Max, and Ultra variants where available. Tested on an **M5 MacBook Air**. Intel Macs are unsupported.
- **Apple’s Command Line Tools for Xcode** for the one-time build. If prompted, install them and reopen Setup. They provide Python 3, Make, and Clang.
- The supported **FIFA 12.7z** archive and **15 GiB of free space** on the install drive after downloading.

## Release files

The [latest release](https://github.com/eshdev11/fifa12-native-mac/releases/latest) includes two Mac apps.

| Download | What it does |
| --- | --- |
| [FIFA-12-Setup.zip](https://github.com/eshdev11/fifa12-native-mac/releases/latest/download/FIFA-12-Setup.zip) | Installs FIFA 12 using your separate game archive. Start here. |
| [FIFA-12-Settings.zip](https://github.com/eshdev11/fifa12-native-mac/releases/latest/download/FIFA-12-Settings.zip) | Optional app for changing graphics settings after installation. |

The **Source code** archives are for developers. Both apps are pending Apple notarization. Gatekeeper may block them.

## Install and play

1. Download **FIFA 12.7z** from [Internet Archive](https://archive.org/details/fifa-12_202603). Keep it compressed.
2. Unzip **FIFA-12-Setup.zip** and open **FIFA 12 Setup.app**.
3. Drop **FIFA 12.7z** into the setup window and click **Install**.
4. When setup finishes, open **FIFA 12** from Applications.

**Install time:** On an M5 MacBook Air, the previous installer took **24 min 28 sec**. Compilation took **7 min 20 sec**, and ThinLTO linking and bundling took **10 min 21 sec**. The new 7-Zip extraction step took 24 seconds in a separate test. Other Macs may vary.

## Graphics settings

Quit FIFA 12, unzip **FIFA-12-Settings.zip**, and open **FIFA 12 Settings.app**. Choose your **resolution**, **rendering quality**, **anti-aliasing** (Off, 2× MSAA, or 4× MSAA), and **Wait for VSync**. Click **Save**, then launch FIFA 12 to use the new settings.

## Repository layout

- [port/fifa12](port/fifa12/) — FIFA launcher and build configuration.
- [port/x86recomp](port/x86recomp/) — x86 translation, graphics, audio, and input.
- [tools/macos](tools/macos/) — Swift Setup and Settings apps and release packaging.
- [tools](tools/) — game analysis scripts. [patches](patches/) — reference changes to x86recomp.
