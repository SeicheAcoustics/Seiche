<!-- <p align="center">
  <img width="180" src="assets/logo_v2.png" alt="Seiche">
  <p align="center"><b><font size=32px>Seiche</font></b></p>
</p> -->

<p align="center">
  <img width="600px" src="assets/logo-text-color.svg" alt="Seiche">
</p>

---
<!------------------------------------------------------------------->

**Seiche** is an open-source application for rendering and analyzing acoustical properties of 3D spaces via meshes. 
The project is inspired by [pyroomacoustics](https://github.com/LCAV/pyroomacoustics), a library for testing and simulating acoustics algorithms written by Robin Scheibler.

**Website & user guide:** [seicheacoustics.github.io](https://seicheacoustics.github.io)

<p align="center">
  <img width="700" src="assets/seiche-screenshot.png" alt="SeicheAcoustics ">
</p>

## **Get Involved!**

## [Discord](https://discord.gg/Q9ZtTcZZvH)

#### Contacts:

William (Zhiwen) Chen (williamchzw@gmail.com, [LinkedIn](https://www.linkedin.com/in/william-chen-821300149/)), *Co-Founder & Designer*

Evan M. Matthews (ematth1@outlook.com, [LinkedIn](https://www.linkedin.com/in/ematth)), *Co-Founder & Programmer*

<!------------------------------------------------------------------->

## Mission Statement

Seiche has two missions:

1. Make room acoustics design accessible and intuitive for designers via open-source software.
2. Connect people passionate about designing for the auditory sense, from both the technical and the creative sides.

By accomplishing these missions, we hope to increase the usage of acoustic tools in the design community and make light of sound as a necessary consideration for future spaces.

<p align="center">
  <img width="700" src="assets/readme-image.png" alt="Mission Statement visual">
</p>

## Setup

The latest build of Seiche is running on C++17 with Qt6 and Eigen3 dependencies.

### Distributable

Pre-built packages for every version are on the [Releases](https://github.com/SeicheAcoustics/Seiche/releases/latest) page. Each package includes the `materials/` library.

| Platform | Package | Notes |
|---|---|---|
| Windows | `Seiche-<version>-windows.zip` | 64-bit; Qt, MSVC and OpenMP runtimes bundled. Run `Seiche.exe`. |
| macOS | `Seiche-<version>-macos.zip` | Universal `Seiche.app` (Apple silicon and Intel). |
| Linux | `Seiche-<version>-linux.tar.gz` | x86-64 binary; requires Qt 6 (with Multimedia) installed on the system. |

### Self-Compiling

Requirements:

- A C++17 compiler (MSVC, MinGW, Clang or GCC)
- [Qt 6](https://doc.qt.io/qt-6/qt-online-installation.html) with the **Multimedia** module (the open individual license is enough). CI builds with Qt 6.12.0.
- CMake ≥ 3.21 and Ninja
- Eigen3 (downloaded automatically if not installed)
- Optional: OpenMP for multithreading (on macOS, `brew install libomp`)

1. Clone the repository

    ```bash
    $ git clone https://github.com/SeicheAcoustics/Seiche.git
    ```

2. Install Qt 6. For a Windows MinGW build, make sure to include the **MinGW** toolchain component under *Qt > Developer and Designer Tools*; for MSVC, install the `msvc2022_64` Qt kit instead.

3. Build with the CMake presets, pointing `QT_PREFIX_PATH` at your Qt install:

    ```bash
    $ export QT_PREFIX_PATH=~/Qt/6.12.0/macos   # e.g. C:/Qt/6.12.0/msvc2022_64 on Windows
    $ cmake --preset release
    $ cmake --build --preset release
    ```

    Alternatively, the `build_windows.sh` (MinGW) and `build_macos.sh` scripts configure and build into `build/`; they may need slight tweaks to your Qt and compiler paths.

4. Run the `Seiche` executable.

```bash
$ ./build/release/Seiche.exe                       # Windows
$ ./build/release/Seiche.app/Contents/MacOS/Seiche # macOS
$ ./build/release/Seiche                           # Linux
```

(When using the build scripts, replace `build/release` with `build`.)

### Testing

The test suite uses Qt Test and runs headless:

```bash
$ cmake --preset test
$ cmake --build --preset test
$ ctest --preset test
```

## Command-Line Rendering

The build also produces `SeicheCLI`, a headless renderer for `.room` project files saved from the app. It renders every source/listener pair and writes the results without opening a window.

```bash
$ ./build/SeicheCLI --project my_room.room --output renders/my_room
```

Relative paths inside a `.room` file (mesh, audio) are resolved against the folder containing that file. Every source needs an audio file, either its own or the project's default sound; the CLI exits with an error otherwise.

| Option | Default | Description |
|---|---|---|
| `-p, --project <file>` | *(required)* | Project file to render. |
| `-o, --output <dir>` | `outputs/simulation_<timestamp>` next to the executable | Output directory. |
| `--method <method>` | `ray` | `ray` (ray tracing + image sources), `dg2d`, or `dg3d` (wave-based discontinuous Galerkin). |
| `--max-order <order>` | `3` | Maximum image-source reflection order (`ray`). |
| `--n-rays <count>` | `10000` | Number of rays (`ray`). |
| `--scattering <value>` | `0.1` | Scattering coefficient, 0–1 (`ray`). |
| `--air-absorption <state>` | `on` | `on` or `off`. |
| `--temperature <celsius>` | `20.0` | Air temperature in Celsius (`-40` to `60`). |
| `--humidity <percent>` | `50.0` | Relative humidity in percent (`1` to `100`). |
| `--receiver <model>` | `binaural` | Receiver model: `binaural` or `omni`. |
| `--mesh-simplification <state>` | `on` | Decimate meshes above 500 triangles: `on` or `off`. |
| `--seed <n>` | *(random)* | Non-negative integer seed for reproducible ray tracing. |
| `--dg-poly-order <order>` | `3` | DG polynomial order (`dg2d`/`dg3d`, 1–6). |
| `--dg-max-frequency <hz>` | `1000` | Highest frequency resolved by DG (`dg2d`/`dg3d`). |
| `--sample-rate <hz>` | `44100` | Output sample rate. |
| `--list-surfaces <mesh>` | *(none)* | Print a mesh's surfaces (index, OBJ material, triangle count, area) as JSON and exit. |

Progress is printed to stdout, followed by `Output: <dir>` on success. Errors go to stderr with exit code `1`.

Output files:

- `<listener>_from_<source>.wav`: each source as heard at each listener (stereo for `ray`, mono for DG).
- `<listener>_mixed.wav`: all sources mixed at each listener (`ray` only).
- `metrics.json`, `metrics.csv`, `summary.json`: per-pair acoustic metrics such as T20, T30 and SPL (`ray` only).
- `scene.json`: the source and listener layout that was rendered.

DG methods are much slower than `ray` and their cost grows quickly with `--dg-max-frequency` and `--dg-poly-order`. Start low (for example `--dg-poly-order 2 --dg-max-frequency 200`) and use a Release build.

## Releasing

Pushing a `v*` tag (e.g. `v1.1.0`) makes CI build, test and package Windows, macOS and Linux, then publish them to a GitHub release.

For local packaging, these scripts create a clean, upload-ready archive in `dist/` containing the app plus `materials/`.

### Windows

```bash
$ ./release_windows.sh
```

Optional clean rebuild:

```bash
$ ./release_windows.sh --fresh
```

### macOS

```bash
$ ./release_macos.sh
```

Optional clean rebuild:

```bash
$ ./release_macos.sh --fresh
```

<!------------------------------------------------------------------->

## Controls

Check [`INSTRUCTIONS.md`](INSTRUCTIONS.md) or the [online user guide](https://seicheacoustics.github.io/docs.html) for details on how to use the application.

<!------------------------------------------------------------------->

## Credits

- Big thanks to [Robin Scheibler](https://www.robinscheibler.org), [Zackery Belanger](https://empac.rpi.edu/program/people/researchers/zackery-belanger), [Mohamed Boubekri](https://arch.illinois.edu/people/profiles/mohamed-boubekri), and [Paris Smaragdis](https://www.mit.edu/~paris) for providing initial feedback and collaborating with us.

<!------------------------------------------------------------------->


