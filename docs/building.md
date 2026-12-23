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
