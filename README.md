# FIFA 12 for Apple Silicon

Play the PC version of FIFA 12 offline on an Apple Silicon Mac running **macOS 27.x**. The setup tool uses the original PC game files to build an ARM64 Mac app with Metal graphics. You only need to run setup once.

## Install and play

Have at least **15 GiB of free space** on the destination drive after downloading both files.

1. **Download the game archive.** On the [FIFA 12 Internet Archive page](https://archive.org/details/fifa-12_202603), choose **FIFA 12.7z** under the download options. Leave the file compressed.
2. **Download and unzip the Mac installer.** Double-click the [FIFA 12 Setup for macOS 27 ZIP](https://github.com/eshdev11/fifa12-native-mac/releases/download/macos27-cli-3/FIFA-12-Setup.zip) in Finder after downloading it.
3. **Open the installer.** In the extracted setup folder, double-click **Install FIFA 12.command**. Terminal opens. If macOS prompts you to install Apple’s Command Line Tools, finish that installation and then open the command again.
4. **Drop the game archive into Terminal.** When the installer asks for the game, drag **FIFA 12.7z** from Finder into the Terminal window and press **Return**. Keep the window open while it checks the archive, extracts the game, and builds the app. Progress appears in Terminal.
5. **Launch FIFA 12.** When Terminal prints `Installed` followed by a path, open **FIFA 12.app** at that location in Finder. Setup normally uses the Mac’s **Applications** folder. If your account cannot write there, it uses **Applications** inside your home folder.

## Graphics settings

Download and unzip [FIFA 12 Settings](https://github.com/eshdev11/fifa12-native-mac/releases/download/macos27-cli-3/FIFA-12-Settings.zip). With FIFA closed, open **FIFA 12 Settings.app**, choose your resolution, quality, anti-aliasing, and VSync, then click **Save**. Your settings apply the next time you launch FIFA.

## If setup stops

Each run saves a log in `~/Library/Logs/FIFA 12 Setup/`. In Finder, press **Shift–Command–G** and paste that path to open the folder. If setup reports that the archive differs from the supported copy, check that you downloaded **FIFA 12.7z** in step 1. For a repacked copy, you can supply the extracted game folder instead.

To update an existing installation, quit FIFA 12, open Terminal in the extracted setup folder, and run:

```sh
./"Install FIFA 12.command" --replace
```

## About the port

The port uses x86recomp to statically recompile FIFA 12 PC v1.5.0.0 from 32-bit x86 to ARM64. Its runtime handles Win32 calls, Direct3D 9 graphics through Metal, DirectSound audio, and XInput. The GitHub installer provides the runtime and translation metadata. The game files come from the separate archive.

Developers can find the port in `port/` and the installer scripts in `tools/macos/`. To package an installer from a working developer checkout with the supported binaries, populated symbols, and a built native port, run the following with a new output filename:

```sh
tools/macos/build-kit.sh "/path/to/FIFA 12 Setup.zip"
```
