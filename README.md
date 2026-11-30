# FIFA 12 for Apple Silicon

Play offline on macOS 27.x. Allow 15 GiB of free space after downloading.

## Install and play

The installer is a test build pending Apple notarization. Gatekeeper may block it.

1. Download **FIFA 12.7z** from [Internet Archive](https://archive.org/details/fifa-12_202603). Keep it compressed.
2. Download [FIFA 12 Setup (Preview)](https://github.com/eshdev11/fifa12-native-mac/releases/download/setup-preview-1/FIFA-12-Setup.zip), unzip it, and open **FIFA 12 Setup.app**.
3. Drop **FIFA 12.7z** into the setup window and click **Install**.
4. When setup finishes, open **FIFA 12** from Applications.

If prompted, install Apple’s Command Line Tools and reopen the installer.

**Install time:** On an M5 MacBook Air, setup from the downloaded archive took **24 min 28 sec**. Compilation took **7 min 20 sec**, and ThinLTO linking and bundling took **10 min 21 sec**. Other Macs may vary.

## Graphics settings

Unzip [FIFA 12 Settings](https://github.com/eshdev11/fifa12-native-mac/releases/download/setup-preview-1/FIFA-12-Settings.zip), open the app, and save your changes before launching the game.

## Repository layout

| Folder | Purpose |
| --- | --- |
| [port/fifa12](port/fifa12/) | FIFA-specific launcher, build files, and configuration for translating the PC game. |
| [port/x86recomp](port/x86recomp/) | The recompiler and runtime that handle Windows graphics, audio, and input on the Mac. |
| [patches](patches/) | A reference patch for FIFA-specific changes to x86recomp. |
| [tools](tools/) | Developer scripts for inspecting the PC executable and tracking porting progress. |
| [tools/macos](tools/macos/) | The Swift Setup and Settings apps, their icons, and the scripts that package them for release. |
