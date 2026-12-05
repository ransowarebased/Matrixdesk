# Contributing to Matrixdesk

Matrixdesk is an independent, unofficial modification of AnyDesk. Contributions belong to the customization layer and its build tools; the repository does not contain the vendor's source code.

## Development setup

You need Windows, Python 3.10 or newer, Visual Studio C++ x86 build tools, and the Windows SDK. Supply your own local copy of the supported AnyDesk 9.8.5 x86 executable. The builder checks its SHA-256 and rejects other versions.

Create a branch for a focused change, then build from the repository root:

```powershell
.\build.ps1 -InputExe 'C:\path\to\AnyDesk.exe' -Python python -VisualStudio 'D:\Programacao\Visual Studio 2022'
python .\tools\verify.py --output .\builds
```

Build output stays under `builds/`. Keep `Matrixdesk.exe` and `MatrixUi.dll` together when running a build.

## Code quality

- Keep changes small and explain the resulting behavior.
- Write all product text, documentation, release notes, code comments and commit messages in English.
- Compile the native extension with `/W4 /WX`; fix warnings instead of suppressing them.
- Remove unused functions, imports, abandoned code and commented-out implementations.
- Use comments to explain non-obvious invariants, calling conventions and rendering boundaries.
- Preserve existing settings and keep changes confined to the requested feature.
- Add meaningful validation for changed behavior; avoid tests that only repeat the implementation.

## Changes to binary patches

Every new patch must have evidence from the supported executable. Record the function or rendering path, RVA, expected original bytes, replacement bytes and the behavior affected. Distinguish static observations from behavior actually observed at runtime.

Keep the input hash and expected-byte checks. Account for the loader's BCJ/LZMA transformations, instruction boundaries, relocations, register preservation and calling conventions. Do not broaden version support by removing validation guards.

For protected binaries, keep IDA autoanalysis disabled unless explicitly requested and analyze the relevant functions directly. Preserve existing analysis work. Never describe a successful startup check as proof that every session feature works.

## Changes to the interface

Keep wallpaper and home-panel styling separate from the remote screen image and Windows desktop wallpaper. Hide unwanted interface groups through their existing layout paths so that empty space is reclaimed. Check window resizing and the wallpaper controls after changing paint hooks or layout behavior.

## Pull requests

Include the problem, what changes for the user, and the checks you ran. For binary changes, include the evidence and patch preconditions. For interface changes, include a screenshot when useful and remove personal information from it. State any behavior that remains unverified, such as remote-session duration or manual image selection.

Before submitting:

```powershell
git diff --check
python -m py_compile .\tools\build.py .\tools\verify.py
```

Run the native build and executable verification when the changes affect the builder, binary patches or UI extension. Keep your branch up to date and use a clear commit message that describes the change.

## Reports and private data

Bug reports should include the Matrixdesk commit, supported executable version, Windows version, steps to reproduce, and sanitized logs when relevant.

Do not commit vendor executables, reconstructed binaries, memory dumps, IDA databases, license material, credentials, account configuration, connection identifiers, personal wallpapers or other private data. The existing ignore rules are a starting point; inspect staged files before pushing.
