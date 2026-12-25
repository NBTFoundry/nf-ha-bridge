<!-- SPDX-License-Identifier: MPL-2.0 -->
<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/assets/logo-dark.svg">
    <img src="docs/assets/logo-light.svg" alt="NBTFoundry" height="44">
  </picture>
</p>

<h1 align="center">HA Bridge for NBT Manager</h1>

> **Warning: installing or modifying this software can brick your head unit. Recovery may require professional service or replacement, at your expense. Provided AS IS; use at your own risk, subject to applicable law.** [Read the risk and liability disclaimer](DISCLAIMER.md).

Your car's values in your Home Assistant: fuel level and range, electric
range, mileage, battery, temperatures, speed, position and open doors. An
application for [NBT Manager](https://github.com/NBTFoundry/manager) on the
[NBT App SDK](https://github.com/NBTFoundry/sdk); the
[NBT Manager phone app](https://github.com/NBTFoundry/mobile-app) carries the
values to Home Assistant.

**Supported head units:** BMW NBT EVO (iDrive 6). The [NBT](https://nbtfoundry.github.io/compatibility.html#original-nbt)
has a separate beta build: the same values, where its iDrive gives them.

Part of [NBTFoundry](https://github.com/NBTFoundry). Not affiliated with or
endorsed by BMW AG or the Home Assistant project. BMW, iDrive and NBT are
trademarks of BMW AG; Home Assistant is a trademark of the Open Home Foundation.

## How it works

- On the head unit, a background service reads iDrive's car data each second
  and puts it on the application's page in the phone app.
- The phone app, while it is linked to the car, reads that page every
  few seconds and sends the values to Home Assistant's REST API.
- Nothing leaves the phone unless you turn it on; the car itself never goes
  online.

## Set up Home Assistant

1. **Token.** In Home Assistant: your profile › Security › Long-lived access
   tokens › Create token. Copy it.
2. **Address.** Home Assistant must answer over HTTPS at an address the phone
   reaches on mobile data (the phone is on the car's Wi-Fi, without internet):
   Home Assistant Cloud, or your own domain with a certificate. Plain HTTP and
   local addresses are refused.
3. **Install** HA Bridge from the phone app's Apps tab. To keep it running
   whenever the car is on: Apps › HA Bridge › Start with the car.
4. **Phone.** More › Home Assistant: the address, the token, Test, then turn
   on Send the car's values. The token stays in the phone's secure storage.

Values arrive only while the car is awake and the phone app is open and
linked to it, every 5 seconds when they change and every 5 minutes anyway.
The phone app lets the car's link go 5 minutes after your last action on the
car (2 minutes after it leaves the screen), and never links by itself: open
the car in the app to send again. Home Assistant keeps the last values.

**In the background (Android).** With a phone app that has More › Home
Assistant › Keep sending in the background, turn that on to go on while you
use other apps. Open the car in the app once per drive; a notification then
shows what it does, with Stop. It goes on while the phone is locked (with an
older NBT Manager than 0.58.0 on the car it pauses until you unlock it) and
ends 10 minutes after the car stops giving values. On an iPhone, values are
sent only while the app is open.

## Entities

`<car>` is the car's name in the phone app, in lower case with `_` for other
characters (for example `sensor.my_bmw_battery`).

| Entity | Unit | Device class |
| --- | --- | --- |
| `sensor.<car>_fuel_level` | L | volume_storage |
| `sensor.<car>_fuel_range` | km | distance |
| `sensor.<car>_electric_range` | km | distance |
| `sensor.<car>_odometer` | km | distance (total increasing) |
| `sensor.<car>_battery` | % | battery |
| `sensor.<car>_outside_temperature`, `_inside_temperature`, `_coolant_temperature`, `_oil_temperature` | °C | temperature |
| `sensor.<car>_speed` | km/h | speed |
| `sensor.<car>_latitude`, `_longitude` | ° | |
| `sensor.<car>_doors_open` | doors | |
| `device_tracker.<car>` | `home`, `not_home` or the zone's name; position as `latitude`, `longitude` attributes (map card, history, a person's tracker) | |

- Units are as iDrive gives them: assumed metric whatever the car's display
  settings. Not checked in a car yet.
- A value iDrive does not have (no electric range on a petrol car, a sensor
  the car lacks, a name the NBT's iDrive may not give) is not sent,
  nor shown on the car's screen.
- `battery` is what iDrive reports as the battery level; `doors_open` counts
  the doors iDrive reports as not closed. Both readings are not confirmed in a
  car yet.

## The phone page

The service's page, in the phone app under the application, ends with a text
`nbt-ha=1` and then one text per value, `key=value` (`fuel_level=38`,
`latitude=48.137154`): the keys of the table above, numbers with a `.`. The
phone app reads those lines; other tools can too.

## Build

Coding agents: [AGENTS.md](AGENTS.md).

Needs the NBT App SDK next to this repository (`../sdk`, or `NBT_SDK_DIR`),
gcc, Python 3, and the X11, EGL and GLESv2 development files; Xvfb for the
tests.

```sh
make -j"$(nproc)" host test test-asan check-static-init   # host binary and tests
./build/nbt-ha-bridge-host                                 # on the desktop (X11); Escape closes it
```

The tests start the desktop build as NBT Manager does: a health check without
a window, the service with made-up car data and its phone page, then a launch
under Xvfb. The package test needs NBT Manager's checkout (`../manager`, or
`NBT_MGR_DIR`) with `nbt-verify` built (`make -C ../manager host`, or
`NBT_VERIFY`); it is skipped without, and the NBT's package with a
verifier older than `--platform`.

Head unit, with the NBT toolchain (`make -C ../sdk toolchain` once):

```sh
make -j"$(nproc)" module                              # build/nbt-ha-bridge.so
make vm-test                                          # in the SDK's VM
make APP_KEY=/path/to/apps-signing-key.pem package    # build/ha-bridge-<version>.nbt
```

The NBT (x86, the SDK's `docs/native-apps.md`) runs the same
sources: add `QNX_CPU=x86 BUILD_DIR=build/x86` to these three
(`build/x86/ha-bridge-<version>-x86.nbt`). Its GPU has no shader compiler, so
the UI kit draws the screen on the CPU. `vm-test` builds the SDK's runner,
which needs `QNX_ENV` and, for x86, `QNX_SCREEN_LIBDIR` (the unit's
libraries).

`release/package.args` describes the package: the id, the capabilities, the
car data it reads and the settings. `release/sdk.ref` is the SDK commit CI
and releases build against. `make text` writes `src/text.*` and `src/fonts`
from `text/`. `make notice` writes `legal/NOTICE.txt`; `make test` fails when
it lags.

## Layout

| Path | Contents |
| --- | --- |
| `src/main.cpp` | The bridge, the service's loop, the window and its loop |
| `src/readings.*` | Car data to values: the names read, their ranges, the `key=value` rows |
| `src/phone_page.*` | The page in the phone app |
| `src/screen.*` | The page on the iDrive screen |
| `text/`, `src/text.*`, `src/fonts/` | The texts in NBT Manager's languages and their Chinese, Japanese and Korean characters (`make text`) |
| `tests/` | The unit test (`readings_test.cpp`) and the tests of the desktop build and the package |
| `release/` | The package description, the SDK pin, the icon, the release notes |

## Your own key

Without NBTFoundry's apps key, sign with a key of your own and add it to your
car once (an NBT Manager with developer keys):

```sh
openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:3072 -out ~/.nbt/ha-bridge-key.pem  # keep it private
openssl pkey -in ~/.nbt/ha-bridge-key.pem -pubout -out release/developer-public.pem
make APP_KEY=~/.nbt/ha-bridge-key.pem package
```

- **On the car:** copy `release/developer-public.pem` to the phone; in the
  NBT Manager app, Car › Manage › Developer keys › Pick a key file, then
  confirm the same fingerprint on the car. Packages signed with that key then
  install from the phone.
- **Releases from CI:** the private key, base64, as `APPS_SIGNING_KEY` in the
  `release` environment, and `public-key: release/developer-public.pem` under
  `with:` in `.github/workflows/release.yml`.

## Releases

`.github/workflows/ci.yml` runs the host tests, the same under ASan/UBSan and
the head-unit builds on every push and pull request. A `vX.Y.Z` tag runs
`.github/workflows/release.yml`: NBT Manager's application release workflow
builds the payload, signs it with the apps key after a maintainer approves
the run (the `release` environment, secret `APPS_SIGNING_KEY`) and publishes
`ha-bridge-X.Y.Z.nbt` and `ha-bridge-X.Y.Z-x86.nbt` (the NBT, same
`release/package.args`), sequence `X*1000000 + Y*1000 + Z`. Before the tag, write
`release/notes/X.Y.Z.md`: what the release changes for a car owner (headings
`### New`, `### Improved`, `### Fixed`, `### Changed`, `### Good to know`). The
build fails without it, and it tops the release's page.

## License

Copyright (c) 2026 Fabien Poussin. Original code, tests, build scripts and
documentation are licensed under **MPL-2.0**; see [LICENSE](LICENSE).

Original NBTFoundry logos and artwork, the icon included (`release/icon.svg`,
[ICON-LICENSE.md](release/ICON-LICENSE.md)), are MPL-2.0; copyright permission
for artwork does not grant trademark rights or imply endorsement by BMW AG.

Builds link the SDK, whose UI kit brings LVGL (MIT) and its fonts (SIL Open
Font License 1.1), and the texts' Chinese, Japanese and Korean characters from Noto
Sans CJK (OFL-1.1); `legal/NOTICE.txt` carries their notices. See
[legal/README.md](legal/README.md) for third-party license notices.
