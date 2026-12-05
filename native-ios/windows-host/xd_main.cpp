#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "xd_bootstrap.h"
#include "xd_gl_sdl.h"
#include "xd_io_sdl.h"
#include "pad_script.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

struct WinFile {
    HANDLE handle = INVALID_HANDLE_VALUE;
    std::mutex read_mutex;

    WinFile() = default;
    WinFile(const WinFile &) = delete;
    WinFile &operator=(const WinFile &) = delete;
    ~WinFile() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }

    bool open(const fs::path &path, DWORD access, DWORD share, DWORD mode, DWORD flags = FILE_ATTRIBUTE_NORMAL) {
        handle = CreateFileW(path.c_str(), access, share, nullptr, mode, flags, nullptr);
        return handle != INVALID_HANDLE_VALUE;
    }

    bool size(uint64_t &bytes) const {
        LARGE_INTEGER value;
        if (!GetFileSizeEx(handle, &value) || value.QuadPart < 0) return false;
        bytes = static_cast<uint64_t>(value.QuadPart);
        return true;
    }
};

int readAt(void *context, uint64_t offset, void *destination, size_t count) {
    auto &file = *static_cast<WinFile *>(context);
    if (offset > INT64_MAX || count > static_cast<uint64_t>(INT64_MAX) - offset) return 0;
    if (!count) return 1;
    const std::lock_guard<std::mutex> lock(file.read_mutex);
    LARGE_INTEGER position;
    position.QuadPart = static_cast<int64_t>(offset);
    if (!SetFilePointerEx(file.handle, position, nullptr, FILE_BEGIN)) return 0;
    auto *out = static_cast<unsigned char *>(destination);
    while (count) {
        const auto requested = static_cast<DWORD>(std::min(count, size_t{1 << 20}));
        DWORD received;
        if (!ReadFile(file.handle, out, requested, &received, nullptr) || received != requested) return 0;
        out += received;
        count -= received;
    }
    return 1;
}

struct Options {
    fs::path disc, profile, input, report;
    unsigned seconds = 300;
};

void usage() {
    std::fputs("OrreProbeXD --disc ISO_OR_RVZ --profile DIR --report-dir DIR "
               "[--input-file FILE] [--seconds N]\n", stdout);
}

bool options(int argc, wchar_t **argv, Options &value) {
    bool duration = false;
    for (int i = 1; i < argc; ++i) {
        const std::wstring_view flag = argv[i];
        if (++i == argc || !*argv[i]) return false;
        const wchar_t *argument = argv[i];
        if (flag == L"--seconds" && !duration) {
            unsigned seconds = 0;
            for (auto p = argument; *p; ++p) {
                if (*p < L'0' || *p > L'9' || seconds > 86400 / 10) return false;
                seconds = seconds * 10 + static_cast<unsigned>(*p - L'0');
            }
            if (!seconds || seconds > 86400) return false;
            value.seconds = seconds;
            duration = true;
            continue;
        }
        fs::path *path = flag == L"--disc" ? &value.disc : flag == L"--profile" ? &value.profile :
                         flag == L"--input-file" ? &value.input : flag == L"--report-dir" ? &value.report : nullptr;
        if (!path || !path->empty()) return false;
        std::error_code error;
        *path = fs::absolute(argument, error);
        if (error) return false;
    }
    return !value.disc.empty() && !value.profile.empty() && !value.report.empty();
}

bool directory(const fs::path &path) {
    std::error_code error;
    fs::create_directories(path, error);
    if (error) return false;
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) &&
           !(attributes & FILE_ATTRIBUTE_REPARSE_POINT);
}

bool cardPathFits(const fs::path &path) {
    // 固定版カード提供元のローミングパスは、ホストのコードページで400バイト未満。
    BOOL replaced = FALSE;
    const bool utf8 = GetACP() == CP_UTF8;
    const int size = WideCharToMultiByte(CP_ACP, utf8 ? WC_ERR_INVALID_CHARS : WC_NO_BEST_FIT_CHARS, path.c_str(),
                                         -1, nullptr, 0, nullptr, utf8 ? nullptr : &replaced);
    return size > 0 && size + sizeof "/colo-port" <= 400 && !replaced;
}

bool clearPortEnvironment() {
    wchar_t *environment = GetEnvironmentStringsW();
    if (!environment) return false;
    std::vector<std::wstring> names;
    for (const wchar_t *entry = environment; *entry; entry += std::wcslen(entry) + 1) {
        const std::wstring_view value = entry;
        if (value.size() < 5 || _wcsnicmp(entry, L"COLO_", 5) != 0) continue;
        const auto equals = value.find(L'=');
        if (equals != value.npos) names.emplace_back(value.substr(0, equals));
    }
    FreeEnvironmentStringsW(environment);
    for (const auto &name : names) {
        if (_wputenv_s(name.c_str(), L"") != 0) return false;
    }
    return true;
}

bool prepareProfile(const fs::path &profile, WinFile &lock) {
    const auto roaming = profile / L"roaming";
    const auto local = profile / L"local";
    if (!cardPathFits(roaming) || !directory(profile) ||
        !lock.open(profile / L".orre-profile.lock", GENERIC_READ | GENERIC_WRITE, 0, OPEN_ALWAYS,
                   FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT) ||
        !directory(roaming) || !directory(local) || !directory(roaming / L"colo-port") ||
        !directory(roaming / L"colo-port" / L"xd") || !directory(roaming / L"colo-port" / L"xd" / L"card-a") ||
        !clearPortEnvironment()) return false;
    return !_wputenv_s(L"APPDATA", roaming.c_str()) && !_wputenv_s(L"LOCALAPPDATA", local.c_str()) &&
           !_wputenv_s(L"USERPROFILE", profile.c_str()) && !_wputenv_s(L"HOME", profile.c_str()) &&
           SetCurrentDirectoryW(profile.c_str());
}

struct State {
    WinFile report;
    OrreXdGlSdl *renderer = nullptr;
    OrrePadBackend physical_pad{};
    OrrePadScript script;
    bool scripted = false;
    Clock::time_point start = Clock::now(), next_heartbeat = start;
    unsigned seconds = 0;
    std::atomic<uint64_t> pad_reads{0}, presented{0};
    std::atomic<uint32_t> retrace{0};
    std::atomic<bool> had_render_error{false}, file_error{false};
    const char *stop_reason = nullptr;
    bool renderer_close_error = false;
};

void event(State &state, const char *name, unsigned checkpoint = 0) {
    char output[256];
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - state.start).count();
    const int length = std::snprintf(output, sizeof output,
        "{\"schema\":1,\"event\":\"%s\",\"elapsed_ms\":%lld,\"checkpoint\":%u,"
        "\"vi_retrace\":%u,\"pad_reads\":%llu,\"presented\":%llu}\n", name,
        static_cast<long long>(elapsed), checkpoint, state.retrace.load(),
        static_cast<unsigned long long>(state.pad_reads.load()), static_cast<unsigned long long>(state.presented.load()));
    if (length < 0 || static_cast<size_t>(length) >= sizeof output) return;
    DWORD written;
    if (!WriteFile(state.report.handle, output, static_cast<DWORD>(length), &written, nullptr) ||
        written != static_cast<DWORD>(length)) state.file_error = true;
    std::fputs(output, stdout);
    std::fflush(stdout);
}

int startRenderer(void *context) {
    auto &state = *static_cast<State *>(context);
    char error[256];
    if (!orre_xd_gl_sdl_open(&state.renderer, "Orre Probe XD", 960, 720, error, sizeof error)) {
        std::fprintf(stderr, "%s\n", error);
        return 0;
    }
    event(state, "renderer-open");
    return 1;
}

void stopRenderer(void *context) {
    auto &state = *static_cast<State *>(context);
    char error[256];
    if (!orre_xd_gl_sdl_close(&state.renderer, error, sizeof error)) {
        state.renderer_close_error = true;
        std::fprintf(stderr, "%s\n", error);
    }
}

void present(void *context, const OrreVideoFrame *frame) {
    auto &state = *static_cast<State *>(context);
    state.retrace.store(frame->retrace);
    if (!frame->black && !frame->yuyv) return;
    char error[256];
    const auto status = frame->black ? orre_xd_gl_sdl_present_black(state.renderer, error, sizeof error)
                                    : orre_xd_gl_sdl_present(state.renderer, frame->yuyv, error, sizeof error);
    switch (status) {
    case ORRE_XD_GL_SDL_PRESENTED:
        if (!frame->black && state.presented.fetch_add(1) == 0) event(state, "first-presented");
        break;
    case ORRE_XD_GL_SDL_ERROR:
        if (!state.had_render_error.exchange(true)) {
            std::fprintf(stderr, "%s\n", error);
            event(state, "presentation-error");
        }
        break;
    default:
        break;
    }
}

void milestone(void *context, OrreXdBootPhase phase) {
    auto &state = *static_cast<State *>(context);
    const char *name = "checkpoint";
    switch (phase) {
    case ORRE_XD_DISC_VERIFIED: name = "disc-verified"; break;
    case ORRE_XD_SERVICES_READY: name = "services-ready"; break;
    case ORRE_XD_CONSTRUCTORS_DONE: name = "constructors-done"; break;
    case ORRE_XD_ORIGINAL_ENTERED: name = "original-entered"; break;
    case ORRE_XD_ORIGINAL_RETURNED: name = "original-returned"; break;
    case ORRE_XD_HOST_STOPPED: name = "host-stop-requested"; break;
    case ORRE_XD_TITLE: name = "title-processing"; break;
    case ORRE_XD_TITLE_MENU: name = "title-menu"; break;
    case ORRE_XD_NEW_GAME: name = "new-game-initializing"; break;
    case ORRE_XD_CONTINUE: name = "continue-request"; break;
    case ORRE_XD_PLAYER_UPDATE: name = "player-update"; break;
    case ORRE_XD_CARD_READ: name = "card-read-complete"; break;
    case ORRE_XD_CARD_WRITE: name = "card-write-applied"; break;
    default: break;
    }
    event(state, name, static_cast<unsigned>(phase));
}

void diagnostic(void *context, const char *message) {
    auto &state = *static_cast<State *>(context);
    event(state, "guest-diagnostic");
    std::fprintf(stderr, "%s\n", message);
    std::fflush(stderr);
}

void padRead(void *context, OrrePadSample samples[ORRE_PAD_PORTS], int polling) {
    auto &state = *static_cast<State *>(context);
    const auto read = polling ? state.pad_reads.fetch_add(1) + 1 : state.pad_reads.load();
    if (state.scripted) {
        std::fill_n(samples, ORRE_PAD_PORTS, OrrePadSample{});
        samples[0] = state.script.sample(read);
    } else {
        state.physical_pad.read(state.physical_pad.context, samples, polling);
    }
}

void padMotor(void *context, unsigned port, int enabled) {
    auto &pad = static_cast<State *>(context)->physical_pad;
    if (pad.motor) pad.motor(pad.context, port, enabled);
}

void padLatched(void *context) {
    auto &pad = static_cast<State *>(context)->physical_pad;
    if (pad.latched) pad.latched(pad.context);
}

void padDispose(void *context) {
    auto &pad = static_cast<State *>(context)->physical_pad;
    if (pad.dispose) pad.dispose(pad.context);
    pad = {};
}

int openPad(void *context, OrrePadBackend *output, char *error, size_t capacity) {
    auto &state = *static_cast<State *>(context);
    if (!state.scripted && !orre_xd_pad_sdl_open(&state.physical_pad, error, capacity)) return 0;
    *output = {&state, padRead, padMotor, padDispose, padLatched};
    return 1;
}

int openAudio(void *, OrreAudioOutput *output, char *error, size_t capacity) {
    return orre_xd_audio_sdl_open(output, error, capacity);
}

int shouldStop(void *context) {
    auto &state = *static_cast<State *>(context);
    SDL_Event pending;
    while (SDL_PollEvent(&pending)) {
        if (pending.type == SDL_QUIT ||
            (pending.type == SDL_WINDOWEVENT && pending.window.event == SDL_WINDOWEVENT_CLOSE))
            state.stop_reason = "window-closed";
    }
    if (state.physical_pad.context) orre_xd_pad_sdl_update(state.physical_pad.context);
    const auto now = Clock::now();
    if (now >= state.next_heartbeat) {
        event(state, "heartbeat");
        state.next_heartbeat = now + std::chrono::seconds(1);
    }
    if (state.file_error) state.stop_reason = "report-io";
    if (!state.stop_reason && now - state.start >= std::chrono::seconds(state.seconds))
        state.stop_reason = "time-limit";
    return state.stop_reason != nullptr;
}
}

int wmain(int argc, wchar_t **argv) {
    if (argc == 2 && !std::wcscmp(argv[1], L"--help")) {
        usage();
        return 0;
    }
    Options args;
    if (!options(argc, argv, args)) {
        usage();
        return 2;
    }
    State state;
    state.seconds = args.seconds;
    if (!directory(args.report) ||
        !state.report.open(args.report / L"events.jsonl", GENERIC_WRITE, FILE_SHARE_READ, CREATE_NEW)) {
        std::fputs("新しい events.jsonl を作成できませんでした。\n", stderr);
        return 2;
    }
    WinFile profile_lock;
    if (!prepareProfile(args.profile, profile_lock)) {
        event(state, "profile-open-error");
        std::fputs("試験プロファイルを開けませんでした。パス、使用中のプロセス、カード領域を確認してください。\n", stderr);
        return 2;
    }
    if (!args.input.empty()) {
        WinFile input;
        uint64_t size;
        if (!input.open(args.input, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING) ||
            !input.size(size) || size > (1u << 20)) {
            event(state, "input-file-error");
            return 2;
        }
        std::string text(static_cast<size_t>(size), '\0');
        size_t entry = 0;
        if (!readAt(&input, 0, text.data(), text.size()) || !state.script.load(text, entry)) {
            event(state, "input-script-error");
            std::fprintf(stderr, "入力ファイルの項目 %zu を読み込めませんでした。\n", entry);
            return 2;
        }
        state.scripted = true;
    }
    WinFile disc;
    uint64_t bytes;
    if (!disc.open(args.disc, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS) ||
        !disc.size(bytes)) {
        event(state, "disc-io-error");
        return 2;
    }
    char error[512]{};
    OrreDiscReader *reader = orre_disc_reader_open(readAt, &disc, bytes, error, sizeof error);
    if (!reader) {
        event(state, "disc-format-error");
        std::fprintf(stderr, "%s\n", error);
        return 1;
    }
    SDL_SetMainReady();
    OrreXdBootHost host{};
    host.context = &state;
    host.start_renderer = startRenderer;
    host.stop_renderer = stopRenderer;
    host.present = present;
    host.milestone = milestone;
    host.diagnostic = diagnostic;
    host.diagnostic_mode = 1;
    host.should_stop = shouldStop;
    host.open_pad = openPad;
    host.open_audio = openAudio;
    event(state, "boot-start");
    const int result = orre_xd_boot_retail(reader, &host, error, sizeof error);
    orre_disc_reader_close(reader);
    if (result == ORRE_XD_BOOT_FAILED) {
        event(state, "boot-error");
        std::fprintf(stderr, "%s\n", error);
        return 1;
    }
    event(state, state.stop_reason ? state.stop_reason : "boot-returned");
    return state.file_error || state.renderer_close_error || (state.had_render_error && !state.presented.load()) ? 1 : 0;
}
