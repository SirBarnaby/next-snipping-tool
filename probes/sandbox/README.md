# Tests that press keys or use the clipboard

They run in Windows Sandbox, a throwaway Windows in a window of its own, so they never touch the desktop in use.

```powershell
.\probes\sandbox\Run-InSandbox.ps1 ShortcutTest
```

This starts Sandbox with the built programs in a read-only folder, without network and without sharing the clipboard, runs the one named, shows what it wrote and closes Sandbox again. The results are kept in `results\`.

Only one Sandbox can run at a time. The script stops if one is open.

What Sandbox can't show: how fast something reaches the real screen, elevated windows of the real PC, and keys from a real keyboard. The test sends keys the way remappers do.
