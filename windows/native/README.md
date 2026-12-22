# Compact native Windows target

This is the final-product target. The current C# application is the behavioural beta/oracle while
features are migrated and verified against the same end-to-end scenario matrix.

Hard constraints:

- fully standalone `RuSwitcher.exe`; no .NET, Electron or bundled runtime;
- x64 and ARM64;
- release executable budget: **5 MiB maximum**, preferred 1–2 MiB;
- Windows system DLLs only (`user32`, `ole32`, `uiautomationcore`, etc.);
- application names never control conversion behaviour;
- protected/password fields are capability-detected before copy, deletion or injection.

Build on a Visual Studio Windows runner:

```powershell
cmake -S windows/native -B build/native -A x64
cmake --build build/native --config Release
pwsh scripts/check_windows_binary_size.ps1 build/native/Release/RuSwitcher.exe
```

The native target must not replace the installed beta until it passes word, selection, whole-line,
clipboard restoration, caret/mouse invalidation, multiline and protected-field scenarios on both
architectures and the target applications. A successful build alone is not release acceptance.

## Migration status

Verified locally on Windows ARM64 with real input events (22 December 2026):

- standalone ARM64 and x64 release builds;
- double-Ctrl conversion of the buffered last word (`ghbdtn` to `привет`);
- repeated-trigger undo (`привет` back to `ghbdtn`);
- Backspace in a buffered word (`ghbdt` → Backspace → `tn` → `привет`);
- standard password fields are detected and left unchanged;
- selected-text conversion and repeated-trigger undo in Notepad;
- protected Win32 Edit field remains unchanged, and moving between protected and normal fields
  does not apply stale undo to the wrong field;
- clipboard restoration is now sequence-guarded and refuses an incomplete format snapshot;
- the line command now selects only the prefix up to the caret (interactive validation pending);
- embedded icon and Windows version metadata.

The native beta remains intentionally small, has no third-party runtime dependencies and is built
for ARM64 and x64. Run `scripts/check_windows_binary_size.ps1` for every release build.

Still to validate before replacing the beta: custom and concurrent clipboard formats, line-prefix
behavior in several editors, multiline/emoji and dead-key composition, third-layout behavior,
RDP and x64 interactive input, and automation parity with the macOS stable release. The CTest
core checks are not a substitute for these interactive scenarios.
