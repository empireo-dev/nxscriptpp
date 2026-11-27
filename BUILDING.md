# Building nxscriptpp

The build produces `nxscriptpp` on Linux or `nxscriptpp.exe` on Windows. The
executable embeds CPython 2.7.3, its Python modules, and the other application
libraries. It uses the shared compiler runtime installed on the target system.
You can use a release binary from GitHub if you only need to run the tool.
[GitHub Releases](https://github.com/empireo-dev/nxscriptpp/releases)

CMake builds the dependencies in `lib/` from bundled sources and downloads
Boost on the first configure of each build directory. For a build without
network access, use the release source ZIP or supply an extracted Boost tree.
See [Building with local Boost](#6-building-with-local-boost).

## 1. What you need

| Tool | Requirement |
| --- | --- |
| C and C++ compilers | A C++23-capable toolchain. The release workflow uses MSVC from Visual Studio 2022 on Windows and GCC on Ubuntu 24.04. |
| CMake | 3.25 or newer |
| Ninja | Required for the presets below |
| Git | Optional if you download a source ZIP |

### Windows

Install Visual Studio Community or Build Tools for Visual Studio. Select
**Desktop development with C++** and include the x64 MSVC tools, a Windows SDK,
and **C++ CMake tools for Windows**. Use MSVC for the commands below. The
embedded CPython Windows build requires MSVC or clang-cl.

From the Start menu, open **x64 Native Tools Command Prompt for VS 2022** (or the
entry for your installed version). If you prefer PowerShell, initialize the
developer environment in that window. For example, with Visual Studio 2022
Community installed in its default location:

```powershell
& 'C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\Launch-VsDevShell.ps1' -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
```

Run `cl`, `cmake --version`, and `ninja --version` in that window to check
the toolchain. Use a prepared window for both configure and build.

### Linux

On Ubuntu 24.04, install the compiler, CMake, and Ninja:

```bash
sudo apt install build-essential cmake ninja-build
```

Install Git as well if you plan to clone the repository. The bundled CPython
sources are built by CMake, so a separate Python installation is unnecessary
for the app or its native tests. The release packaging script uses Python 3.

## 2. Get the sources

```text
git clone https://github.com/empireo-dev/nxscriptpp.git
cd nxscriptpp
```

If you downloaded a ZIP, extract it and open a shell in the directory containing
`CMakeLists.txt` and `CMakePresets.json`.

## 3. Build

Run the commands from the source directory. On Windows, use the x64 developer
shell from section 1.

**Windows**

```bat
cmake --preset build-win
cmake --build --preset build-win --parallel 4
.\out\bin-win\nxscriptpp.exe --help
```

**Linux**

```bash
cmake --preset build
cmake --build --preset build --parallel 4
./out/bin/nxscriptpp --help
```

The first configure fetches and extracts Boost and prepares the bundled
libraries. Subsequent builds reuse that directory and compile what changed.
Use `--target nxscriptpp` on the build command to build just the app in a
directory that also has tests enabled.

## 4. Presets

Use the same preset name for configure and build. `cmake --list-presets` shows
the configure presets for your platform. [CMakePresets.json](CMakePresets.json)

| Preset | Platform | Configuration | Build directory | Executable |
| --- | --- | --- | --- | --- |
| `build` | Linux | Release | `out/build` | `out/bin/nxscriptpp` |
| `build-debug` | Linux | Debug | `out/build-debug` | `out/bin-debug/nxscriptpp` |
| `build-win` | Windows | Release | `out/build-win` | `out/bin-win/nxscriptpp.exe` |
| `build-win-debug` | Windows | Debug | `out/build-win-debug` | `out/bin-win-debug/nxscriptpp.exe` |

Use Release for normal use and Debug when stepping through the code. Each
preset has its own CMake cache and dependency build under `out/`.

## 5. Options and tests

Pass `-DNAME=VALUE` when configuring. CMake remembers the value in that preset's
build directory. Reconfigure the preset to change it.

| Option | Default | What it does |
| --- | --- | --- |
| `NXSCRIPTPP_BUILD_TESTS` | `OFF` | Builds the native tests and `ui_preview` in the corresponding `out/bin*/tests/` directory. |
| `FETCHCONTENT_SOURCE_DIR_BOOST` | Unset | Uses an extracted Boost CMake source tree. See section 6. |
| `NXSCRIPTPP_PYCDCPLUS_SOURCE_DIR` | Empty | Uses an absolute path to a compatible pycdcplus development checkout. Clear the value to go back to the pinned archive in `lib/pycdc/`. |

Local and release builds use the toolchain's default runtime linkage. Windows
Release builds use the DLL runtime (`/MD`) and require the x64 Visual C++
runtime on the target system. Linux Release builds use the system's shared GCC
and C++ runtime libraries.
[Release workflow](.github/workflows/release.yml)

Run the native tests after enabling them and building all targets.

**Windows**

```bat
cmake --preset build-win -DNXSCRIPTPP_BUILD_TESTS=ON
cmake --build --preset build-win --parallel 4
ctest --test-dir out/build-win --output-on-failure
```

**Linux**

```bash
cmake --preset build -DNXSCRIPTPP_BUILD_TESTS=ON
cmake --build --preset build --parallel 4
ctest --test-dir out/build --output-on-failure
```

## 6. Building with local Boost

CMake pins Boost **1.92.0** and checks the SHA-256 of
`boost-1.92.0-cmake.tar.xz` on download. It builds Boost.Asio and Boost.Process
with their dependencies, with `BOOST_PROCESS_USE_STD_FS` enabled. An installed
Boost package or `Boost_ROOT` does not satisfy this FetchContent setup.
[Dependency configuration](CMakeLists.txt)

A Git checkout or GitHub's automatic source ZIP fetches the archive at configure
time. The project's `nxscriptpp-<version>-source.zip` release asset includes the
matching archive in `lib/`. For a checkout, place the matching archive there
before starting the offline build. For revisions with a different pin, use the
URL and SHA-256 in that revision's `CMakeLists.txt`.
[Boost 1.92.0 CMake archive](https://github.com/boostorg/boost/releases/download/boost-1.92.0/boost-1.92.0-cmake.tar.xz)

From the source directory, verify the archive against the SHA-256 pin in
`CMakeLists.txt`. In PowerShell use
`Get-FileHash lib/boost-1.92.0-cmake.tar.xz -Algorithm SHA256`. In Bash use
`sha256sum lib/boost-1.92.0-cmake.tar.xz`. Then extract Boost under `out/`:

```text
cmake -E make_directory out
cmake -E chdir out cmake -E tar xf ../lib/boost-1.92.0-cmake.tar.xz
```

Point CMake at the extracted directory that contains Boost's top-level
`CMakeLists.txt`. The same absolute path can be used with any of the four
presets.

**Windows PowerShell**

```powershell
cmake --preset build-win "-DFETCHCONTENT_SOURCE_DIR_BOOST=$PWD/out/boost-1.92.0"
cmake --build --preset build-win --parallel 4
```

**Windows Command Prompt**

```bat
cmake --preset build-win "-DFETCHCONTENT_SOURCE_DIR_BOOST=%CD%/out/boost-1.92.0"
cmake --build --preset build-win --parallel 4
```

**Linux Bash**

```bash
cmake --preset build "-DFETCHCONTENT_SOURCE_DIR_BOOST=$PWD/out/boost-1.92.0"
cmake --build --preset build --parallel 4
```

CMake trusts the source tree you supply. To resume normal fetching, reconfigure with
`-U FETCHCONTENT_SOURCE_DIR_BOOST`. Keep `FETCHCONTENT_FULLY_DISCONNECTED` off for
a fresh offline build so CMake can still extract the archives bundled in `lib/`.

## 7. Without presets

You can also generate a Visual Studio solution. Use a separate build directory
so its generator has its own cache:

```bat
cmake -S . -B out/build-win-vs -G "Visual Studio 17 2022" -A x64
cmake --build out/build-win-vs --config Release --parallel 4
```

Executable paths are still selected by platform and configuration. This
example writes `out/bin-win/nxscriptpp.exe`, the same output as the Ninja
Release preset.

## When something goes wrong

- **CMake cannot find the compiler or Ninja on Windows.** Check the tools from
  the x64 developer shell and run both CMake commands there.
- **Boost download fails.** Use the pinned archive and the source override in
  section 6. If an override is already cached, check that it points to an
  extracted Boost CMake source tree.
- **Boost warns about `_WIN32_WINNT`.** The current project sets
  `_WIN32_WINNT=0x0A00` for C++, targeting Windows 10 or newer. Reconfigure
  from the current checkout so the generated build picks up that definition.
- **MSVC warns about `/EHsc` or the linker cannot resolve
  `boost::throw_exception`.** If an earlier command set `CMAKE_CXX_FLAGS` to
  just a Windows version definition, restore CMake's default MSVC flags with
  `cmake --preset build-win -U CMAKE_CXX_FLAGS`, then rebuild. Use the Debug
  preset name if that is the affected cache.
- **CMake reports a generator mismatch or an old source path.** A configured
  build directory belongs to its generator, toolchain, and source location.
  Configure in a new directory, for example with
  `cmake --preset build-win -B out/build-win-new`, then build with
  `cmake --build out/build-win-new`.
