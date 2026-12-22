# Building and testing

Needs Windows 10 22H2 x64, Visual Studio 2022 C++ Build Tools with a Windows SDK, and CMake 3.24 or later. The build downloads nothing.

```powershell
.\Build.ps1
```

This builds Release into `build\` and runs the tests. `-Configuration Debug` builds Debug, `-SkipTests` only builds.
