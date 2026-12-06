# BeoPort

This project is a rebuild of `BeoIpcML.exe`, the program in the original Bang & Olufsen **BeoPort** software that connects the B&O PC applications (BeoPlayer and others) to the BeoPort box and the Masterlink system. It comes with a setup that installs your own copy of the original software together with the rebuild. With it, the original B&O software works again on current Windows, including Windows on ARM.

> **Note:** Contrary to the assumption this project started from, the original BeoPort software, including its driver `beopcusb.sys`, runs on Windows 11 on Intel/AMD PCs (x64). There, use the original; this rebuild is not needed. It only matters on Windows on ARM, and the project is not developed further.

> **The original B&O software is not part of this project.** This repository and its setup contain no B&O files. You need your own copy of the original installer (`beoport.exe`).

## The problem with the original software

The B&O applications never talk to the box themselves. They talk to `BeoIpcML.exe` through a shared database (BeoIpc). `BeoIpcML.exe` reaches the box through B&O's own kernel driver, `beopcusb.sys`, version 3.0.0.1 from 2002. That driver has no ARM64 build, and Windows cannot emulate kernel drivers. On Windows on ARM, BeoPlayer therefore starts but has no connection to the box. On Windows 11 x64 the old driver still loads, and the original software works with the box.

## The solution

The rebuilt `BeoIpcML.exe` replaces only this one program:

- It speaks the same BeoIpc protocol as the original: participants such as `System`, `MlRadio` and `MlCd`, the same properties and the same commands. BeoPlayer, BeoIpcConfig and the other original programs work with it unchanged.
- It reaches the box through [MLsrv](https://github.com/BeoToolbox/MLsrv) and the WinUSB driver that ships with Windows, instead of `beopcusb.sys`.

```
BeoPlayer, BeoIpcConfig, …   (original, unchanged)
        │  BeoIpc
BeoIpcML.exe                  (this rebuild)
        │
MLsrv.dll                     (device layer, separate repository)
        │  WinUSB
BeoPort box  ──  Masterlink
```

The rebuild follows the original binary: it uses the same order of steps, the same registry values and the same class names. Where it deviates on purpose, a comment in the code says so.

## What the setup does

`BeoPort.Setup.exe` is a small wizard (Windows only):

1. **Choose your `beoport.exe`.** The setup unpacks the B&O files from it; the InstallShield cabinet is read directly, and the original setup program is not run.
2. **Install** to `C:\Program Files (x86)\Bang & Olufsen\BeoPort` (changeable). Programs, guide and resources go into the same folders as with the original setup.
3. **Replace `BeoIpcML.exe`** with the rebuild and add `mlsrv.dll` and `mlsrvcontrol.dll`. The original is kept as `BeoIpcML.exe.original`.
4. **Write the registry values** in `HKCU\Software\Bang & Olufsen` that no original program creates itself:
   - `BeoReg\UniqueKey`: the machine fingerprint the original registration stores. Without it, BeoPlayer shows the registration dialog at every start.
   - `BeoPlayer\Web\ShowHistory`.
   - `BeoPlayer\N.Radio\ServerURL` and `UserId`, so that N.RADIO loads its station list from the B&O server.
   - `BeoIpc\BeoLinkPC\SystemConfig` and `…\Video`, so that BeoPlayer can start BeoIpcConfig and BeoIpcVideo.
5. **USB driver (optional, the box must be plugged in):** binds the box to the WinUSB driver that ships with Windows. It also sets the device interface GUID of the old B&O driver, so that BeoIpcConfig shows its Adjust and Advanced tabs. This applies to the USB port the box is plugged into; if you use another port later, run the setup again.

Then start BeoPlayer as usual. It starts the rebuilt `BeoIpcML.exe`, and from then on the original software runs with the box.

Only one program can have the box open at a time. While BeoPlayer is running, BeoControl or `beoport-cli` cannot connect, and the other way round.

## macOS and Linux

The original B&O software exists for Windows only, so this project is Windows only as well. On macOS and Linux, use the sister projects instead. They talk to the box directly and need no B&O software:

- [BeoControl](https://github.com/BeoToolbox/BeoControl): a controller with a user interface for B&O systems; it drives the BeoPort box through MLsrv.
- [MLsrv](https://github.com/BeoToolbox/MLsrv): the device layer as a library (.NET and C++), with the command line program `beoport-cli`. Its releases contain ready-to-run builds for Windows, Linux and macOS.

MLsrv has so far been tested with the box on Windows on ARM only; Linux and macOS are expected to work through libusb.

## Settings

The original's settings stay in the registry under `HKCU\Software\Bang & Olufsen\BeoLink PC`. The rebuild adds one setting of its own, `CompatibilityMode`, in `%APPDATA%\Bang & Olufsen\BeoPort\beoport.config.json`:

- `false` (default): the PC follows a source change made at the master.
- `true`: the rebuild behaves exactly like the original, which does not follow.

`BeoIpcML.exe` writes its log to `BeoIpcML.log` in the same folder. Start it with `/console` to see the log in a console window.

## Repository layout

```
CMakeLists.txt
src/BeoIpcML/          rebuilt BeoIpcML.exe (C++20, Win32)
src/BeoPort.Setup/     setup wizard (Win32)
test/BeoIpcML.Tests/   unit tests
```

## Build

You need Visual Studio with the C++ tools (MSVC, CMake, Ninja) on Windows, and the [MLsrv](https://github.com/BeoToolbox/MLsrv) repository next to this one (`../MLsrv`); its C++ port is built from source. Run this in a Visual Studio developer prompt:

```bash
cmake -S . -B out/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/build
out/build/BeoIpcML_tests.exe
```

## Status

Not developed further, because the original runs on Windows 11 x64 (see the note at the top). Verified with the box on Windows on ARM: BeoPlayer starts without the registration dialog, and choosing RADIO switches the master and the box on. Not every function of the original has been rebuilt or tested yet.

## Disclaimer

This is an independent project. It is not affiliated with or endorsed by Bang & Olufsen. Bang & Olufsen, BeoPort, BeoLink, Masterlink and BeoPlayer are trademarks of Bang & Olufsen A/S.
