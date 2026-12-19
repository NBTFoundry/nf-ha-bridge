// SPDX-License-Identifier: MPL-2.0
/* The car's values HA Bridge passes on: read from iDrive's car data (NBT
 * Manager's capability `car-data`), checked, and written as `key=value`
 * rows for the phone app. No screen, no LVGL: the unit test builds this
 * file alone. */
#ifndef HA_BRIDGE_READINGS_HPP
#define HA_BRIDGE_READINGS_HPP

#include <stddef.h>

namespace ha_bridge {

/* The values, in the order the screen and the phone page list them. The
 * keys (key_name) are the phone app's: never rename one. */
enum Key {
  kFuelLevel,
  kFuelRange,
  kElectricRange,
  kOdometer,
  kBattery,
  kOutsideTemperature,
  kInsideTemperature,
  kCoolantTemperature,
  kOilTemperature,
  kSpeed,
  kLatitude,
  kLongitude,
  kDoorsOpen,
  kKeyCount
};

struct Reading {
  bool valid;
  double value;
};

/* The car-data names release/package.args declares (--bridge-cds), with
 * iDrive's JSON for each in readings.cpp. */
extern const char* const kCarDataNames[];
extern const size_t kCarDataNameCount;

/* "fuel_level", ...; "" out of range. */
const char* key_name(Key key);

/* Reads car-data `name` into `value` (`size` bytes, NUL terminated); false
 * when there is no value (yet). */
typedef bool (*ReadFn)(const void* context, const char* name, char* value, size_t size);

/* Every value the car gives now, checked: one it does not have, or gives as
 * "not available" (iDrive passes on the field's highest number), stays
 * invalid. */
void read_all(ReadFn read, const void* context, Reading out[kKeyCount]);

/* The number after "key": in iDrive's JSON text (the first such key). */
bool json_number(const char* text, const char* key, double* out);

/* The value as the phone page carries it ("45", "5.5", "48.856613"): a
 * number with the key's decimals. False when it does not fit. */
bool format_value(Key key, double value, char* out, size_t size);
/* "key=value"; false when it does not fit. */
bool format_row(Key key, double value, char* out, size_t size);

}  // namespace ha_bridge

#endif
