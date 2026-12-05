#include "custom_chips/esp/esp_runtime.h"

#include <cstdio>
#include <cstdlib>

int main() {
    esp::EramRuntime<19> eram;
    constexpr auto address = eram.size - 1;
    const auto* raw = eram.memory.get();
    const auto* packed = eram.packed.get();
    if (raw[address] != 0 || packed[address] != 0) {
        std::fputs("new ERAM is not zeroed\n", stderr);
        return EXIT_FAILURE;
    }

    eram.setCompression(false);
    eram.memory[address] = 0x2a0000;
    eram.setCompression(true);
    if (packed[address] != esp::packEram(raw[address])) {
        std::fputs("re-entering compressed mode did not rebuild the shadow\n", stderr);
        return EXIT_FAILURE;
    }

    eram.reset();
    if (eram.memory.get() != raw || eram.packed.get() != packed ||
        raw[address] != 0 || packed[address] != 0) {
        std::fputs("reset did not zero ERAM at its original addresses\n", stderr);
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
