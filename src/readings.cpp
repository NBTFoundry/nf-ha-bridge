// SPDX-License-Identifier: MPL-2.0
#include "readings.hpp"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace ha_bridge {

// NBT Manager's docs/car-data-properties.tsv: the names and iDrive's JSON.
const char* const kCarDataNames[] = {
    "sensors.fuel",                         // {"fuel":{"range":%hu,"reserve":%d,"tanklevel":%hu}}
    "driving.displayRangeElectricVehicle",  // {"displayRangeElectricVehicle":%d}
    "driving.odometer",                     // {"odometer":%lu}
    "sensors.battery",                      // {"battery":%hu}
    "sensors.temperatureExterior",          // {"temperatureExterior":%1.1f}
    "sensors.temperatureInterior",          // {"temperatureInterior":%1.1f}
    "engine.temperature",                   // {"temperature":{"engine":%d,"oil":%d}}
    "driving.speedActual",                  // {"speedActual":%hu}
    "navigation.GPSPosition",               // {"GPSPosition":{"latitude":%f,"longitude":%f}}
    "sensors.doors",  // {"doors":{"driver":%hu,"passenger":%hu,"driverRear":%hu,"passengerRear":%hu}}
};
const size_t kCarDataNameCount = sizeof(kCarDataNames) / sizeof(kCarDataNames[0]);

namespace {

const char* const kKeys[kKeyCount] = {
    "fuel_level",          "fuel_range",          "electric_range",      "odometer",
    "battery",             "outside_temperature", "inside_temperature",  "coolant_temperature",
    "oil_temperature",     "speed",               "latitude",            "longitude",
    "doors_open",
};

// Where each value comes from, and what the car may give: iDrive passes on
// what the bus says when a value is not available, the field's highest
// number (65535, 255; nf-gauges saw it on a G31 with the engine off). Units
// as iDrive gives them: litres, km, km/h, degrees Celsius (unconfirmed in a
// car: README, "Car test").
struct Source {
  const char* name;
  const char* field;
  double low, high;
  int decimals;
};

const Source kSources[kKeyCount] = {
    {"sensors.fuel", "tanklevel", 0.0, 200.0, 0},
    {"sensors.fuel", "range", 0.0, 2500.0, 0},
    {"driving.displayRangeElectricVehicle", "displayRangeElectricVehicle", 0.0, 1000.0, 0},
    {"driving.odometer", "odometer", 1.0, 2000000.0, 0},
    {"sensors.battery", "battery", 0.0, 100.0, 0},
    {"sensors.temperatureExterior", "temperatureExterior", -60.0, 80.0, 1},
    {"sensors.temperatureInterior", "temperatureInterior", -60.0, 90.0, 1},
    {"engine.temperature", "engine", -60.0, 254.0, 0},
    {"engine.temperature", "oil", -60.0, 254.0, 0},
    {"driving.speedActual", "speedActual", 0.0, 400.0, 0},
    {"navigation.GPSPosition", "latitude", -90.0, 90.0, 6},
    {"navigation.GPSPosition", "longitude", -180.0, 180.0, 6},
    {"sensors.doors", NULL, 0.0, 4.0, 0},  // counted below
};

// A door: 0 shut, 1-3 open (unconfirmed in a car); anything else unknown.
const char* const kDoors[] = {"driver", "passenger", "driverRear", "passengerRear"};
const double kDoorMax = 3.0;

bool in_range(const Source& s, double v) {
  return v >= s.low && v <= s.high;
}

}  // namespace

const char* key_name(Key key) {
  const int k = static_cast<int>(key);
  return k >= 0 && k < kKeyCount ? kKeys[k] : "";
}

bool json_number(const char* text, const char* key, double* out) {
  const size_t k = strlen(key);
  for (const char* p = strchr(text, '"'); p; p = strchr(p + 1, '"')) {
    if (strncmp(p + 1, key, k) != 0 || p[1 + k] != '"') continue;
    const char* v = p + 2 + k;
    while (*v == ' ') ++v;
    if (*v != ':') continue;
    ++v;
    while (*v == ' ') ++v;
    char* end = NULL;
    const double d = strtod(v, &end);
    if (end == v || isnan(d) || isinf(d)) return false;
    *out = d;
    return true;
  }
  return false;
}

void read_all(ReadFn read, const void* context, Reading out[kKeyCount]) {
  // Each name once (sensors.fuel, engine.temperature and the position give two values).
  char texts[sizeof(kCarDataNames) / sizeof(kCarDataNames[0])][256];
  bool have[sizeof(kCarDataNames) / sizeof(kCarDataNames[0])];
  for (size_t i = 0; i < kCarDataNameCount; ++i) {
    have[i] = read(context, kCarDataNames[i], texts[i], sizeof(texts[i]));
  }
  for (int k = 0; k < kKeyCount; ++k) {
    const Source& s = kSources[k];
    out[k].valid = false;
    out[k].value = 0.0;
    const char* text = NULL;
    for (size_t i = 0; i < kCarDataNameCount; ++i) {
      if (have[i] && !strcmp(kCarDataNames[i], s.name)) text = texts[i];
    }
    if (!text) continue;
    if (k == kDoorsOpen) {
      int known = 0, open = 0;
      for (size_t d = 0; d < sizeof(kDoors) / sizeof(kDoors[0]); ++d) {
        double v = 0.0;
        if (!json_number(text, kDoors[d], &v) || v < 0.0 || v > kDoorMax) continue;
        ++known;
        if (v != 0.0) ++open;
      }
      // The front doors at least: a two-door car may not give the rear ones.
      out[k].valid = known >= 2;
      out[k].value = open;
      continue;
    }
    double v = 0.0;
    if (json_number(text, s.field, &v) && in_range(s, v)) {
      out[k].valid = true;
      out[k].value = v;
    }
  }
  // A position is both numbers, and never 0, 0 (no fix).
  const bool fix = out[kLatitude].valid && out[kLongitude].valid &&
                   (out[kLatitude].value != 0.0 || out[kLongitude].value != 0.0);
  out[kLatitude].valid = out[kLongitude].valid = fix;
}

bool format_value(Key key, double value, char* out, size_t size) {
  const int k = static_cast<int>(key);
  if (k < 0 || k >= kKeyCount || !size) return false;
  const int decimals = kSources[k].decimals;
  // No "-0" for a small negative number shown without decimals.
  const double scale = decimals == 6 ? 1e6 : decimals == 1 ? 10.0 : 1.0;
  double rounded = floor(value * scale + 0.5) / scale;
  if (rounded == 0.0) rounded = 0.0;
  const int n = snprintf(out, size, "%.*f", decimals, rounded);
  return n > 0 && static_cast<size_t>(n) < size;
}

bool format_row(Key key, double value, char* out, size_t size) {
  char number[32];
  if (!format_value(key, value, number, sizeof(number))) return false;
  const int n = snprintf(out, size, "%s=%s", key_name(key), number);
  return n > 0 && static_cast<size_t>(n) < size;
}

}  // namespace ha_bridge
