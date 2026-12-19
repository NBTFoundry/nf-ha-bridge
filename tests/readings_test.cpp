// SPDX-License-Identifier: MPL-2.0
/* The car's values: iDrive's car data in, checked values and the phone
 * page's rows out. A plain program: it fails with a message. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "readings.hpp"

using namespace ha_bridge;

namespace {

int failures = 0;

void check(bool ok, const char* what, int line) {
  if (!ok) {
    fprintf(stderr, "readings_test.cpp:%d: %s\n", line, what);
    ++failures;
  }
}
#define CHECK(x) check((x), #x, __LINE__)

/* A made-up car: name -> iDrive's text. */
struct Car {
  const char* names[16];
  const char* values[16];
  int count;
};

bool read_car(const void* context, const char* name, char* value, size_t size) {
  const Car* car = static_cast<const Car*>(context);
  for (int i = 0; i < car->count; ++i) {
    if (!strcmp(car->names[i], name)) {
      snprintf(value, size, "%s", car->values[i]);
      return true;
    }
  }
  return false;
}

void add(Car& car, const char* name, const char* value) {
  car.names[car.count] = name;
  car.values[car.count] = value;
  ++car.count;
}

bool near(double a, double b) {
  return fabs(a - b) < 1e-9;
}

void test_json_number() {
  double v = 0;
  CHECK(json_number("{\"fuel\":{\"range\":420,\"reserve\":0,\"tanklevel\":38}}", "tanklevel", &v) && near(v, 38));
  CHECK(json_number("{\"fuel\":{\"range\":420,\"reserve\":0,\"tanklevel\":38}}", "range", &v) && near(v, 420));
  CHECK(json_number("{\"temperatureExterior\" : -3.5}", "temperatureExterior", &v) && near(v, -3.5));
  CHECK(!json_number("{\"temperatureExterior\":}", "temperatureExterior", &v));
  CHECK(!json_number("{\"other\":1}", "temperatureExterior", &v));
  // A key that only starts the same is another key.
  CHECK(!json_number("{\"rangeX\":1}", "range", &v));
}

void test_a_whole_car() {
  Car car = {{0}, {0}, 0};
  add(car, "sensors.fuel", "{\"fuel\":{\"range\":420,\"reserve\":0,\"tanklevel\":38}}");
  add(car, "driving.odometer", "{\"odometer\":123456}");
  add(car, "sensors.battery", "{\"battery\":82}");
  add(car, "sensors.temperatureExterior", "{\"temperatureExterior\":-3.5}");
  add(car, "sensors.temperatureInterior", "{\"temperatureInterior\":21.0}");
  add(car, "engine.temperature", "{\"temperature\":{\"engine\":90,\"oil\":104}}");
  add(car, "driving.speedActual", "{\"speedActual\":0}");
  add(car, "navigation.GPSPosition", "{\"GPSPosition\":{\"latitude\":48.137154,\"longitude\":11.576124}}");
  add(car, "sensors.doors", "{\"doors\":{\"driver\":1,\"passenger\":0,\"driverRear\":0,\"passengerRear\":0}}");
  Reading r[kKeyCount];
  read_all(read_car, &car, r);
  CHECK(r[kFuelLevel].valid && near(r[kFuelLevel].value, 38));
  CHECK(r[kFuelRange].valid && near(r[kFuelRange].value, 420));
  CHECK(!r[kElectricRange].valid);  // not given
  CHECK(r[kOdometer].valid && near(r[kOdometer].value, 123456));
  CHECK(r[kBattery].valid && near(r[kBattery].value, 82));
  CHECK(r[kOutsideTemperature].valid && near(r[kOutsideTemperature].value, -3.5));
  CHECK(r[kInsideTemperature].valid && near(r[kInsideTemperature].value, 21));
  CHECK(r[kCoolantTemperature].valid && near(r[kCoolantTemperature].value, 90));
  CHECK(r[kOilTemperature].valid && near(r[kOilTemperature].value, 104));
  CHECK(r[kSpeed].valid && near(r[kSpeed].value, 0));
  CHECK(r[kLatitude].valid && near(r[kLatitude].value, 48.137154));
  CHECK(r[kLongitude].valid && near(r[kLongitude].value, 11.576124));
  CHECK(r[kDoorsOpen].valid && near(r[kDoorsOpen].value, 1));

  char row[64];
  CHECK(format_row(kFuelLevel, 38, row, sizeof(row)) && !strcmp(row, "fuel_level=38"));
  CHECK(format_row(kOutsideTemperature, -3.5, row, sizeof(row)) && !strcmp(row, "outside_temperature=-3.5"));
  CHECK(format_row(kLatitude, 48.137154, row, sizeof(row)) && !strcmp(row, "latitude=48.137154"));
  CHECK(format_row(kLongitude, -0.0000001, row, sizeof(row)) && !strcmp(row, "longitude=0.000000"));
  CHECK(format_row(kOutsideTemperature, -0.01, row, sizeof(row)) && !strcmp(row, "outside_temperature=0.0"));
  CHECK(!format_row(kOdometer, 123456, row, 8));  // does not fit
}

void test_not_available() {
  // What iDrive passes on when the bus has no value: the field's highest number.
  Car car = {{0}, {0}, 0};
  add(car, "sensors.fuel", "{\"fuel\":{\"range\":65535,\"reserve\":0,\"tanklevel\":255}}");
  add(car, "sensors.battery", "{\"battery\":255}");
  add(car, "engine.temperature", "{\"temperature\":{\"engine\":255,\"oil\":-40}}");
  add(car, "driving.speedActual", "{\"speedActual\":65535}");
  add(car, "driving.odometer", "{\"odometer\":0}");
  add(car, "navigation.GPSPosition", "{\"GPSPosition\":{\"latitude\":0.000000,\"longitude\":0.000000}}");
  add(car, "sensors.doors", "{\"doors\":{\"driver\":255,\"passenger\":0,\"driverRear\":65535,\"passengerRear\":0}}");
  Reading r[kKeyCount];
  read_all(read_car, &car, r);
  CHECK(!r[kFuelLevel].valid);
  CHECK(!r[kFuelRange].valid);
  CHECK(!r[kBattery].valid);
  CHECK(!r[kCoolantTemperature].valid);
  CHECK(r[kOilTemperature].valid && near(r[kOilTemperature].value, -40));
  CHECK(!r[kSpeed].valid);
  CHECK(!r[kOdometer].valid);
  CHECK(!r[kLatitude].valid && !r[kLongitude].valid);  // no fix
  CHECK(r[kDoorsOpen].valid && near(r[kDoorsOpen].value, 0));  // the two known doors are shut

  // One number of a position is no position.
  Car half = {{0}, {0}, 0};
  add(half, "navigation.GPSPosition", "{\"GPSPosition\":{\"latitude\":48.1}}");
  read_all(read_car, &half, r);
  CHECK(!r[kLatitude].valid && !r[kLongitude].valid);
  // Nothing at all.
  Car none = {{0}, {0}, 0};
  read_all(read_car, &none, r);
  for (int k = 0; k < kKeyCount; ++k) CHECK(!r[k].valid);
}

void test_keys() {
  // The phone app's keys: never renamed.
  const char* const expected[kKeyCount] = {
      "fuel_level", "fuel_range", "electric_range",      "odometer",           "battery",
      "outside_temperature", "inside_temperature", "coolant_temperature", "oil_temperature",
      "speed",      "latitude",   "longitude",           "doors_open"};
  for (int k = 0; k < kKeyCount; ++k) CHECK(!strcmp(key_name(static_cast<Key>(k)), expected[k]));
  CHECK(!strcmp(key_name(kKeyCount), ""));
  CHECK(kCarDataNameCount <= 16);  // NBT Manager's limit for bridge-cds
}

}  // namespace

int main() {
  test_json_number();
  test_a_whole_car();
  test_not_available();
  test_keys();
  if (failures) {
    fprintf(stderr, "readings_test: %d failed\n", failures);
    return 1;
  }
  printf("readings_test: OK\n");
  return 0;
}
