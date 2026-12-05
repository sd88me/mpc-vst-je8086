# Archive order is shared by the SDK, legacy wrapper and native host tests.
engine_libraries=(
  libje8086_dsp.a jeLib/libjeLib.a h8300h/libh8300h.a
  rLib/librLib.a esp/libesp.a hardwareLib/libhardwareLib.a mc68k/lib68kEmu.a
  synthLib/libsynthLib.a baseLib/libbaseLib.a libresample/libresample.a
  dsp56kBase/libdsp56kBase.a asmjit/libasmjit.a vtuneSdk/libvtuneSdk.a
)

engine_library_paths() {
  local base="$1" library
  engine_paths=()
  for library in "${engine_libraries[@]}"; do
    engine_paths+=("$base/$library")
  done
}
