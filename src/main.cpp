// SPDX-License-Identifier: MPL-2.0
/* HA Bridge: the car's values (fuel, range, mileage, battery, temperatures,
 * speed, position, doors) on a phone page, where the NBT Manager phone app
 * reads them and sends them to the driver's Home Assistant.
 *
 * One executable, two processes (NBT Manager's docs/service-bridge.md):
 * - the service (NBT_ROLE=service, no screen): reads iDrive's car data each
 *   second and publishes the phone page; it runs on in the background, and
 *   alone when the application starts with the car;
 * - the application (on the screen): says what it does and shows the values.
 *   It has the phone page only when there is no service (an older NBT
 *   Manager): NBT Manager gives the page to the service. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "nbt/app/car_data.hpp"
#include "nbt/app/clock.hpp"
#include "nbt/app/companion.hpp"
#include "nbt/app/lifecycle.hpp"
#include "nbt/app/log.hpp"
#include "nbt/ui/text.hpp"
#include "nbt/ui/window.hpp"
#include "phone_page.hpp"
#include "readings.hpp"
#include "screen.hpp"

/* src/fonts (make text): the Chinese, Japanese and Korean characters of text/, on
 * the kit's Latin fonts. */
extern "C" const nbt_ui_font_set ha_bridge_fonts;

namespace {

using namespace ha_bridge;

const unsigned kReadMs = 1000;

void apply_settings(const nbt::app::Lifecycle& lifecycle) {
  nbt::app::log_set_debug(!strcmp(lifecycle.settings().get("debug_log", "off"), "on"));
}

bool read_car(const void* context, const char* name, char* value, size_t size) {
  return static_cast<const nbt::app::CarData*>(context)->read(name, value, size, NULL);
}

int count_valid(const Reading readings[kKeyCount]) {
  int n = 0;
  for (int k = 0; k < kKeyCount; ++k) n += readings[k].valid ? 1 : 0;
  return n;
}

/* Logged when the number of values changes (not each second). */
void log_count(int count, int* logged) {
  if (count == *logged) return;
  *logged = count;
  nbt::app::log_info("car data: %d values", count);
}

/* The service: car data to the phone page, each second, until asked to stop. */
int run_service(nbt::app::Lifecycle& lifecycle, const nbt::app::CarData& car, bool have_car,
                nbt::app::Companion& phone) {
  nbt::ui::set_language(nbt::ui::language_from_code(lifecycle.language()));
  nbt::app::log_info("ready, service, caps %s", lifecycle.bridge_caps());
  if (!lifecycle.send_ready()) return 1;
  int logged = -1;
  bool page_written = false;
  uint64_t next_read = 0;
  while (!lifecycle.stopping()) {
    const uint64_t now = nbt::app::monotonic_ms();
    if (now >= next_read) {
      next_read = now + kReadMs;
      Reading readings[kKeyCount];
      if (have_car) {
        read_all(read_car, &car, readings);
      } else {
        memset(readings, 0, sizeof(readings));
      }
      log_count(count_valid(readings), &logged);
      if (phone.available()) {
        const bool written = publish_phone_page(phone, readings);
        if (written != page_written) nbt::app::log_info("phone page %s", written ? "written" : "not written");
        page_written = written;
      }
    }
    bool changed = false;
    lifecycle.tick(now, "Running", &changed);
    if (changed) apply_settings(lifecycle);
    usleep(200 * 1000);
  }
  lifecycle.close_fds();
  return 0;
}

/* A health check draws the screen once waiting and once with values, off
 * screen, so the check covers it; the digests go to the log. */
void draw_all(nbt::ui::Window& window, uint64_t now) {
  Reading readings[kKeyCount];
  memset(readings, 0, sizeof(readings));
  for (int pass = 0; pass < 2; ++pass) {
    if (pass == 1) {
      for (int k = 0; k < kKeyCount; ++k) {
        readings[k].valid = true;
        readings[k].value = k == kLatitude ? 48.137154 : k == kLongitude ? 11.576124 : 10.0 * (k + 1);
      }
    }
    ValueRows rows;
    nbt::ui::Page page;
    fill_screen(readings, rows, page);
    window.show(page, now);
    nbt::app::log_info("page %s %08x", pass ? "values" : "waiting", window.frame().digest());
  }
}

/* The application on the screen. */
int run_screen(nbt::app::Lifecycle& lifecycle, const nbt::app::CarData& car, bool have_car,
               nbt::app::Companion& phone) {
  nbt::app::log_stage("window");
  nbt::ui::Window window;
  const nbt::ui::WindowConfig look = {"HA Bridge", 0, 0, false, &ha_bridge_fonts, 0};
  if (!window.open(lifecycle, look)) return 1;
  if (!window.has_window()) draw_all(window, nbt::app::monotonic_ms());
  nbt::app::log_info("ready, %dx%d, caps %s", window.width(), window.height(), lifecycle.bridge_caps());
  if (!lifecycle.send_ready()) return 1;
  nbt::app::log_stage("running");

  Reading readings[kKeyCount];
  memset(readings, 0, sizeof(readings));
  ValueRows rows;
  nbt::ui::Page page;
  fill_screen(readings, rows, page);
  int logged = -1;
  uint64_t next_read = 0;
  while (!lifecycle.stopping()) {
    const uint64_t now = nbt::app::monotonic_ms();
    window.poll(now);
    if (now >= next_read) {
      next_read = now + kReadMs;
      if (have_car) read_all(read_car, &car, readings);
      log_count(count_valid(readings), &logged);
      const size_t focus = page.focus;
      fill_screen(readings, rows, page);
      page.focus = focus < page.slots() ? focus : 0;
      if (phone.available()) (void)publish_phone_page(phone, readings);
    }
    for (nbt::ui::NavEvent event; window.next(now, &event);) {
      const nbt::ui::Action action = window.handle(page, event);
      if (action.kind == nbt::ui::Action::kQuit) {
        nbt::app::log_info("BACK held: closing");
        lifecycle.request_stop();
      }
    }

    char status[24];
    const int count = count_valid(readings);
    if (count) {
      snprintf(status, sizeof(status), "%d values", count);
    } else {
      snprintf(status, sizeof(status), "Waiting");
    }
    bool changed = false;
    lifecycle.tick(now, status, &changed);
    if (changed) apply_settings(lifecycle);
    (void)lifecycle.consume_show_requested();

    window.show(page, now);
    window.wait(250);
  }

  nbt::app::log_stage("closing");
  window.close();
  lifecycle.close_fds();
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  /* The bridge: NBT Manager's descriptors, the launch mode, the role, the
   * settings, the language and the theme. */
  nbt::app::log_init("ha-bridge");
  nbt::app::Lifecycle lifecycle;
  const int started = lifecycle.init(argc, argv);
  if (started != 0) return started;
  nbt::app::log_install_crash_handlers();
  apply_settings(lifecycle);

  nbt::app::CarData car;
  const bool have_car = car.init();
  if (!have_car) nbt::app::log_info("no car data (capability car-data not granted)");
  nbt::app::Companion phone;
  if (phone.init()) nbt::app::log_info("phone page on");

  if (lifecycle.is_service()) return run_service(lifecycle, car, have_car, phone);
  return run_screen(lifecycle, car, have_car, phone);
}
