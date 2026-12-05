#include "cpu/h8300h/machine.hpp"

#include <cstdio>
#include <cstdlib>

#ifdef __linux__
#include <cerrno>
#include <sys/mman.h>
#include <unistd.h>
#endif

#define CHECK(expr) do { \
    if (!(expr)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); return EXIT_FAILURE; } \
} while (false)

struct ReadDevice final : emu::Device {
    uint8_t read8(uint32_t) override { return 0x5a; }
    void write8(uint32_t, uint8_t) override {}
};

int main() {
    constexpr unsigned ram = 0x200000;
    constexpr unsigned rom = 0x4000;
    constexpr unsigned unmapped = 0x900000;
#ifdef __linux__
    const auto pageSize = sysconf(_SC_PAGESIZE);
    CHECK(pageSize > 0);
    void* memory = nullptr;
#endif
    {
        ReadDevice device;
        h8300h::Machine first, second;
        auto& bus = first.bus();
        const auto size = bus.size();
        CHECK(size == 1u << 24);
        CHECK(bus.fetch8(unmapped) == 0xff && bus.read16(unmapped) == 0xffff);
        CHECK(bus.read16(0xffff0e) == 0xffff); // RAM tail shares the register line.
        bus.write16(0xffff0e, 0x1234);
        CHECK(bus.read16(0xffff0e) == 0x1234 && bus.fetch8(0xffff0f) == 0x34);

        constexpr uint8_t bytes[] = {0x13, 0x37};
        bus.load(rom, bytes, sizeof bytes);
        first.map_rom(rom, 0x1000);
        CHECK(bus.read16(rom) == 0x1337 && bus.fetch8(rom + 2) == 0xff);
        bus.write8(rom, 0);
        CHECK(bus.read8(rom) == 0x13);
        bus.unmap(rom, 0x1000);
        CHECK(bus.read16(rom) == 0xffff);
        first.map_rom(rom, 0x1000);
        CHECK(bus.read16(rom) == 0x1337);

        first.map_ram(ram, 0x40000);
        second.map_ram(ram, 0x40000);
        CHECK(bus.read32(ram + 127) == 0);
        bus.write32(ram + 127, 0x11223344);
        CHECK(bus.read32(ram + 127) == 0x11223344);
        CHECK(second.bus().read32(ram + 127) == 0);
        CHECK(bus.fetch8(0x1000000 + rom) == 0x13);

        // Overlay two lines spanning a page boundary, then restore each one.
        constexpr unsigned boundary = ram + 4096;
        constexpr unsigned line = h8300h::Bus::kLineSize;
        const auto before = bus.save_line(boundary - line);
        const auto after = bus.save_line(boundary);
        bus.map_device(boundary - line, 2 * line, &device);
        CHECK(bus.read16(boundary - 1) == 0x5a5a);
        CHECK(bus.read8(boundary - line - 1) == 0 && bus.read8(boundary + line) == 0);
        bus.restore_line(boundary - line, before);
        CHECK(bus.read16(boundary - 1) == 0x005a);
        bus.restore_line(boundary, after);
        CHECK(bus.read16(boundary - 1) == 0);

        // Replacing a whole page discards its mixed mappings without affecting its neighbor.
        bus.map_device(boundary - line, 2 * line, &device);
        bus.unmap(boundary, 4096);
        CHECK(bus.read16(boundary - 1) == 0x5aff);
        bus.map_ram(boundary, 4096);
        CHECK(bus.read16(boundary - 1) == 0x5a00);
#ifdef __linux__
        memory = bus.mem();
        std::vector<unsigned char> resident(size / static_cast<size_t>(pageSize));
        CHECK(mincore(memory, size, resident.data()) == 0);
        size_t committed = 0;
        for (auto page : resident) committed += (page & 1);
        CHECK(committed * static_cast<size_t>(pageSize) <= 1024 * 1024);
#endif
    }
#ifdef __linux__
    unsigned char resident;
    CHECK(mincore(memory, static_cast<size_t>(pageSize), &resident) == -1 && errno == ENOMEM);
#endif
    return EXIT_SUCCESS;
}
