# Video Processing Tool

Desktop video editor built with C, Dear ImGui, GLFW, miniaudio and FFmpeg.
The editor supports preview, trimming, cropping, rotation, audio controls,
conversion, repair and batch exports.

## Build on Windows

Use CMake 3.16 or newer, Ninja and a MinGW-w64 POSIX toolchain. Install
compatible GLFW and FFmpeg development packages separately. The FFmpeg
executor targets the modern libav API and was tested with libavcodec 63,
libavformat 63 and libavutil 61. Use a build with the encoders you need,
including libx264 for the default video encoder. The architecture and
toolchain must match the application.

```powershell
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ -DFFMPEG_ROOT=C:/path/to/ffmpeg -DGLFW_ROOT=C:/path/to/glfw
cmake --build build
ctest --test-dir build --output-on-failure
```

Put the matching FFmpeg runtime DLLs on PATH when running the application.
If GLFW is dynamically linked, its DLL must also be on PATH. CMake can
also find development packages through CMAKE_PREFIX_PATH.

To enable export integration tests, configure with `-DVPT_EXPORT_TESTS=ON`.
These tests require an ffmpeg executable with lavfi and libx264 support.
The NVENC test exercises CPU fallback when no compatible GPU is available.

Third-party source headers and the cimgui/ImGui sources needed by the UI
are included under `src`. Runtime DLLs, executables, archives, generated
build directories and distribution packages are supplied by the builder.
