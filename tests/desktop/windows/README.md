# Windows desktop tests

Run from the repository root with PowerShell 7:

```powershell
pwsh -NoProfile -File tests/desktop/windows/test.ps1
pwsh -NoProfile -File tests/desktop/windows/test.ps1 -SkipBuild
pwsh -NoProfile -File tests/desktop/windows/test.ps1 -FixturesOnly
```

The default suite builds native tests for the host architecture, exercises isolated
installer logic in Windows PowerShell (as used by setup), Go supervisor and updater,
native UI/menu/transfer tests, and the Go/native bridge including the shared Unicode
ZIP fixture. `-SkipBuild` uses existing test binaries; `-FixturesOnly` exercises the
six isolated PowerShell fixtures and the Go supervisor without building the native
application. Go uses `GO`, PATH, or the repository's cached Go toolchain; the
supervisor test requires the pinned Tailscale module in the Go cache. Windows AMD64
runs the supervisor and bridge with Go's race detector.

The safe suite uses disposable filesystem trees, GUID-scoped registry fixtures and
named events, mocked service operations and a private desktop. It never intentionally
installs or uninstalls TailNova, changes the real PATH/Start layout, operates the live
SCM/network backend, or signs in to an account. Caller opt-in environment variables
are temporarily cleared, and the caller environment is restored even on failure.
Native ZIP and Go fixture failures leave their paths under `build/work/tests`.

## Read-only artifact checks

These require existing artifacts, not installation:

```powershell
python tests/desktop/windows/package-arch.py amd64 <installer.exe>
```

Package architecture also supports `arm64` and `--release <release-dir>`.
## Dedicated Windows test machine only

Do not use these as part of the normal developer-host suite. Use a Windows test
machine with the expected installer toolchain, existing build and core artifacts, and
an official or bundled service for read-only checks. The E2E fixture rewrites
installer destinations and mocks service mutation, but it exercises actual NSIS,
creates temporary user registry entries and shortcuts, and reads live backend
status. Keep it away from a real user's desktop/account. The explicit
`--dedicated-test-machine` flag is required before any action.

```powershell
python tests/desktop/windows/installer-e2e.py --dedicated-test-machine
```

The E2E script exercises silent NSIS install, failed repair and rollback,
running-client shutdown, and uninstall; it verifies that the official service
and unrelated clients remain untouched. On a disposable Windows VM, manually
check the installer wizard, optional shortcuts and Finish choices.

For Shell integration on a dedicated Windows VM, manually verify that Open
activates the existing window, Pin to Start requires explicit consent, and an
unindexed shortcut produces no unexpected Explorer window. The normal
`start-pin-menu-test.exe --signals` fixture remains isolated to named events.

The updater's real installed-service/archive integration is disabled by default.
Only on a dedicated machine, follow the applicable Go tests' explicit environment
opt-ins and invoke them directly (not through `test.ps1`).

Native test builds live in `build/windows-tests-amd64` or `build/windows-tests-arm64`, separate from the release GUI and its CMake cache.
