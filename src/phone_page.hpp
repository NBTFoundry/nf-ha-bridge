// SPDX-License-Identifier: MPL-2.0
/* The phone page (NBT Manager's capability `companion`): what the phone app
 * shows in the application's page, and the rows its Home Assistant link
 * reads. After a title and a sentence for the driver, a text widget holds
 * the marker kPhoneMarker; each text widget after it is one `key=value`
 * row (readings.hpp: a key, a number). The phone app reads nothing else. */
#ifndef HA_BRIDGE_PHONE_PAGE_HPP
#define HA_BRIDGE_PHONE_PAGE_HPP

#include "nbt/app/companion.hpp"
#include "readings.hpp"

namespace ha_bridge {

/* The rows' format: a new one gets a new marker. */
extern const char kPhoneMarker[];

/* Builds and publishes the page (written only when it changed); false on an
 * error. */
bool publish_phone_page(nbt::app::Companion& page, const Reading readings[kKeyCount]);

}  // namespace ha_bridge

#endif
