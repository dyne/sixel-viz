# Build from source

Use a release archive for the shortest route to a working `si`. Build from source to change the program or test it against your own libraries. [Install a release](./)

## Build with CMake

Start with a C++20 toolchain, CMake 3.20 or newer, pkg-config, FFmpeg development libraries, libsixel, and libmagic with its matching `magic.mgc` database. From a checkout of sixel-viz, configure, compile and run the tests:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure --no-tests=error
cmake --install build --config Release --prefix stage
```

When your libsixel or libmagic installation lives outside the standard search paths, pass `-DLibSixel_ROOT=/path/to/prefix` or `-DLibMagic_ROOT=/path/to/prefix` to the configure command. Use `-DLibMagic_DATABASE=/path/to/magic.mgc` if the database lives separately. For distro packages, SDK setup and shared-library paths, follow the project recipe for your platform. [Native build instructions](https://github.com/dyne/sixel-viz#build-and-test-locally)

## Reproduce a release build

Linux releases use the Dyne musl SDK to produce static binaries for four architectures. The build recipe compiles libsixel and links against FFmpeg from the SDK. macOS and Windows archives bundle their runtime libraries alongside the executable. The release workflow records the toolchain and build steps for each target. [Release workflow](https://github.com/dyne/sixel-viz/blob/main/.github/workflows/release.yml) · [Static Linux build instructions](https://github.com/dyne/sixel-viz#build-the-static-linux-release)
