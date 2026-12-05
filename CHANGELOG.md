# Changelog

## 1.0.0 — 2026-12-05

The first public release of Matrixdesk, an independent and unofficial modification of AnyDesk 9.8.5 for Windows x86.

### Features

- Dark theme with a green Matrix-inspired appearance.
- Matrix background and a PNG, JPEG or BMP wallpaper chooser for the home panel.
- A new Matrixdesk icon, generated from the connection symbol and embedded at seven resolutions.
- Hidden license banners and News group in the local interface.
- Removed home-screen onboarding and tutorial cards through the existing disabled-card layout path.
- Adjusted local session-limit and countdown handling.
- Reproducible build tools, patch validation and contribution guidelines.
- English text throughout the Matrixdesk customization, documentation and release notes.

### Getting started

Download `Matrixdesk-v1.0.0-windows-x86.zip`, extract it and run `Matrixdesk.exe`. Keep `MatrixUi.dll` in the same folder. Use **Wallpaper...** to choose an image, or the window menu to restore the Matrix background.

The executable and UI library are also available separately. `SHA256SUMS.txt` contains download checksums. The Matrixdesk project version is 1.0.0; its AnyDesk base and the upstream `--version` command still report 9.8.5.

### Validation and limitations

The builder checks the input executable, every patch's expected bytes, the BCJ/LZMA round trip, extension imports, and icon and version resources. Command-line startup is tested, and the home panel and wallpaper button have been observed through native window inspection.

Manual wallpaper selection and a remote session lasting more than five minutes still need end-to-end confirmation. The modified executable does not retain the vendor's original signature.

Matrixdesk is not affiliated with or endorsed by AnyDesk. Proprietary components remain the property of their respective owners.
