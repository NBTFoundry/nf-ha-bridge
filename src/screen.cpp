// SPDX-License-Identifier: MPL-2.0
#include "screen.hpp"

#include <stdio.h>

#include "nbt/ui/kit_text.hpp"
#include "text.hpp"

namespace ha_bridge {

namespace {

struct Row {
  Key key;
  TextId label;
  const char* unit;
};

// The screen's order; the position is one row (latitude, then longitude).
const Row kRows[] = {
    {kFuelLevel, T_FUEL_LEVEL, " l"},
    {kFuelRange, T_FUEL_RANGE, " km"},
    {kElectricRange, T_ELECTRIC_RANGE, " km"},
    {kOdometer, T_ODOMETER, " km"},
    {kBattery, T_BATTERY, " %"},
    {kOutsideTemperature, T_OUTSIDE_TEMPERATURE, " \xc2\xb0" "C"},
    {kInsideTemperature, T_INSIDE_TEMPERATURE, " \xc2\xb0" "C"},
    {kCoolantTemperature, T_COOLANT_TEMPERATURE, " \xc2\xb0" "C"},
    {kOilTemperature, T_OIL_TEMPERATURE, " \xc2\xb0" "C"},
    {kSpeed, T_SPEED, " km/h"},
    {kLatitude, T_POSITION, ""},
    {kDoorsOpen, T_DOORS_OPEN, ""},
};

const char* unit_of(Key key) {
  for (size_t i = 0; i < sizeof(kRows) / sizeof(kRows[0]); ++i) {
    if (kRows[i].key == key) return kRows[i].unit;
  }
  return "";
}

}  // namespace

bool display_value(Key key, double value, char* out, size_t size) {
  char number[32];
  if (!format_value(key, value, number, sizeof(number))) return false;
  const int n = snprintf(out, size, "%s%s", number, unit_of(key));
  return n > 0 && static_cast<size_t>(n) < size;
}

void fill_screen(const Reading readings[kKeyCount], ValueRows& rows, nbt::ui::Page& page) {
  page = nbt::ui::Page();
  page.title = "HA Bridge";
  page.add_line(tr(T_INTRO));
  page.add_line(tr(T_SETUP));
  page.add_line(tr(T_BACKGROUND));
  rows.clear();
  for (size_t i = 0; i < sizeof(kRows) / sizeof(kRows[0]); ++i) {
    const Row& r = kRows[i];
    if (!readings[r.key].valid) continue;
    char value[80];
    if (r.key == kLatitude) {
      char lat[32], lon[32];
      if (!format_value(kLatitude, readings[kLatitude].value, lat, sizeof(lat)) ||
          !format_value(kLongitude, readings[kLongitude].value, lon, sizeof(lon))) {
        continue;
      }
      snprintf(value, sizeof(value), "%s, %s", lat, lon);
    } else if (!display_value(r.key, readings[r.key].value, value, sizeof(value))) {
      continue;
    }
    rows.add(tr(r.label), nbt::ui::kItemEntry, value);
  }
  if (rows.count()) {
    page.items = &rows;
  } else {
    page.add_line(tr(T_WAITING));
  }
  page.hint = nbt::ui::kit::word(nbt::ui::kit::K_HOLD_BACK_HINT);
}

}  // namespace ha_bridge
