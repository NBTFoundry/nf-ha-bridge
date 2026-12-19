// SPDX-License-Identifier: MPL-2.0
/* HA Bridge: the least an NBT Manager application does, on the NBT App SDK. It
 * opens its window and shows a page in NBT Manager's look (the SDK's UI kit:
 * the manager's theme, language and controls), sends its heartbeat and
 * status, follows its settings and stops when asked or on a long BACK hold.
 * Keep the order of main(); put the application where the comments say. */
#include <string.h>

#include "nbt/app/clock.hpp"
#include "nbt/app/lifecycle.hpp"
#include "nbt/app/log.hpp"
#include "nbt/ui/kit_text.hpp"
#include "nbt/ui/window.hpp"

namespace {

void apply_settings(const nbt::app::Lifecycle& lifecycle) {
  nbt::app::log_set_debug(!strcmp(lifecycle.settings().get("debug_log", "off"), "on"));
}

}  // namespace

int main(int argc, char** argv) {
  /* 1. The bridge: NBT Manager's descriptors, the launch mode, the settings,
   * the language and the theme. */
  nbt::app::log_init("ha-bridge");
  nbt::app::Lifecycle lifecycle;
  const int started = lifecycle.init(argc, argv);
  if (started != 0) return started;
  nbt::app::log_install_crash_handlers();
  apply_settings(lifecycle);

  /* 2. The window on a user launch; a health check (after an install or an
   * update) has no screen and no input, and draws off screen. */
  nbt::ui::Window window;
  const nbt::ui::WindowConfig look = {"HA Bridge", 0, 0, false, NULL, 0};
  if (!window.open(lifecycle, look)) return 1;

  /* 3. Load here what the application needs, also in a health check, so the
   * check covers it; then ready, within 5 seconds of the start. */
  nbt::app::log_info("ready, %dx%d, caps %s", window.width(), window.height(), lifecycle.bridge_caps());
  if (!lifecycle.send_ready()) return 1;

  /* 4. The loop: input as actions, the application, the heartbeat with the
   * status line and the settings, the page drawn where it changed, then sleep
   * until input comes. A page (nbt/ui/page.hpp) holds a title, lines, a
   * list, a wait, a dialog: the SDK's docs/ui.md and the examples show them. */
  nbt::ui::Page page;
  page.title = "HA Bridge";
  page.add_line(nbt::ui::kit::word(nbt::ui::kit::K_NOTHING));
  page.hint = nbt::ui::kit::word(nbt::ui::kit::K_HOLD_BACK_HINT);
  while (!lifecycle.stopping()) {
    const uint64_t now = nbt::app::monotonic_ms();
    window.poll(now);
    for (nbt::ui::NavEvent event; window.next(now, &event);) {
      const nbt::ui::Action action = window.handle(page, event);
      if (action.kind == nbt::ui::Action::kQuit) {
        nbt::app::log_info("BACK held: closing");
        lifecycle.request_stop();
      }
    }

    bool changed = false;
    lifecycle.tick(now, "Running", &changed); /* the status: at most 24 ASCII characters */
    if (changed) apply_settings(lifecycle);
    (void)lifecycle.consume_show_requested();

    window.show(page, now);
    window.wait(1000);
  }

  /* 5. A clean end: status 0 when asked to stop. */
  window.close();
  lifecycle.close_fds();
  return 0;
}
