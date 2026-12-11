# Building and Testing np

Use Visual Studio 2022 or 2026 to build, test, and package np for Windows x64.
For native Mac command-line and Xcode workflows, see [macOS builds](#macos-builds).
Run commands from `src/`; paths in this document are relative to the
repository root. Every `vs2022` preset has a `vs2026` counterpart; substitute
throughout.

## Prerequisites

- Windows 10 version 1903 or newer, x64.
- Visual Studio 2022 with the v143 C++ toolset, or Visual Studio 2026 with the
  v145 C++ toolset, and a Windows SDK.
- CMake 4.2.5 or newer, Git, and Python 3 available on `PATH`.
- PowerShell 7 (`pwsh`) and Windows PowerShell 5.1 (`powershell`) on `PATH`,
  for the `cli_shells` test that runs np through each shell and cmd.exe.
- Network access to fetch Catch2 unless a local repository or prepared source
  is available.
- An x64 developer shell with the Windows SDK's `mt.exe` on `PATH`, for the
  manifest tests.
- A Git checkout, so `--version` includes the commit.

For unattended runs, use the [error-mode
launcher](AGENTS.md#set-the-windows-error-mode-in-the-launcher) to prevent
crash dialogs from blocking tests.

## Build and Test

Each workflow configures, builds with warnings as errors, and runs the full
test suite, stopping if a step fails:

```text
cmake --workflow --preset vs2022-release
```

| Task                    | Workflow preset  | Output                                         |
| ----------------------- | ---------------- | ---------------------------------------------- |
| Release build and tests | `vs2022-release` | `src\build\vs2022\Release\np.exe`              |
| Debug build and tests   | `vs2022-debug`   | `src\build\vs2022\Debug\np.exe`                |
| Release, tests, and zip | `vs2022-package` | `src\build\vs2022\packages\` zip and `.sha256` |

The Release executable uses the static CRT with release hardening enabled.
Debug and Release share one build directory per Visual Studio version.

To configure, build, and test separately:

```text
cmake --preset vs2022
cmake --build --preset vs2022-debug
ctest --preset vs2022-debug
```

List the tests with `ctest --preset vs2022-debug -N`; run a subset with `-R`.
The console tests are described in the
[stream console test guide](src/tests/CONSOLE-TEST.md).

## Clipboard tests

Default CTest runs set `NP_COPY_TO_CLIPBOARD=0` for suites that launch np.  The
application tests use a recording writer.  The `clipboard_real` test skips unless
explicitly enabled.  Run it in a desktop session after the Debug build.  It **overwrites
the session clipboard** and leaves its last test value there.

From `src/` on macOS:

```sh
NP_TEST_REAL_CLIPBOARD=1 ctest --preset macos-debug -R '^clipboard_real$' --output-on-failure
```

In a Windows x64 developer command prompt, use a child shell to scope the opt-in:

```bat
cmd /d /c "set NP_TEST_REAL_CLIPBOARD=1&& ctest --preset vs2022-debug -R clipboard_real --output-on-failure"
```

A passing test on each desktop verifies the native text format, result separators,
terminal eligibility, and preservation of a sentinel in runs that skip copying.
Check that CTest reports the test as passed and executed.

## Additional Workflow Presets

These workflows require additional tools on `PATH`. Clang builds still need
the MSVC and Windows SDK components. For `clang-asan`, follow the
[runtime PATH instructions](AGENTS.md#launch-builds-and-tests-from-a-developer-environment).
List workflows with `cmake --list-presets=workflow`; definitions are in
[`src/CMakePresets.json`](src/CMakePresets.json).

- `clang-debug`, `clang-release`: Build and test with a second compiler.
  GNU-style `clang++`, Ninja, and `lld-link`; full test suite.
- `clang-tidy`: Static analysis. Enabled findings fail the build; also runs
  the full test suite.
- `format-check`: Check C++ formatting. Requires `clang-format`; never
  rewrites files and runs no tests.
- `vs2022-asan`, `clang-asan`: AddressSanitizer checks. Debug workflows;
  configure probes runtime compatibility.
- `clang-ubsan`: UndefinedBehaviorSanitizer checks. Release workflow to
  accommodate the installed runtime's CRT requirements.
- `clang-coverage`: Line and branch coverage. Requires `llvm-profdata` and
  `llvm-cov`; prints the report location. Test and collection errors fail the
  workflow; uncovered lines do not.

Run `clang-tidy` and `format-check` before committing; the primary builds do
not run them. A failed sanitizer probe stops configuration; see
`CMakeFiles\CMakeConfigureLog.yaml` in the build directory.

## Build Outputs and Clean Rebuilds

`<preset>` is the configure preset, such as `vs2022`; `<Config>` is `Debug`
or `Release`.

| Path                                       | Contents                           |
| ------------------------------------------ | ---------------------------------- |
| `src\build\<preset>\np.exe`                | Ninja executable                   |
| `src\build\<preset>\<Config>\np.exe`       | Visual Studio executable           |
| `src\build\clang-coverage\coverage\Debug\` | `report.txt` and `html\index.html` |

For a clean rebuild, delete `src\build\<preset>\` and rerun its workflow.

## macOS Builds

Build the native Mac executable with Ninja or an Xcode-generated project.
The presets select AppleClang explicitly for Ninja and the Xcode developer
directory for both generators. They use C++23 and preserve Windows builds as
separate configurations.

The tested setup is macOS 26.7.1 on arm64, Xcode 26.5 (AppleClang 21 and
macOS SDK 26.5), CMake/CTest 4.4.3, Ninja 1.13.2 and Xcode's Python 3.9.6. The
presets expect Xcode at `/Applications/Xcode.app` and Ninja at
`/opt/local/bin/ninja`. They select arm64 and a deployment target of 26.5;
that setting does not establish runtime support on earlier macOS versions.
Git and Python 3 are required for the test workflows. Catch2 uses the existing
pinned source selection: a prepared override, explicit repository, local
`GIT_DEP_REPOS_CACHE` repository, or upstream acquisition.

Run these commands from `src/`, with CMake 4.4.3 on PATH. Each workflow
configures, builds and runs the applicable CTest suites, stopping on failure:

```sh
cmake --workflow --preset macos-debug
cmake --workflow --preset macos-release
cmake --workflow --preset xcode-debug
cmake --workflow --preset xcode-release
```

| Setup | Executable, relative to the repository root |
| --- | --- |
| Ninja Debug | `src/build/macos-debug/np` |
| Ninja Release | `src/build/macos-release/np` |
| Xcode Debug | `src/build/xcode/Debug/np` |
| Xcode Release | `src/build/xcode/Release/np` |

The Xcode workflows share one generated project. To build and test a selected
configuration separately, use its build and test presets:

```sh
cmake --preset xcode
cmake --build --preset xcode-debug
ctest --preset xcode-debug
```

Open `src/build/xcode/np.xcodeproj` to work in Xcode. The command-line workflows
above exercise that generator through `xcodebuild`; their CTest registration
uses the executable for the selected configuration. The native CTest
suites cover codec, quoting, conversion, shared streams, CLI byte fixtures
(`cli`), Bash round trips (`cli_shells`), native terminal and failure cases
(`cli_streams`), and Git identity refresh. Windows retains its own shell,
console and manifest suites.

To run just the Mac executable suites after a Debug build:

```sh
ctest --preset macos-debug -R '^cli' --output-on-failure
```

`cli_shells` uses `/bin/bash` 3.2.57 with `--noprofile --norc -c` and `LC_ALL=C`,
checking argument count and exact bytes for controlled fixtures. It removes shell
startup environment overrides. It does not paste output into a terminal.
`cli_streams` uses a canonical PTY for non-ASCII input and native EOF, with
echo disabled and signal characters treated as content so received Ctrl+Z can
be tested. Real pipes cover partial writes and a nonblocking read error after
partial input. Separate test executables substitute startup failure and an
allocation exception at existing boundaries; the product has no injection
switch. Each child wait is bounded, and each CLI suite has a 60-second CTest
limit. Reads after child exit rely on these executables not starting
descendants that inherit the output pipes.

Run `cmake --workflow --preset macos-tidy` for analysis of shared and Mac-only
C++ and Objective-C++ sources.  This preset uses LLVM clang-tidy 23.1.1 at
`$HOME/usr/opt/llvm-23.1.1/bin/clang-tidy` with the selected Apple headers and
compiler resource directory. For formatting, put clang-format 23.1.1 on PATH
and run `cmake --build build/macos-debug --target format-check` after configuring
the Debug tree. The formatting target checks files without rewriting them.

The exact installed tool versions, workflow results and remaining acceptance
work are recorded in the implementation plan in the documentation worktree.
Interactive pasting of values containing control bytes remains untested;
script parsing and PTY input/EOF do not establish that behavior.

### macOS Package and CI

The `macos-package` workflow configures, builds and tests the `macos-ci`
Release preset, then writes `np-v<version>-macos-arm64.zip` and its `.sha256`
file to `src/build/macos-ci/packages/`. The ZIP contains `np`, `README.md`
and `LICENSE`. The executable carries only the linker's ad hoc signature.

```sh
cmake --workflow --preset macos-package
```

`macos-ci` inherits `macos-release` with two changes: CMake finds Ninja on
PATH, and `CMAKE_OSX_SYSROOT` is `macosx`, so `xcrun` selects the macOS SDK of
the Xcode in the preset's `DEVELOPER_DIR`. The compiler, architecture and
deployment target are unchanged.

The `macos` job in `.github/workflows/build.yml` runs this workflow on the
GitHub `macos-26` image and uploads the `np-macos-arm64` artifact. Before
building, it reports the tool versions and fails if the SDK under the preset's
`DEVELOPER_DIR` is older than the deployment target.
