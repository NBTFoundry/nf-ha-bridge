// SPDX-License-Identifier: MPL-2.0
/* The application's one screen: what it does, where to set it up, and the
 * values it passes on now. */
#ifndef HA_BRIDGE_SCREEN_HPP
#define HA_BRIDGE_SCREEN_HPP

#include "nbt/ui/page.hpp"
#include "readings.hpp"

namespace ha_bridge {

/* One row per value; the position takes both of its numbers. */
typedef nbt::ui::ItemList<kKeyCount> ValueRows;

/* Fills `page` (its title, lines and hint; `rows` as its items) from
 * `readings`. */
void fill_screen(const Reading readings[kKeyCount], ValueRows& rows, nbt::ui::Page& page);

/* The value as the screen shows it, with its unit ("45 l", "5.5 °C"). */
bool display_value(Key key, double value, char* out, size_t size);

}  // namespace ha_bridge

#endif
