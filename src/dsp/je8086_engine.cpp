/* JE-8086 for MPC: gearmulator's Roland JP-8000 emulation (H8/3002 and four ESP voice ASICs) as an
 * mpc-vst-plugins engine (wrapper/engine.h). GPL-3.0.
 *
 * One emulator thread per instance runs jeLib::Device through gearmulator's synthLib::Plugin (which resamples the JP-8000's
 * 88.2 kHz to 44.1 kHz), fills a ring of int16 stereo, and render() only drains it. Everything the host does reaches
 * the firmware as MIDI or Roland DT1 sysex queued from the host's
 * thread: notes on the remote control channel (the panel keyboard path: arpeggiator, key mode), parameters as DT1s into the temp
 * performance, presets as their DT1s re-addressed from the user area to the temp area (what gearmulator's editor does).
 * The parameter table (address, range) is schwung-je8086's (src/dsp/jp8000_params.h); its bank reader is jp8000_banks.h.
 *
 * ROM: <data_dir>/roms/ (scanned by jeLib::RomLoader: the eight JP-8000 OS update .mid files, or a full ROM .bin). None ships.
 * User banks: <data_dir>/banks/ (.syx .mid .pat .pfm .j8k). */
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <exception>
#include <linux/futex.h>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

extern "C" {
#include "engine.h"
}

#include "baseLib/sha256.h"
#include "synthLib/device.h"
#include "synthLib/midiTypes.h"
#include "synthLib/plugin.h"
#include "synthLib/romLoader.h"
#include "jeLib/device.h"
#include "jeLib/je8086.h"
#include "jeLib/rom.h"
#include "jeLib/romloader.h"
#include "jeLib/state.h"

#include "jp8000_banks.h"
#include "jp8000_params.h"
#include "je8086_ui.h"
#include "fast_cores.h"   // copied from mpc-vst-plugins wrapper/fast_cores.h (2026-11-03)

namespace {

constexpr int kRate = 44100, kBlock = 128;
static_assert(sizeof(std::atomic<int>) == sizeof(int) && std::atomic<int>::is_always_lock_free,
              "Audio wakeups require a Linux futex word");
constexpr int kRingFrames = 16384;              // power of two
constexpr int kTargetFill = 1536;               // frames the emulator thread keeps queued (~35 ms)
constexpr int kOfflineReserve = 4 * kBlock;     // keep audio queued for the first live callback after a bounce
constexpr int kBoostFill = 2688;                // ~60 ms, for 400 ms after a sound load, SysEx or program change
constexpr long long kParkAfterMs = 20;           // park only after several normal host callback periods
constexpr int kRemoteCh = 2;                    // MIDI channel 3: the panel keyboard path (arp, key mode); see child_boot_force_system in schwung
constexpr uint32_t ADDR_TEMP = 0x01000000u;
constexpr uint32_t T_COMMON = 0x0000u, T_PART_UP = 0x1000u, T_PART_LO = 0x1100u, T_PATCH_UP = 0x4000u, T_PATCH_LO = 0x4200u;
constexpr int COMMON_LEN = 36, PART_LEN = 7, PATCH_LEN = 239;
enum { IMG_COMMON = 1, IMG_PART_UP = 2, IMG_PART_LO = 4, IMG_PATCH_UP = 8, IMG_PATCH_LO = 16, IMG_ALL = 31 };

FILE *g_log = nullptr;
std::mutex g_log_users_mutex;
unsigned g_log_users = 0;

class LogUser {
public:
    LogUser() {
        std::lock_guard<std::mutex> lock(g_log_users_mutex);
        if (g_log_users++ != 0) return;
        const char *path = getenv("JE_LOG");
        g_log = fopen(path ? path : "/tmp/je8086.log", "a");
    }

    ~LogUser() {
        std::lock_guard<std::mutex> lock(g_log_users_mutex);
        if (--g_log_users != 0 || !g_log) return;
        fclose(g_log);
        g_log = nullptr;
    }

    LogUser(const LogUser &) = delete;
    LogUser &operator=(const LogUser &) = delete;
};

void xlog(const char *fmt, ...) {
    if (!g_log) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}

/* CPU ticks of this process's threads, excluding the host's: polled every ~2 s for the STATS readout */
long emu_thread_ticks(const std::vector<long> &exclude) {
    long total = 0;
    DIR *d = opendir("/proc/self/task");
    if (!d) return 0;
    while (struct dirent *e = readdir(d)) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char path[64], line[512];
        snprintf(path, sizeof path, "/proc/self/task/%s/comm", e->d_name);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        const bool ours = fgets(line, sizeof line, f) && (strncmp(line, "JE", 2) == 0 || strncmp(line, "je", 2) == 0);
        fclose(f);
        if (!ours) continue;
        (void)exclude;
        snprintf(path, sizeof path, "/proc/self/task/%s/stat", e->d_name);
        f = fopen(path, "r");
        if (!f) continue;
        if (fgets(line, sizeof line, f)) {
            const char *q = strrchr(line, ')');
            unsigned long ut = 0, st = 0;
            if (q && sscanf(q + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", &ut, &st) == 2) total += (long)(ut + st);
        }
        fclose(f);
    }
    closedir(d);
    return total;
}

using Msg = std::vector<uint8_t>;

Msg dt1(uint32_t addr, const uint8_t *data, int n) {
    Msg m(jpbank::DT1_HEAD, jpbank::DT1_HEAD + 6);
    m.push_back((addr >> 24) & 0x7f); m.push_back((addr >> 16) & 0x7f); m.push_back((addr >> 8) & 0x7f); m.push_back(addr & 0x7f);
    m.insert(m.end(), data, data + n);
    m.push_back(jpbank::checksum(&m[6], 4 + n));
    m.push_back(0xf7);
    return m;
}

enum CmdType : uint8_t { C_MIDI, C_SYSEX, C_LOAD, C_PANIC, C_INIT, C_LOADIMG };
long long mono_ms();

struct Cmd {
    CmdType type = C_MIDI;
    uint8_t m[3] = {0, 0, 0};
    int a = 0, b = 0, c = 0;
    std::vector<Msg> sx;
};

struct Image {                  // the temp performance, linear bytes
    uint8_t common[COMMON_LEN] = {};
    uint8_t part[2][PART_LEN] = {};
    uint8_t patch[2][PATCH_LEN] = {};
};

// One waiter and one or more signallers. Both sides exchange on the same word:
// a signal before arming publishes progress to the recheck, and a signal after
// arming clears the word even if the waiter has yet to enter the kernel.
struct AudioWake {
    std::atomic<int> armed{0};

    void arm() { armed.exchange(1, std::memory_order_acq_rel); }
    void wait(const timespec *timeout = nullptr) {
        syscall(SYS_futex, &armed, FUTEX_WAIT_PRIVATE, 1, timeout, nullptr, 0);
    }
    void signal() {
        if (armed.exchange(0, std::memory_order_acq_rel))
            syscall(SYS_futex, &armed, FUTEX_WAKE_PRIVATE, 1, nullptr, nullptr, 0);
    }
    void disarm() { armed.exchange(0, std::memory_order_acq_rel); }
};

struct BankCatalog {
    std::string dir;
    baseLib::SHA256 rom;
    std::vector<jpbank::BankFile> files;
    std::vector<jpbank::Bank> banks;
};

struct Inst {
    // The emulation thread is joined before the instance releases its log.
    LogUser log_user;
    std::string dir;
    std::thread th;
    std::atomic<bool> stop{false}, ready{false}, failed{false};

    std::vector<int16_t> ring = std::vector<int16_t>(kRingFrames * 2);
    std::atomic<uint32_t> wr{0}, rd{0};
    AudioWake offlineWake, producerWake;
    std::atomic<uint32_t> underruns{0};
    std::atomic<uint32_t> ring_min{0xffffffffu};   // lowest fill render() saw since the last 5 s report
    std::atomic<uint32_t> burst_max{0};            // largest host read since then
    std::atomic<int> emu_cpu{0};

    std::mutex qm;
    std::vector<Cmd> q;

    /* UI side */
    std::atomic<int> bank{0}, preset{0}, page{0}, bank_page{0}, gain{100}, part{2};   // part: 0 UPPER, 1 LOWER, 2 BOTH (the default: edits reach both parts)
    std::atomic<int> next_midi_bank{-1};
    /* the host's transport (HAS_SONG_POS, as Vavra): the arpeggiator, delay / chorus / LFO sync follow MPC's tempo through
     * gearmulator's MIDI clock (the system's MIDI SYNC is on) */
    std::atomic<double> host_bpm{0.0}, host_ppq{-1.0};
    std::atomic<bool> host_playing{false};
    std::atomic<uint32_t> load_gen{0};                      // bumped by every sound load: a favourite stays "current" until the next one
    /* favourites (MPC's native program list, vst.json "programs": favourite): whole temp performances, from any bank, in <dir>/favourites.dat */
    std::mutex fm;
    int fav_count = 0, fav_current = -1;
    uint32_t fav_stamp = 0;
    char fav_name[64][24] = {};
    Image fav_img[64];
    Image fav_pending; std::string fav_pending_name; bool fav_has_pending = false;   // taken by "fav_begin" (the naming keyboard), saved by "fav_save_as"
    std::atomic<uint32_t> fav_gen{0};                       // bumped by every change to the list (add, rename, delete, load)
    std::atomic<long long> fav_list_ms{-100000};             // when MPC last asked for a favourite's name (its PRESET menu is open or being listed)
    std::mutex stm;
    char stats_cache[96] = "";
    int stats_cpu = -1;
    std::atomic<uint32_t> rev{1};
    std::mutex sm;              // everything below
    char status[96] = "Starting...";
    char rom_name[96] = "";
    std::shared_ptr<const BankCatalog> catalog;
    std::string cur_name;
    Image img;
    int img_valid = 0;

    const std::vector<jpbank::Bank>& banks() const {
        static const std::vector<jpbank::Bank> empty;
        return catalog ? catalog->banks : empty;
    }

    void bump() { rev.fetch_add(1, std::memory_order_relaxed); }
    void set_status(const char *s) {
        { std::lock_guard<std::mutex> l(sm); snprintf(status, sizeof status, "%s", s); }
        bump();
    }
    void push(Cmd &&c) { std::lock_guard<std::mutex> l(qm); if (q.size() < 4096) q.push_back(std::move(c)); }
};

/* ---- the image: where a parameter lives, and DT1 replies coming back into it */

uint8_t *img_slot(Image &im, int area, int part, uint32_t *block, int *bit, int *cap) {
    switch (area) {
    case JP_AREA_PATCH: *block = part ? T_PATCH_LO : T_PATCH_UP; *bit = part ? IMG_PATCH_LO : IMG_PATCH_UP; *cap = PATCH_LEN; return im.patch[part ? 1 : 0];
    case JP_AREA_PART_UP: *block = T_PART_UP; *bit = IMG_PART_UP; *cap = PART_LEN; return im.part[0];
    case JP_AREA_PART_LO: *block = T_PART_LO; *bit = IMG_PART_LO; *cap = PART_LEN; return im.part[1];
    case JP_AREA_COMMON: *block = T_COMMON; *bit = IMG_COMMON; *cap = COMMON_LEN; return im.common;
    default: return nullptr;
    }
}

/* One DT1 from the firmware (a reply to the temp request) into the image. Returns the image bit it completed, 0 otherwise. */
int image_from_dt1(Inst *in, const Msg &m) {
    if (m.size() < 12 || memcmp(m.data(), jpbank::DT1_HEAD, 6) != 0 || m.back() != 0xf7) return 0;
    const uint32_t addr = ((uint32_t)m[6] << 24) | ((uint32_t)m[7] << 16) | ((uint32_t)m[8] << 8) | m[9];
    if ((addr >> 24) != 0x01) return 0;
    const uint32_t local = addr & 0xffff, blk = local & 0xff00;
    int area, part = 0;
    uint32_t base;
    if (blk == T_COMMON) { area = JP_AREA_COMMON; base = T_COMMON; }
    else if (blk == T_PART_UP) { area = JP_AREA_PART_UP; base = T_PART_UP; }
    else if (blk == T_PART_LO) { area = JP_AREA_PART_LO; base = T_PART_LO; }
    else if ((local & 0xfe00) == T_PATCH_UP) { area = JP_AREA_PATCH; base = T_PATCH_UP; }
    else if ((local & 0xfe00) == T_PATCH_LO) { area = JP_AREA_PATCH; base = T_PATCH_LO; part = 1; }
    else return 0;
    std::lock_guard<std::mutex> l(in->sm);
    uint32_t b; int bit, cap;
    uint8_t *dst = img_slot(in->img, area, part, &b, &bit, &cap);
    const uint32_t lin = jpbank::packed_to_linear(local - base);
    const int n = (int)m.size() - 12;
    if (lin >= (uint32_t)cap) return 0;
    const int copy = std::min<int>(n, cap - (int)lin);
    memcpy(dst + lin, &m[10], copy);
    if (lin + copy >= (uint32_t)cap) {
        in->img_valid |= bit;
        if (area == JP_AREA_PATCH && part == 0) {
            char nm[17];
            for (int i = 0; i < 16; i++) nm[i] = (char)(dst[i] >= 32 && dst[i] < 127 ? dst[i] : ' ');
            nm[16] = 0;
            for (int i = 15; i >= 0 && nm[i] == ' '; i--) nm[i] = 0;
            in->cur_name = nm;
        }
        return bit;
    }
    return 0;
}

/* The whole temp performance as five DT1s, from the image (state restore) */
std::vector<Msg> image_dt1s(const Image &im) {
    std::vector<Msg> out;
    auto add = [&](uint32_t blk, const uint8_t *d, int n) {
        for (int o = 0; o < n; o += 128) out.push_back(dt1(ADDR_TEMP | blk | jpbank::linear_to_packed(o), d + o, std::min(128, n - o)));
    };
    add(T_COMMON, im.common, COMMON_LEN);
    add(T_PART_UP, im.part[0], PART_LEN);
    add(T_PART_LO, im.part[1], PART_LEN);
    add(T_PATCH_UP, im.patch[0], PATCH_LEN);
    add(T_PATCH_LO, im.patch[1], PATCH_LEN);
    return out;
}

synthLib::SMidiEvent sysex(const Msg &m) {
    synthLib::SMidiEvent e(synthLib::MidiEventSource::Host);
    e.sysex.assign(m.begin(), m.end());
    return e;
}

cpu_set_t tune_thread(const char *name) {
    pthread_setname_np(pthread_self(), name);
    cpu_set_t background{};
    cpu_set_t allowed{};
    const bool haveAffinity = sched_getaffinity(0, sizeof(allowed), &allowed) == 0;
    // Keep the emulator on fast cores. Leave the other allowed cores
    // available for the ESP compilers. JE_NOPIN=1 turns off the split.
    if (!getenv("JE_NOPIN") && fastcores::pin_this_thread()) {
        cpu_set_t producer{};
        if (haveAffinity && sched_getaffinity(0, sizeof(producer), &producer) == 0) {
            background = allowed;
            for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu)
                if (CPU_ISSET(cpu, &producer)) CPU_CLR(cpu, &background);
        }
        // The producer refills the ring ahead of ordinary host work.
        // MPC's audio thread runs at priority 20.
        sched_param priority{};
        priority.sched_priority = 8;
        const int error = pthread_setschedparam(pthread_self(), SCHED_RR, &priority);
        if (error) xlog("[sched] SCHED_RR unavailable: %s", strerror(error));
    }
    int nice_val = 0;
    if (const char *e = getenv("JE_NICE")) nice_val = atoi(e);
    if (nice_val) setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), nice_val);
    return background;
}

/* ---- banks: the ROM's own (2 x 64 patches, 64 performances on a keyboard ROM) and the files in banks/ */
std::vector<jpbank::Bank> build_banks(const jeLib::Rom &rom, const std::string& dir,
                                     const std::vector<jpbank::BankFile>& files) {
    std::vector<std::vector<jeLib::Rom::Preset>> factory;
    rom.getPresets(factory);
    std::vector<jpbank::Bank> out;
    int perf_no = 0;
    for (size_t b = 0; b < factory.size(); b++) {
        const bool is_perf = b >= 2;
        jpbank::Bank bank;
        bank.is_perf = is_perf;
        bank.name = is_perf ? (factory.size() > 3 ? "PERF " + std::to_string(++perf_no) : std::string("PERFORMANCES")) : std::string("PATCH ") + (char)('A' + b);
        for (const auto &p : factory[b]) {
            jpbank::Preset pr;
            for (const auto &s : p) {
                Msg m(s.begin(), s.end());
                if (!jpbank::is_dt1(m)) continue;
                const uint32_t local = jpbank::dt1_addr(m) & (is_perf ? 0xffffu : 0x1ffu);
                if (local == 0 && pr.name.empty()) pr.name = jpbank::name_from(&m);
                pr.msgs.push_back(std::move(m));
            }
            if (!pr.msgs.empty()) bank.presets.push_back(std::move(pr));
        }
        if (!bank.presets.empty()) out.push_back(std::move(bank));
    }
    std::vector<jpbank::Bank> user;
    int skipped = 0;
    jpbank::scan_files(dir, files, user, 23, &skipped);
    for (auto &b : user) {
        for (auto &c : b.name) c = (char)toupper((unsigned char)c);
        if (b.presets.size() > 128) b.presets.resize(128);
        out.push_back(std::move(b));
    }
    if (out.size() > 64) out.resize(64);
    xlog("[banks] %zu (ROM %zu, files %zu, skipped %d)", out.size(), factory.size(), user.size(), skipped);
    return out;
}

std::shared_ptr<const BankCatalog> load_catalog(const std::string& dir, const jeLib::Rom& rom) {
    static std::mutex mutex;
    static std::vector<std::weak_ptr<const BankCatalog>> catalogs;

    const baseLib::SHA256 digest(rom.getData());
    // Serialize catalog construction so simultaneous boots share one parse.
    std::lock_guard<std::mutex> lock(mutex);
    std::vector<jpbank::BankFile> files;
    jpbank::list_files(dir, files);
    std::erase_if(catalogs, [](const auto& entry) { return entry.expired(); });
    for (const auto& entry : catalogs) {
        auto catalog = entry.lock();
        if (catalog && catalog->dir == dir && catalog->rom == digest && catalog->files == files)
            return catalog;
    }

    auto banks = build_banks(rom, dir, files);
    std::vector<jpbank::BankFile> after;
    jpbank::list_files(dir, after);
    auto catalog = std::make_shared<const BankCatalog>(BankCatalog{dir, digest, std::move(files), std::move(banks)});
    // A copy in progress can be parsed as before, but it must not become a cache hit.
    if (catalog->files == after)
        catalogs.push_back(catalog);
    return catalog;
}

/* A preset's DT1s re-addressed to the temp performance (gearmulator's Controller::sendSingle): a patch into the edit part(s),
 * a performance as a whole */
std::vector<Msg> preset_dt1s(const jpbank::Bank &bank, const jpbank::Preset &p, int part) {
    std::vector<Msg> out;
    for (const auto &src : p.msgs) {
        Msg m = src;
        const uint32_t addr = jpbank::dt1_addr(m);
        if (bank.is_perf) {
            jpbank::dt1_set_addr(m, ADDR_TEMP | (addr & 0xffffu));
            out.push_back(m);
        } else {
            const uint32_t local = addr & 0x1ffu;
            if (part == 0 || part == 2) { jpbank::dt1_set_addr(m, ADDR_TEMP | T_PATCH_UP | local); out.push_back(m); }
            if (part == 1 || part == 2) { jpbank::dt1_set_addr(m, ADDR_TEMP | T_PATCH_LO | local); out.push_back(m); }
        }
    }
    return out;
}

/* System settings sent once at boot (schwung's child_boot_force_system, after gearmulator's editor): edit and program change
 * on, remote control channel 3 so notes take the panel keyboard path (arpeggiator, key mode), performance channel off. */
std::vector<Msg> boot_system() {
    using jeLib::State;
    using jeLib::SystemParameter;
    const std::pair<SystemParameter, int> set[] = {
        {SystemParameter::TxRxEditSwitch, 1}, {SystemParameter::TxRxEditMode, 1}, {SystemParameter::LocalSwitch, 1}, {SystemParameter::MidiSync, 1},
        {SystemParameter::KeyboardShift, 2}, {SystemParameter::TxRxProgramChangeSwitch, 0}, {SystemParameter::RemoteControlChannel, kRemoteCh},
        {SystemParameter::PerformanceControlChannel, 16}};
    std::vector<Msg> out;
    for (auto &p : set) { auto d = State::createParameterChange(p.first, p.second); out.emplace_back(d.begin(), d.end()); }
    return out;
}

Msg temp_request() {
    auto d = jeLib::State::createPerformanceRequest(jeLib::AddressArea::PerformanceTemp, jeLib::UserPerformanceArea::UserPerformance01);
    return Msg(d.begin(), d.end());
}

const jp_param_t *find_param(const char *key);
void write_param(Inst *in, const jp_param_t *q, int value);
int read_param(Inst *in, const jp_param_t *q, int *value);

void emu_main(Inst *in) {
    const auto background = tune_thread("JEhost");
    in->set_status("Looking for the JP-8000 ROM...");
    jeLib::Rom rom = jeLib::RomLoader::findROM(in->dir + "/roms");
    if (rom.getDeviceType() != jeLib::DeviceType::Keyboard) {
        in->set_status("No JP-8000 ROM in je8086/roms/ (8 OS .mid files)");
        in->failed = true;
        in->offlineWake.signal();
        return;
    }
    { std::lock_guard<std::mutex> l(in->sm); snprintf(in->rom_name, sizeof in->rom_name, "%s", rom.getName().c_str()); }
    xlog("[emu] ROM %s", rom.getName().c_str());
    std::unique_ptr<jeLib::Device> dev;
    std::unique_ptr<synthLib::Plugin> plugin;
    try {
        auto catalog = load_catalog(in->dir + "/banks", rom);
        { std::lock_guard<std::mutex> l(in->sm); in->catalog = std::move(catalog); }
        in->set_status("Booting the JP-8000...");
        synthLib::DeviceCreateParams p;
        p.romName = rom.getName();
        p.romData = std::move(rom).takeData();
        p.hostSamplerate = (float)kRate;
        p.homePath = in->dir;
        dev.reset(new jeLib::Device(p));
        dev->getJe8086().forEachEsp([&](auto& asic) { asic.setBackgroundAffinity(background); });
        plugin.reset(new synthLib::Plugin(dev.get(), [](synthLib::Device *d) { return d; }));
        // The MPC producer already runs ahead. Render the board on that producer
        // and keep the original resampling mode and buffering.
        plugin->setLatencyBlocks(0);
        plugin->setResamplerMode(synthLib::Resampler::Mode::Legacy);
        plugin->setHostSamplerate((float)kRate, 0.0f);
        plugin->setBlockSize(kBlock);
    } catch (const std::exception &e) {
        char b[96];
        snprintf(b, sizeof b, "JP-8000 start failed: %.60s", e.what());
        in->set_status(b);
        in->failed = true;
        in->offlineWake.signal();
        xlog("[emu] %s", b);
        return;
    }
    xlog("[emu] Gearmulator 2.2.28 device created");

    /* This adapter loads the keyboard ROM, which has no audio inputs. */
    static_assert(kBlock * 2 <= 512, "buffers");
    float outl[512], outr[512];
    synthLib::TAudioInputs inputs = {};
    synthLib::TAudioOutputs outputs = {};
    outputs[0] = outl;
    outputs[1] = outr;
    std::vector<synthLib::SMidiEvent> midiOut;
    int temp_rx = 0;                // image bits that arrived since the last temp request
    int temp_wait = -1;             // blocks since the temp request, -1 = none in flight
    long last_ticks = 0;
    auto last_t = std::chrono::steady_clock::now();
    uint32_t block_no = 0;
    jeLib::RenderProfile profile;
    const bool profiling = std::getenv("JE_PROFILE") && jeLib::RenderProfile::threadCpuNanoseconds() != 0;
    std::array<std::array<uint64_t, 6>, jeLib::devices::RackAsics::Count> lastAsicCounters{};
    const auto reportAsics = [&](const char* phase) {
        size_t index = 0;
        dev->getJe8086().forEachEsp([&](const auto& asic) {
            const auto& s = asic.statistics();
            auto& previous = lastAsicCounters[index];
            std::fprintf(stderr,
                "JE_PROFILE_ESP instance=%p phase=%s asic=%zu sampled_ms=%.3f native=%llu interpreted=%llu compile_requests=%llu adopted=%llu failed=%llu shared=%llu\n",
                static_cast<void*>(in), phase, index, static_cast<double>(profile.asicNanoseconds[index]) / 1e6,
                static_cast<unsigned long long>(s.native - previous[0]),
                static_cast<unsigned long long>(s.interpreted - previous[1]),
                static_cast<unsigned long long>(s.compiles - previous[2]),
                static_cast<unsigned long long>(s.adopted - previous[3]),
                static_cast<unsigned long long>(s.failed - previous[4]),
                static_cast<unsigned long long>(s.shared - previous[5]));
            previous = {s.native, s.interpreted, s.compiles, s.adopted, s.failed, s.shared};
            ++index;
        });
    };
    uint64_t pluginNanoseconds = 0;
    unsigned profileBlocks = 0;
    const auto reportProfile = [&] {
        if (!profileBlocks) return;
        const auto ms = [](uint64_t ns) { return static_cast<double>(ns) / 1e6; };
        const auto bridge = pluginNanoseconds - std::min(pluginNanoseconds, profile.audioNanoseconds);
        std::fprintf(stderr,
            "JE_PROFILE instance=%p blocks=%u step_samples=%llu h8_est_ms=%.3f esp_est_ms=%.3f device_audio_ms=%.3f resampling_and_host_ms=%.3f plugin_ms=%.3f\n",
            static_cast<void*>(in), profileBlocks, static_cast<unsigned long long>(profile.sampledSteps),
            ms(profile.h8Nanoseconds * jeLib::RenderProfile::StepSampleInterval),
            ms(profile.espNanoseconds * jeLib::RenderProfile::StepSampleInterval),
            ms(profile.audioNanoseconds), ms(bridge), ms(pluginNanoseconds));
        reportAsics("playback");
        profile = {};
        pluginNanoseconds = 0;
        profileBlocks = 0;
    };

    auto send = [&](const Msg &m) { plugin->addMidiEvent(sysex(m)); };
    auto request_temp = [&] { temp_rx = 0; temp_wait = 0; send(temp_request()); };

    long long boost_until = 0;      // run further ahead while a sound load settles (EMULATOR_PORTS.md section 3)
    bool booted = false;            // host commands wait in the queue until the firmware is up (a restored state included)
    auto produce = [&](bool to_ring) {
        std::vector<Cmd> cmds;
        if (booted) { std::lock_guard<std::mutex> l(in->qm); cmds.swap(in->q); }
        for (auto &c : cmds)
            if (c.type != C_MIDI || (c.m[0] & 0xf0) == 0xc0) { boost_until = mono_ms() + 400; break; }
        bool reread = false;
        for (auto &c : cmds) {
            switch (c.type) {
            case C_MIDI:
                plugin->addMidiEvent(synthLib::SMidiEvent(synthLib::MidiEventSource::Host, c.m[0], c.m[1], c.m[2]));
                break;
            case C_SYSEX:
                for (auto &m : c.sx) send(m);
                break;
            case C_LOAD: {
                std::vector<Msg> sx;
                std::string nm;
                {
                    std::lock_guard<std::mutex> l(in->sm);
                    if (c.a >= 0 && c.a < (int)in->banks().size() && c.b >= 0 && c.b < (int)in->banks()[c.a].presets.size()) {
                        sx = preset_dt1s(in->banks()[c.a], in->banks()[c.a].presets[c.b], c.c);
                        nm = in->banks()[c.a].presets[c.b].name;
                    }
                }
                xlog("[sound] load %d/%d \"%s\" part %d (%zu DT1s)", c.a, c.b, nm.c_str(), c.c, sx.size());
                for (auto &m : sx) send(m);
                if (!sx.empty()) reread = true;
                break;
            }
            case C_LOADIMG:
                for (auto &m : c.sx) send(m);
                reread = true;
                break;
            case C_PANIC:
                for (uint8_t ch = 0; ch < 16; ch++) {
                    plugin->addMidiEvent(synthLib::SMidiEvent(synthLib::MidiEventSource::Host, (uint8_t)(0xb0 | ch), 123, 0));
                    plugin->addMidiEvent(synthLib::SMidiEvent(synthLib::MidiEventSource::Host, (uint8_t)(0xb0 | ch), 120, 0));
                }
                {   // PANIC also lets go of a latched arpeggio (ARP HOLD off): a held arp keeps playing after all notes off
                    const uint8_t off = 0;
                    send(dt1(ADDR_TEMP | T_COMMON | jpbank::linear_to_packed(0x1B), &off, 1));
                    reread = true;
                }
                break;
            case C_INIT:
                break;
            }
        }
        {   // MPC's tempo into the performance TEMPO (20..250), so the readout and a stopped transport follow it too
            static thread_local int sent_bpm = -1;
            const double hb = in->host_bpm.load();
            const int b = hb > 0 ? std::min(250, std::max(20, (int)std::lround(hb))) : -1;
            if (b > 0 && b != sent_bpm && in->ready) {
                sent_bpm = b;
                if (const jp_param_t *q = find_param("tempo")) {
                    int cur = -1;
                    if (read_param(in, q, &cur) != 0 || cur != b) write_param(in, q, b);
                }
            }
        }
        if (reread) request_temp();
        if (temp_wait >= 0 && ++temp_wait > 2000) { xlog("[temp] no full reply (0x%x), asking again", temp_rx); request_temp(); }

        {
            /* MPC's position, moved forward by what the ring holds: this block is heard that much later */
            const double bpm = in->host_bpm.load(), ppq = in->host_ppq.load();
            const uint32_t ahead = in->wr.load(std::memory_order_relaxed) - in->rd.load(std::memory_order_relaxed);
            const bool sync = bpm > 0.0 && ppq >= 0.0 && in->ready;
            const double my_ppq = sync ? ppq + ahead * bpm / 60.0 / kRate : 0.0;
            const auto start = profiling && to_ring ? jeLib::RenderProfile::threadCpuNanoseconds() : 0;
            plugin->process(inputs, outputs, kBlock, sync ? (float)bpm : 0.0f, my_ppq,
                            sync && in->host_playing.load(), sync);
            if (start) {
                const auto end = jeLib::RenderProfile::threadCpuNanoseconds();
                if (end >= start) {
                    pluginNanoseconds += end - start;
                    ++profileBlocks;
                }
            }
        }
        block_no++;

        midiOut.clear();
        plugin->getMidiOut(midiOut);
        bool changed = false;
        for (auto &e : midiOut) {
            if (e.sysex.empty()) continue;
            const int bit = image_from_dt1(in, Msg(e.sysex.begin(), e.sysex.end()));
            if (bit) { temp_rx |= bit; changed = true; }
        }
        if (temp_wait >= 0 && (temp_rx & IMG_ALL) == IMG_ALL) temp_wait = -1;
        if (changed) in->bump();

        if (!to_ring) return;
        const float g = in->gain.load() / 100.0f * 32767.0f;
        uint32_t w = in->wr.load(std::memory_order_relaxed);
        for (int i = 0; i < kBlock; i++) {
            const float l = std::max(-32768.0f, std::min(32767.0f, outl[i] * g));
            const float r = std::max(-32768.0f, std::min(32767.0f, outr[i] * g));
            in->ring[(w & (kRingFrames - 1)) * 2] = (int16_t)l;
            in->ring[(w & (kRingFrames - 1)) * 2 + 1] = (int16_t)r;
            w++;
        }
        in->wr.store(w, std::memory_order_release);
        in->offlineWake.signal();
    };

    /* boot: run until the firmware answers the temp request (the panel is up), then the first sound */
    const auto t0 = std::chrono::steady_clock::now();
    for (auto &m : boot_system()) send(m);
    request_temp();
    int boot_blocks = 0;
    const int max_boot_blocks = 60 * kRate / kBlock;            // a minute of emulated time
    while (!in->stop && boot_blocks < max_boot_blocks) {
        produce(false);
        boot_blocks++;
        if ((temp_rx & IMG_ALL) == IMG_ALL) break;
        if (boot_blocks % 690 == 0) {
            char b[96];
            snprintf(b, sizeof b, "Booting the JP-8000... %ds", boot_blocks * kBlock / kRate);
            in->set_status(b);
            if (temp_wait < 0 || temp_wait > 300) request_temp();
        }
    }
    const double boot_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    xlog("[emu] boot: %d blocks emulated (%.1f s) in %.1f s wall, image 0x%x", boot_blocks, boot_blocks * (double)kBlock / kRate, boot_s, temp_rx);
    if ((temp_rx & IMG_ALL) != IMG_ALL) {
        in->set_status("The JP-8000 firmware did not answer");
        in->failed = true;
        in->offlineWake.signal();
        plugin.reset();
        dev.reset();
        return;
    }
    // single key mode, panel on both parts, unless a restored state (queued) sets a whole performance
    {
        bool have_state = false;
        { std::lock_guard<std::mutex> l(in->qm); for (auto &c : in->q) if (c.type == C_LOADIMG || c.type == C_LOAD) have_state = true; }
        booted = true;
        if (!have_state) {
            // a fresh instance: SINGLE, panel UPPER & LOWER (the device's 0x12: 0 UPPER, 1 LOWER, 2 both), arpeggiator off and not held (the ROM's temp performance may be DUAL with a latched arp)
            const uint8_t single = 0, both = 2, off = 0;
            send(dt1(ADDR_TEMP | T_COMMON | jpbank::linear_to_packed(0x10), &single, 1));
            send(dt1(ADDR_TEMP | T_COMMON | jpbank::linear_to_packed(0x12), &both, 1));
            send(dt1(ADDR_TEMP | T_COMMON | jpbank::linear_to_packed(0x17), &off, 1));
            send(dt1(ADDR_TEMP | T_COMMON | jpbank::linear_to_packed(0x1B), &off, 1));
            Cmd c; c.type = C_LOAD; c.a = in->bank.load(); c.b = in->preset.load(); c.c = 2;
            in->push(std::move(c));
        }
    }
    if (profiling) {
        reportAsics("boot");
        dev->getJe8086().setRenderProfile(&profile);
    }
    for (int i = 0; i < kTargetFill / kBlock + 2 && !in->stop; i++) produce(true);
    in->ready = true;
    in->offlineWake.signal();
    in->set_status("Ready - ROM loaded");
    xlog("[emu] ready");

    long long rep_ms = mono_ms(); long slow_us = 0; uint32_t rep_drops = in->underruns.load();
    uint32_t lastRead = in->rd.load(std::memory_order_acquire);
    long long lastDrainMs = rep_ms;
    const auto ringFull = [&](uint32_t read, long long now) {
        const uint32_t fill = in->wr.load(std::memory_order_relaxed) - read;
        const uint32_t target = now < boost_until ? kBoostFill : kTargetFill;
        return fill >= target || fill + kBlock > kRingFrames;
    };
    while (!in->stop) {
        static const bool bench = getenv("JE_BENCH") != nullptr;
        if (bench) { in->rd.store(in->wr.load()); }
        const uint32_t read = in->rd.load(std::memory_order_acquire);
        const auto now = mono_ms();
        if (read != lastRead) {
            lastRead = read;
            lastDrainMs = now;
        }
        if (!bench && ringFull(read, now)) {
            // Waking a real-time producer from every callback can preempt the
            // host. Keep refill polling while the host is consuming audio.
            if (now - lastDrainMs < kParkAfterMs) {
                std::this_thread::sleep_for(std::chrono::microseconds(500));
                continue;
            }
            in->producerWake.arm();
            if (!in->stop && in->rd.load(std::memory_order_acquire) == read)
                in->producerWake.wait();
            in->producerWake.disarm();
            continue;
        }
        const auto c0 = std::chrono::steady_clock::now();
        produce(true);
        const long us = (long)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - c0).count();
        if (us > slow_us) slow_us = us;
        if (mono_ms() - rep_ms >= 5000) {          // one line per 5 s into journalctl -u acvs (EMULATOR_PORTS.md section 4)
            const uint32_t d = in->underruns.load();
            const uint32_t rmin = in->ring_min.exchange(0xffffffffu), bmax = in->burst_max.exchange(0);
            if (d != rep_drops || getenv("JE_RINGLOG"))
                fprintf(stderr, "JE-8086: dropouts %u (+%u), ring min %u, host burst %u, slowest chunk %ld us, emu cpu %d%%\n",
                        d, d - rep_drops, rmin == 0xffffffffu ? 0 : rmin, bmax, slow_us, in->emu_cpu.load());
            rep_drops = d; slow_us = 0; rep_ms = mono_ms();
            reportProfile();
        }
        if ((block_no % 690) == 0) {
            const auto now = std::chrono::steady_clock::now();
            const long tk = emu_thread_ticks({});
            const double dt = std::chrono::duration<double>(now - last_t).count();
            if (dt > 0.1) in->emu_cpu = (int)((tk - last_ticks) / 100.0 / dt * 100.0);
            if (bench) xlog("[bench] %.2fx real time, emu cpu %d%%", 690.0 * kBlock / kRate / dt, in->emu_cpu.load());
            last_ticks = tk;
            last_t = now;
        }
    }
    reportProfile();
    dev->getJe8086().setRenderProfile(nullptr);
    xlog("[emu] stopping");
    plugin.reset();
    dev.reset();
}

/* ------------------------------------------------------------------ the engine interface */

const jp_param_t *find_param(const char *key) {
    for (int i = 0; i < JP_PARAM_COUNT; i++)
        if (!strcmp(jp_params[i].key, key)) return &jp_params[i];
    return nullptr;
}
const je_opts_t *find_opts(const char *key) {
    for (int i = 0; i < JE_NUM_OPTS; i++)
        if (!strcmp(je_opts[i].key, key)) return &je_opts[i];
    return nullptr;
}

long long mono_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void fav_load(Inst *in);

void *eng_create(const char *dir) {
    auto in = std::make_unique<Inst>();
    in->dir = dir ? dir : "";
    fav_load(in.get());
    in->th = std::thread(emu_main, in.get());
    return in.release();
}

void eng_destroy(void *p) {
    Inst *in = (Inst *)p;
    if (!in) return;
    in->stop = true;
    in->producerWake.signal();
    in->offlineWake.signal();
    if (in->th.joinable()) in->th.join();
    delete in;
}

int bank_count(Inst *in) { std::lock_guard<std::mutex> l(in->sm); return (int)in->banks().size(); }
int preset_count(Inst *in, int b) {
    std::lock_guard<std::mutex> l(in->sm);
    return b >= 0 && b < (int)in->banks().size() ? (int)in->banks()[b].presets.size() : 0;
}

void select_sound(Inst *in, int bank, int prog) {
    const int nb = bank_count(in);
    bank = nb > 0 ? clampi(bank, 0, nb - 1) : clampi(bank, 0, 63);      // no bank list yet (no ROM): keep what was asked
    const int np = preset_count(in, bank);
    prog = np > 0 ? clampi(prog, 0, np - 1) : clampi(prog, 0, 127);
    in->bank = bank;
    in->preset = prog;
    in->page = prog / JE_PATCH_TILES;
    Cmd c;
    c.type = C_LOAD;
    c.a = bank;
    c.b = prog;
    c.c = in->part.load();
    in->push(std::move(c));
    in->load_gen++;
    in->bump();
}

void eng_midi(void *p, const uint8_t *msg, int len) {
    Inst *in = (Inst *)p;
    if (!in || len < 1 || len > 3 || msg[0] < 0x80 || msg[0] >= 0xf0) return;
    const uint8_t st = msg[0] & 0xf0;
    if (st == 0xc0 && len >= 2) {
        const int pending = in->next_midi_bank.load();
        const int bank = pending >= 0 ? pending : in->bank.load();
        if (msg[1] < preset_count(in, bank)) {
            if (pending >= 0) {
                int expected = pending;
                in->next_midi_bank.compare_exchange_strong(expected, -1);
            }
            in->bank_page = bank / JE_BANK_TILES;
            select_sound(in, bank, msg[1]);
        }
        return;
    }
    if (st == 0xb0 && len >= 3 && (msg[1] == 0 || msg[1] == 32)) {
        if (msg[1] == 0 && msg[2] < bank_count(in)) in->next_midi_bank = msg[2];
        return;
    }
    Cmd c;
    c.type = C_MIDI;
    c.m[0] = (uint8_t)(st | kRemoteCh);
    c.m[1] = len > 1 ? msg[1] : 0;
    c.m[2] = len > 2 ? msg[2] : 0;
    in->push(std::move(c));
}

int slot_key(const char *key, const char *prefix, int max, bool *on) {
    const size_t n = strlen(prefix);
    if (strncmp(key, prefix, n) != 0) return 0;
    char *end = nullptr;
    const long v = strtol(key + n, &end, 10);
    if (end == key + n || v < 1 || v > max) return 0;
    if (*end == 0) { *on = false; return (int)v; }
    if (strcmp(end, "_on") == 0) { *on = true; return (int)v; }
    return 0;
}

int hexval(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

void write_param(Inst *in, const jp_param_t *q, int value) {
    int raw = q->neg ? -value : value + q->off;
    raw = clampi(raw, 0, q->bit14 ? 16383 : 127);
    uint8_t data[2];
    int n;
    if (q->bit14) { data[0] = (raw >> 7) & 0x7f; data[1] = raw & 0x7f; n = 2; }
    else { data[0] = raw & 0x7f; n = 1; }
    Cmd c;
    c.type = C_SYSEX;
    const int part = in->part.load();
    std::lock_guard<std::mutex> l(in->sm);
    for (int pt = 0; pt < 2; pt++) {
        if (q->area == JP_AREA_PATCH && !(part == 2 || part == pt)) continue;
        if (q->area != JP_AREA_PATCH && pt) break;
        uint32_t block; int bit, cap;
        uint8_t *img = img_slot(in->img, q->area, pt, &block, &bit, &cap);
        if (!img || q->lin + n > cap) return;
        memcpy(img + q->lin, data, n);
        c.sx.push_back(dt1(ADDR_TEMP | block | jpbank::linear_to_packed(q->lin), data, n));
    }
    in->push(std::move(c));
}

int read_param(Inst *in, const jp_param_t *q, int *value) {
    std::lock_guard<std::mutex> l(in->sm);
    uint32_t block; int bit, cap;
    const int pt = (q->area == JP_AREA_PATCH && in->part.load() == 1) ? 1 : 0;
    const uint8_t *img = img_slot(in->img, q->area, pt, &block, &bit, &cap);
    if (!img || q->lin + (q->bit14 ? 2 : 1) > cap) return -1;
    int raw = img[q->lin];
    if (q->bit14) raw = (raw << 7) | img[q->lin + 1];
    *value = q->neg ? -raw : raw - q->off;
    return 0;
}

/* ---- favourites: "JEFAV1\n\0", then records of 24 name bytes + the 528-byte temp performance */
constexpr int kFavSlots = 64;
const char kFavMagic[8] = {'J', 'E', 'F', 'A', 'V', '2', '\n', 0};
// Version 1 records were contiguous. Version 2 keeps the record index and uses an empty name for a vacant slot.
int fav_first_free(const Inst *in) {
    for (int i = 0; i < kFavSlots; ++i) if (!in->fav_name[i][0]) return i;
    return kFavSlots;
}
bool fav_used(const Inst *in, int i) {
    return i >= 0 && i < kFavSlots && in->fav_name[i][0];
}

std::string fav_path(Inst *in) { return in->dir + "/favourites.dat"; }

void fav_load(Inst *in) {
    std::lock_guard<std::mutex> l(in->fm);
    FILE *f = fopen(fav_path(in).c_str(), "rb");
    if (!f) return;
    char magic[8];
    if (fread(magic, 1, sizeof magic, f) == sizeof magic) {
        const bool legacy = magic[5] == '1';
        if (legacy) magic[5] = '2';
        if (!memcmp(magic, kFavMagic, sizeof magic)) {
            for (int i = 0; i < kFavSlots; ++i) {
                char name[24];
                if (fread(name, 1, sizeof name, f) != sizeof name ||
                    fread(&in->fav_img[i], 1, sizeof(Image), f) != sizeof(Image)) break;
                name[23] = 0;
                if (!name[0] && legacy) snprintf(name, sizeof name, "Favourite %d", i + 1);
                if (!name[0]) continue;
                memcpy(in->fav_name[i], name, sizeof name);
                ++in->fav_count;
            }
        }
    }
    fclose(f);
    ++in->fav_gen;
}

bool fav_write(Inst *in) {            // under fm
    const std::string path = fav_path(in), tmp = path + ".tmp";
    FILE *f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(kFavMagic, 1, sizeof kFavMagic, f) == sizeof kFavMagic;
    int end = kFavSlots;
    while (end > 0 && !fav_used(in, end - 1)) --end;
    const unsigned char empty[sizeof(Image)] = {};
    for (int i = 0; ok && i < end; ++i) {
        const void *data = fav_used(in, i) ? static_cast<const void *>(&in->fav_img[i]) : empty;
        ok = fwrite(in->fav_name[i], 1, 24, f) == 24 && fwrite(data, 1, sizeof(Image), f) == sizeof(Image);
    }
    ok = (fclose(f) == 0) && ok;
    if (!ok || rename(tmp.c_str(), path.c_str()) != 0) return false;
    ++in->fav_gen;
    return true;
}

/* the live sound, knob changes included, and its default name: a performance by its bank name, a patch by its own name */
bool fav_take(Inst *in, Image &im, std::string &nm) {
    std::lock_guard<std::mutex> l(in->sm);
    if ((in->img_valid & IMG_ALL) != IMG_ALL) return false;
    im = in->img;
    const int b = in->bank, p = in->preset;
    const bool perf = b < (int)in->banks().size() && in->banks()[b].is_perf;
    nm = perf && p < (int)in->banks()[b].presets.size() ? in->banks()[b].presets[p].name : in->cur_name;
    return true;
}

void fav_store(Inst *in, const Image &data, const char *name, bool rename_existing) {
    // Caller holds fm. Keep a recalled legacy duplicate in its original slot.
    const auto matches = [&](int i) { return fav_used(in, i) && (memcmp(&in->fav_img[i], &data, sizeof data) == 0); };
    int slot = in->fav_stamp == in->load_gen && matches(in->fav_current) ? in->fav_current : -1;
    for (int i = 0; slot < 0 && i < kFavSlots; ++i) if (matches(i)) slot = i;
    const bool adding = slot < 0;
    if (!adding && !rename_existing) return;
    if (adding) slot = fav_first_free(in);
    if (slot == kFavSlots) return;

    char previous[24];
    memcpy(previous, in->fav_name[slot], sizeof previous);
    memset(in->fav_name[slot], 0, sizeof previous);
    snprintf(in->fav_name[slot], sizeof previous, "%s", name && *name ? name : "Favourite");
    if (adding) in->fav_img[slot] = data;
    if (!fav_write(in)) {
        memcpy(in->fav_name[slot], previous, sizeof previous);
        return;
    }
    if (adding) ++in->fav_count;
    in->fav_current = slot;
    in->fav_stamp = in->load_gen;
}

void fav_save(Inst *in) {
    Image im;
    std::string nm;
    if (!fav_take(in, im, nm)) return;
    std::lock_guard<std::mutex> l(in->fm);
    fav_store(in, im, nm.c_str(), false);
}

/* the native front end's naming keyboard: +FAV takes the sound as it is now ("fav_begin"), SAVE stores it under the typed name */
void fav_begin(Inst *in) {
    Image im;
    std::string nm;
    const bool ok = fav_take(in, im, nm);
    std::lock_guard<std::mutex> l(in->fm);
    in->fav_has_pending = ok;
    if (ok) { in->fav_pending = im; in->fav_pending_name = nm; }
}

void fav_save_as(Inst *in, const char *name) {
    Image im;
    {
        std::lock_guard<std::mutex> l(in->fm);
        if (!in->fav_has_pending) return;
        im = in->fav_pending;
        in->fav_has_pending = false;
    }
    std::lock_guard<std::mutex> l(in->fm);
    fav_store(in, im, name, true);
}

void fav_delete(Inst *in) {
    std::lock_guard<std::mutex> l(in->fm);
    const int slot = in->fav_current;
    if (!fav_used(in, slot) || in->fav_stamp != in->load_gen) return;
    char previous[24];
    memcpy(previous, in->fav_name[slot], sizeof previous);
    memset(in->fav_name[slot], 0, sizeof previous);
    if (!fav_write(in)) {
        memcpy(in->fav_name[slot], previous, sizeof previous);
        return;
    }
    --in->fav_count;
    in->fav_current = -1;
}

void fav_pick(Inst *in, int idx, bool occupiedOnly = false) {
    std::lock_guard<std::mutex> l(in->fm);
    if (idx < 0 || idx >= kFavSlots) return;
    if (occupiedOnly && !fav_used(in, idx)) return;
    if (fav_used(in, idx)) {
        { std::lock_guard<std::mutex> l2(in->sm); in->img = in->fav_img[idx]; in->cur_name = in->fav_name[idx]; }
        Cmd c;
        c.type = C_LOADIMG;
        c.sx = image_dt1s(in->fav_img[idx]);
        in->push(std::move(c));
        in->load_gen++;
    }
    in->fav_current = idx;            // an empty slot shows as picked, nothing loads
    in->fav_stamp = in->load_gen;
    in->bump();
}

void restore_state(Inst *in, const char *s) {
    in->next_midi_bank = -1;
    auto num = [&](const char *k, int def) {
        const char *q = strstr(s, k);
        return q ? atoi(q + strlen(k)) : def;
    };
    in->bank = std::max(0, num("\"bank\":", 0));
    in->preset = std::max(0, num("\"preset\":", 0));
    in->page = in->preset / JE_PATCH_TILES;
    in->gain = clampi(num("\"gain\":", 100), 10, 400);
    in->part = clampi(num("\"part\":", 0), 0, 2);
    const char *h = strstr(s, "\"img\":\"");
    if (h) {
        h += 7;
        std::vector<uint8_t> d;
        while (hexval(h[0]) >= 0 && hexval(h[1]) >= 0) { d.push_back((uint8_t)(hexval(h[0]) * 16 + hexval(h[1]))); h += 2; }
        if (d.size() == sizeof(Image)) {
            Image im;
            memcpy(&im, d.data(), sizeof im);
            { std::lock_guard<std::mutex> l(in->sm); in->img = im; }
            Cmd c;
            c.type = C_LOADIMG;
            c.sx = image_dt1s(im);
            in->push(std::move(c));
            in->load_gen++;
            in->bump();
            return;
        }
    }
    select_sound(in, in->bank, in->preset);
}

void init_sound(Inst *in);
void eng_set(void *p, const char *key, const char *val) {
    Inst *in = (Inst *)p;
    if (!in || !key || !val) return;
    bool on = false;
    int n;
    const bool press = atoi(val) != 0;
    if ((n = slot_key(key, "bank_slot_", JE_BANK_TILES, &on)) && !on) {
        const int b = in->bank_page * JE_BANK_TILES + n - 1;
        if (press && b < bank_count(in)) select_sound(in, b, 0);
        return;
    }
    if ((n = slot_key(key, "patch_slot_", JE_PATCH_TILES, &on)) && !on) {
        const int i = in->page * JE_PATCH_TILES + n - 1;
        if (press && i < preset_count(in, in->bank)) select_sound(in, in->bank, i);
        return;
    }
    const int pages = std::max(1, (preset_count(in, in->bank) + JE_PATCH_TILES - 1) / JE_PATCH_TILES);
    const int bpages = std::max(1, (bank_count(in) + JE_BANK_TILES - 1) / JE_BANK_TILES);
    if (!strcmp(key, "patch_page_prev")) { if (press && in->page > 0) { in->page--; in->bump(); } return; }
    if (!strcmp(key, "patch_page_next")) { if (press && in->page + 1 < pages) { in->page++; in->bump(); } return; }
    if (!strcmp(key, "bank_page_prev")) { if (press && in->bank_page > 0) { in->bank_page--; in->bump(); } return; }
    if (!strcmp(key, "bank_page_next")) { if (press && in->bank_page + 1 < bpages) { in->bank_page++; in->bump(); } return; }
    if (!strcmp(key, "preset")) { select_sound(in, in->bank, atoi(val)); return; }
    if (!strcmp(key, "bank_index")) { select_sound(in, atoi(val), 0); return; }
    if (!strcmp(key, "preset_next") || !strcmp(key, "preset_prev")) {
        const int np = preset_count(in, in->bank);
        if (press && np > 0) select_sound(in, in->bank, (in->preset + (!strcmp(key, "preset_next") ? 1 : np - 1)) % np);
        return;
    }
    if (!strcmp(key, "bank_next") || !strcmp(key, "bank_prev")) {
        const int nb = bank_count(in);
        if (press && nb > 0) {
            const int b = (in->bank + (!strcmp(key, "bank_next") ? 1 : nb - 1)) % nb;
            in->bank_page = b / JE_BANK_TILES;
            select_sound(in, b, 0);
        }
        return;
    }
    if (!strcmp(key, "all_notes_off")) { if (press) { Cmd c; c.type = C_PANIC; in->push(std::move(c)); } return; }
    if (!strcmp(key, "fav_save")) { if (press) { fav_save(in); in->bump(); } return; }
    if (!strcmp(key, "fav_delete")) { if (press) { fav_delete(in); in->bump(); } return; }
    if (!strcmp(key, "fav_begin")) { fav_begin(in); return; }
    if (!strcmp(key, "fav_save_as")) { fav_save_as(in, val); in->bump(); return; }
    if (!strcmp(key, "favourite")) { fav_pick(in, atoi(val)); return; }
    if (!strcmp(key, "pad_favourite")) { fav_pick(in, atoi(val), true); return; }
    if (!strcmp(key, "random_patch")) {   // a random patch or performance from every loaded bank, never the current one
        if (!press) return;
        const int nb = bank_count(in);
        int total = 0;
        for (int b = 0; b < nb; b++) total += preset_count(in, b);
        if (total < 2) return;
        static std::mt19937 rng((unsigned)std::chrono::steady_clock::now().time_since_epoch().count());
        for (int tries = 0; tries < 8; tries++) {
            int k = (int)(rng() % (unsigned)total), b = 0;
            while (k >= preset_count(in, b)) k -= preset_count(in, b++);
            if (b != in->bank || k != in->preset) { select_sound(in, b, k); return; }
        }
        return;
    }
    if (!strcmp(key, "init_sound")) { if (press) init_sound(in); return; }
    if (!strcmp(key, "init_patch")) {
        if (press) {
            int favourite = -1;
            {
                std::lock_guard<std::mutex> l(in->fm);
                if (in->fav_stamp == in->load_gen && fav_used(in, in->fav_current))
                    favourite = in->fav_current;
            }
            if (favourite >= 0) fav_pick(in, favourite);
            else select_sound(in, in->bank, in->preset);
        }
        return;
    }
    if (!strcmp(key, "gain")) { in->gain = clampi(atoi(val), 10, 400); return; }
    if (!strcmp(key, "edit_part")) {
        static const char *const parts[] = {"UPPER", "LOWER", "BOTH"};
        for (int i = 0; i < 3; i++) if (!strcmp(val, parts[i])) in->part = i;
        if (isdigit((unsigned char)val[0])) in->part = clampi(atoi(val), 0, 2);
        in->bump();
        return;
    }
    if (!strcmp(key, "state")) { restore_state(in, val); return; }
    const jp_param_t *q = find_param(key);
    if (!q) return;
    int v = atoi(val);
    if (const je_opts_t *o = find_opts(key)) {          // the wrapper sends an option's index as a number; a label also works
        if (!isdigit((unsigned char)val[0]) && val[0] != '-')
            for (int i = 0; i < o->n; i++) if (!strcmp(val, o->labels[i])) v = i;
        v += q->vmin;
    }
    write_param(in, q, clampi(v, q->vmin, q->vmax));
}

/* INIT: a plain starting sound on both parts (the panel's own part setting is kept): one saw, LPF -24 dB fully open, an organ amp
 * envelope, every modulation depth, CONTROL and VELOCITY assign at 0, effects off. Key mode and the rest of the performance stay. */
void init_sound(Inst *in) {
    static const struct { const char *key; int v; } over[] = {
        {"osc1_waveform", 5}, {"osc2_waveform", 1}, {"osc_balance", -64}, {"osc_shift", 2}, {"lfo1_rate", 64}, {"lfo2_rate", 64},
        {"filter_type", 2}, {"cutoff_slope", 1}, {"cutoff", 127}, {"filter_sustain", 127}, {"amp_level", 100}, {"amp_sustain", 127},
        {"amp_release", 8}, {"bend_up", 2}, {"bend_down", -2}, {"chorus_type", 0}, {"delay_type", 0}};
    const int old = in->part.exchange(2);
    for (int i = 0; i < JP_PARAM_COUNT; i++) {
        const jp_param_t *q = &jp_params[i];
        if (q->area != JP_AREA_PATCH) continue;
        int v = clampi(0, q->vmin, q->vmax);
        for (const auto &o : over) if (!strcmp(o.key, q->key)) v = o.v;
        write_param(in, q, clampi(v, q->vmin, q->vmax));
    }
    in->part = old;
    { std::lock_guard<std::mutex> l(in->sm); in->cur_name = "INIT"; }
    in->load_gen++;                       // not a stored favourite any more
    in->bump();
}

int put(char *buf, int n, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    const int r = vsnprintf(buf, n, fmt, ap);
    va_end(ap);
    return r < 0 ? 0 : std::min(r, n - 1);
}

int eng_get(void *p, const char *key, char *buf, int n) {
    Inst *in = (Inst *)p;
    if (!in || !key || n < 2) return -1;
    bool on = false;
    int k;
    if ((k = slot_key(key, "bank_slot_", JE_BANK_TILES, &on))) {
        const int b = in->bank_page * JE_BANK_TILES + k - 1;
        if (on) return put(buf, n, "%d", b == in->bank ? 1 : 0);
        std::lock_guard<std::mutex> l(in->sm);
        return put(buf, n, "%s", b < (int)in->banks().size() ? in->banks()[b].name.c_str() : "");
    }
    if ((k = slot_key(key, "patch_slot_", JE_PATCH_TILES, &on))) {
        const int idx = in->page * JE_PATCH_TILES + k - 1;
        if (on) return put(buf, n, "%d", idx == in->preset ? 1 : 0);
        std::lock_guard<std::mutex> l(in->sm);
        const int b = in->bank;
        if (b >= (int)in->banks().size() || idx >= (int)in->banks()[b].presets.size()) return put(buf, n, "%s", "");
        return put(buf, n, "%03d %s", idx + 1, in->banks()[b].presets[idx].name.c_str());
    }
    if (!strcmp(key, "patch_page_text")) return put(buf, n, "PAGE %d / %d", in->page + 1, std::max(1, (preset_count(in, in->bank) + JE_PATCH_TILES - 1) / JE_PATCH_TILES));
    if (!strcmp(key, "bank_page_text")) return put(buf, n, "%d / %d", in->bank_page + 1, std::max(1, (bank_count(in) + JE_BANK_TILES - 1) / JE_BANK_TILES));
    if (!strcmp(key, "preset")) return put(buf, n, "%d", in->preset.load());
    if (!strcmp(key, "bank_index")) return put(buf, n, "%d", in->bank.load());
    if (!strcmp(key, "bank_name")) {
        std::lock_guard<std::mutex> l(in->sm);
        const int b = in->bank;
        return put(buf, n, "%s", b < (int)in->banks().size() ? in->banks()[b].name.c_str() : "-");
    }
    if (!strcmp(key, "preset_name")) {
        std::lock_guard<std::mutex> l(in->sm);
        const int b = in->bank, pr = in->preset;
        const bool perf = b < (int)in->banks().size() && in->banks()[b].is_perf;
        const char *nm = (!perf && !in->cur_name.empty()) ? in->cur_name.c_str()
                       : (b < (int)in->banks().size() && pr < (int)in->banks()[b].presets.size() ? in->banks()[b].presets[pr].name.c_str() : "");
        return put(buf, n, "%03d %s", pr + 1, nm);
    }
    if (!strcmp(key, "rom_name")) { std::lock_guard<std::mutex> l(in->sm); return put(buf, n, "%s", in->rom_name[0] ? in->rom_name : "-"); }
    if (!strcmp(key, "loading_status")) { std::lock_guard<std::mutex> l(in->sm); return put(buf, n, "%s", in->status); }
    if (!strcmp(key, "engine_stats")) {
        /* any change of a polled text makes MPC re-list its menus: hold the text while the PRESET menu is in use, and move the CPU
         * figure in steps of 10 (a number that changes every 2 s kept re-listing the favourites, as on Osirus) */
        std::lock_guard<std::mutex> l(in->stm);
        if (mono_ms() - in->fav_list_ms < 15000 && in->stats_cache[0]) return put(buf, n, "%s", in->stats_cache);
        const int cpu = in->emu_cpu.load();
        if (in->stats_cpu < 0 || abs(cpu - in->stats_cpu) >= 10) in->stats_cpu = cpu / 10 * 10;
        snprintf(in->stats_cache, sizeof in->stats_cache, "DROPOUTS %u   CPU %d%%", in->underruns.load(), in->stats_cpu);
        return put(buf, n, "%s", in->stats_cache);
    }
    if (!strcmp(key, "gain")) return put(buf, n, "%d", in->gain.load());
    if (!strcmp(key, "edit_part")) return put(buf, n, "%d", clampi(in->part, 0, 2));
    if (!strcmp(key, "favourite")) {      // the picked favourite while it is the sound, else the first empty slot (so picking 1 is never "already current")
        std::lock_guard<std::mutex> l(in->fm);
        const bool cur = in->fav_current >= 0 && in->fav_stamp == in->load_gen;
        return put(buf, n, "%d", cur ? in->fav_current : std::min(fav_first_free(in), kFavSlots - 1));
    }
    if (!strncmp(key, "favourite:", 10)) {
        in->fav_list_ms = mono_ms();
        std::lock_guard<std::mutex> l(in->fm);
        const int i = atoi(key + 10);
        return put(buf, n, "%s", fav_used(in, i) ? in->fav_name[i] : "-");
    }
    if (!strcmp(key, "fav_gen")) return put(buf, n, "%u", in->fav_gen.load());
    if (!strncmp(key, "fav_name:", 9)) {  // as favourite:<n>, without holding the stats readout (that is for the MPC's own PRESET-menu reads)
        std::lock_guard<std::mutex> l(in->fm);
        const int i = atoi(key + 9);
        return put(buf, n, "%s", fav_used(in, i) ? in->fav_name[i] : "-");
    }
    if (!strcmp(key, "fav_pending_name")) { std::lock_guard<std::mutex> l(in->fm); return put(buf, n, "%s", in->fav_has_pending ? in->fav_pending_name.c_str() : ""); }
    if (!strcmp(key, "fav_text")) { std::lock_guard<std::mutex> l(in->fm); return put(buf, n, "FAVOURITES %d / %d", in->fav_count, kFavSlots); }
    if (!strcmp(key, "display_rev")) return put(buf, n, "%u", in->rev.load());
    if (!strcmp(key, "ready")) return put(buf, n, "%d", in->ready.load() ? 1 : 0);
    if (!strcmp(key, "state")) {
        std::lock_guard<std::mutex> l(in->sm);
        int off = put(buf, n, "{\"state_version\":1,\"bank\":%d,\"preset\":%d,\"gain\":%d,\"part\":%d", in->bank.load(), in->preset.load(), in->gain.load(), in->part.load());
        if ((in->img_valid & IMG_ALL) == IMG_ALL && off + (int)sizeof(Image) * 2 + 16 < n) {
            off += put(buf + off, n - off, ",\"img\":\"");
            static const char hx[] = "0123456789abcdef";
            const uint8_t *b = (const uint8_t *)&in->img;
            for (size_t i = 0; i < sizeof(Image); i++) { buf[off++] = hx[b[i] >> 4]; buf[off++] = hx[b[i] & 15]; }
            buf[off] = 0;
            off += put(buf + off, n - off, "\"");
        }
        off += put(buf + off, n - off, "}");
        return off;
    }
    const jp_param_t *q = find_param(key);
    if (q) {
        int v;
        if (read_param(in, q, &v) != 0) v = q->def;
        // an option list answers with its index: the wrapper reads a number first, and labels such as "5-3" would parse as one
        if (const je_opts_t *o = find_opts(key)) return put(buf, n, "%d", clampi(v - q->vmin, 0, o->n - 1));
        return put(buf, n, "%d", v);
    }
    return -1;
}

void eng_render(void *p, int16_t *out, int frames) {
    Inst *in = (Inst *)p;
    if (!in || !in->ready.load(std::memory_order_acquire)) { memset(out, 0, (size_t)frames * 4); return; }
    uint32_t r = in->rd.load(std::memory_order_relaxed);
    const uint32_t avail = in->wr.load(std::memory_order_acquire) - r;
    if (avail < in->ring_min.load(std::memory_order_relaxed)) in->ring_min.store(avail, std::memory_order_relaxed);
    if ((uint32_t)frames > in->burst_max.load(std::memory_order_relaxed)) in->burst_max.store((uint32_t)frames, std::memory_order_relaxed);
    const int got = (int)std::min<uint32_t>(avail, (uint32_t)frames);
    for (int i = 0; i < got; i++, r++) {
        out[i * 2] = in->ring[(r & (kRingFrames - 1)) * 2];
        out[i * 2 + 1] = in->ring[(r & (kRingFrames - 1)) * 2 + 1];
    }
    in->rd.store(r, std::memory_order_release);
    if (got) in->producerWake.signal();
    if (got < frames) {
        memset(out + got * 2, 0, (size_t)(frames - got) * 4);
        in->underruns.fetch_add(1, std::memory_order_relaxed);
    }
}

void eng_song_pos(void *p, double ppq, double bpm, int playing, int frames) {
    (void)frames;
    Inst *in = (Inst *)p;
    if (!in) return;
    in->host_ppq = ppq;
    in->host_bpm = bpm;
    in->host_playing = playing != 0;
}

const mpc_engine_t engine = {eng_create, eng_destroy, eng_midi, eng_set, eng_get, eng_render, nullptr, eng_song_pos};

}  // namespace

extern "C" const mpc_engine_t *mpc_engine(void) { return &engine; }

void je_render_offline(void *p, int16_t *out, int frames) {
    auto *in = static_cast<Inst*>(p);
    const uint32_t read = in->rd.load(std::memory_order_relaxed);
    const auto canRender = [in, read, frames] {
        return in->failed.load() || in->stop.load() ||
            (in->ready.load(std::memory_order_acquire) &&
             in->wr.load(std::memory_order_acquire) - read >= static_cast<uint32_t>(frames + kOfflineReserve));
    };
    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() +
        (in->ready.load() ? std::chrono::milliseconds(250) : std::chrono::milliseconds(3000));
    while (!canRender()) {
        const auto remaining = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - Clock::now()).count();
        if (remaining <= 0) break;
        const timespec timeout{static_cast<time_t>(remaining / 1000000000),
                               static_cast<long>(remaining % 1000000000)};
        in->offlineWake.arm();
        if (!canRender()) in->offlineWake.wait(&timeout);
        in->offlineWake.disarm();
    }
    eng_render(in, out, frames);
}
