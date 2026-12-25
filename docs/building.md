# Building and testing

Needs Windows 10 22H2 x64, Visual Studio 2022 C++ Build Tools with a Windows SDK, and CMake 3.24 or later. The build downloads nothing.

```powershell
.\Build.ps1
```

This builds Release into `build\` and runs the tests. `-Configuration Debug` builds Debug, `-SkipTests` only builds.

With Microsoft's address checker, which finds memory that is used wrongly while the tests run. It needs "C++ AddressSanitizer" from the Build Tools:

```powershell
cmake -S . -B build-checked -G "Visual Studio 17 2022" -A x64 -DSNIP_CHECK_ADDRESSES=ON
cmake --build build-checked --config Release --parallel
ctest --test-dir build-checked -C Release --output-on-failure
```

## The setup file

The build also makes `build\Release\The Next Snipping Tool Setup.msi`, a package for Windows' own installer. `setup\MakeSetup.cpp` writes it with nothing but Windows itself.

- It installs for the person who opens it, into `%LOCALAPPDATA%\Programs`, and asks for no administrator.
- A newer version takes the place of the one before and keeps all settings. An older one is refused.
- It is removed under Apps in Windows' settings. That also takes back the entry for signing in, the one in File Explorer, the settings and the app's own files. Saved snips stay, and snips that still wait for their folder are saved first.
- For this the program is started with `--end`, `--save-rest`, `--clean-up`, `--installed` and `--updated` (`src\core\StartOrder.h`, `src\app\Removal.h`). A drawing or a GIF with unsaved changes is asked about first.

`SetupTests` reads the file as if it were about to be installed and changes nothing. `probes\setup\Test-Setup.ps1` really installs, updates and removes the app, so it runs only on a machine of GitHub's or in Windows Sandbox.

The file isn't signed yet, so Windows warns about it when it was downloaded.
