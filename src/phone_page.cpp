// SPDX-License-Identifier: MPL-2.0
#include "phone_page.hpp"

#include "text.hpp"

namespace ha_bridge {

const char kPhoneMarker[] = "nbt-ha=1";

bool publish_phone_page(nbt::app::Companion& page, const Reading readings[kKeyCount]) {
  page.begin();
  bool ok = page.title("HA Bridge") && page.text(tr(T_PHONE_INTRO));
  bool any = false;
  for (int k = 0; k < kKeyCount; ++k) any = any || readings[k].valid;
  if (!any) ok = page.text(tr(T_PHONE_WAITING)) && ok;
  ok = page.text(kPhoneMarker) && ok;
  for (int k = 0; k < kKeyCount; ++k) {
    char row[64];
    if (readings[k].valid && format_row(static_cast<Key>(k), readings[k].value, row, sizeof(row))) {
      ok = page.text(row) && ok;
    }
  }
  return page.publish() && ok;
}

}  // namespace ha_bridge
