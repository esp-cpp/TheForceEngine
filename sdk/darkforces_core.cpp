// Dark Forces (The Force Engine) as an emulator-SDK core: the port's own glue
// (../port/darkforces.cpp, on emu-sdk's compat layer, with its SDK paths)
// behind emu::sdk::Core. The engine reads its data from the game's folder
// (DARK.GOB's) and keeps everything it allocates in the firmware's scratch
// block (LaunchInfo::scratch, 4 MB): the core's own malloc & co. are the
// block's pool (../port/platform/esp_alloc.cpp).
#include <cstdio>
#include <string>

#include "box-emu.hpp"
#include "darkforces.hpp"
#include "emu/sdk.hpp"

namespace sdk = emu::sdk;

namespace {

constexpr uint16_t kWidth = 320, kHeight = 200;

class DarkForcesCore final : public sdk::Core {
public:
  sdk::Status start(const sdk::LaunchInfo &game) noexcept override {
    if (!game.rom_path || !*game.rom_path) {
      return sdk::Status::Unsupported;
    }
    BoxEmu::get().launch(game); // (its scratch block: the engine's memory)
    init_darkforces(game.rom_path, nullptr, 0);
    started_ = true;
    ended_ = false;
    return sdk::Status::Ok;
  }

  void run() noexcept override {
    run_darkforces_rom();
    // the player quit from the game's own menu (or it could not start): back
    // to the game list
    if (darkforces_quit_requested() && !ended_) {
      ended_ = true;
      sdk::host::end_game();
    }
  }

  void reset() noexcept override { reset_darkforces(); }

  bool save_state(const char *path) noexcept override { return path && *path && darkforces_save_state(path); }

  bool load_state(const char *path) noexcept override {
    FILE *f = path && *path ? fopen(path, "rb") : nullptr;
    if (!f) {
      return false;
    }
    fclose(f);
    return darkforces_load_state(path);
  }

  sdk::Frame frame() noexcept override {
    // the frames are 8-bit palette indices; the picture is their RGB565, in
    // frame buffer 1
    const auto buffer = get_darkforces_video_buffer();
    if (buffer.empty()) {
      return {};
    }
    return {reinterpret_cast<const uint16_t *>(buffer.data()), kWidth, kHeight, kWidth};
  }

  void paused(bool paused) noexcept override {
    if (paused) {
      pause_darkforces_tasks();
    } else {
      resume_darkforces_tasks();
    }
  }

  void stop() noexcept override {
    if (started_) {
      deinit_darkforces();
      darkforces_forget_block();
      started_ = false;
    }
  }

private:
  bool started_ = false;
  bool ended_ = false;
};

DarkForcesCore s_core;

const sdk::CoreInfo s_info = {
    .size = sizeof(sdk::CoreInfo),
    .sdk_version = sdk::kVersion,
    .name = "darkforces",
    .version = DARKFORCES_CORE_VERSION,
    .save_extension = "_darkforces.sav",
    .display_width = kWidth,
    .display_height = kHeight,
    .core = &s_core,
    .settings = nullptr,
    .setting_count = 0,
};

} // namespace

EMU_SDK_CORE(s_info)
