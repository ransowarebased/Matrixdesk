# Matrixdesk

Personal desktop customization for a locally supplied AnyDesk 9.8.5 x86 executable.

The repository contains the builder and the native Matrix UI extension. Vendor executables, reconstructed binaries, memory dumps, account data and local wallpaper settings are excluded from Git.

## Build

Requires Windows, Python 3.10 or newer, and Visual Studio with the x86 C++ tools and Windows SDK.

```powershell
.\build.ps1 -InputExe 'C:\path\to\AnyDesk.exe' -Python python -VisualStudio 'D:\Programacao\Visual Studio 2022'
```

The builder accepts only the inspected executable SHA-256 `b25c0cbf0bf56431a3f1df99b7bc3bea4434533a7b4a93a93a51cce6c2955790`. It leaves the input file unchanged and writes `builds\Matrixdesk.exe`, `builds\MatrixUi.dll` and a build manifest. Keep the executable and UI DLL together.

The native extension is compiled with `/W4 /WX`. The builder checks the input identity and every expected patch instruction, handles the loader's BCJ/LZMA encoding, and verifies a complete compression round trip.

## Appearance

The home connection panel has a dark green Matrix background. Its **Wallpaper...** button opens a PNG/JPEG/BMP file chooser. The window menu also offers **Escolher wallpaper...** and **Restaurar fundo Matrix**. The selected image path is stored locally in `%LOCALAPPDATA%\Matrixdesk\appearance.ini`.

Wallpaper drawing is restricted to the identified home-panel paint call. The extension does not change the Windows desktop wallpaper or the remote screen bitmap. It changes local window captions to Matrixdesk and uses green colors in the home panel. The inspected News group and license banners use their existing hidden layout paths.

The executable is a binary customization, not the vendor's source code. Modifications invalidate the vendor's signature. Startup, paint integration and real remote-session behavior are separate validation steps; consult the local build manifest for the results observed on this machine.
