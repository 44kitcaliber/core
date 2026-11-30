# core

Shared, presentation-agnostic backend for the Lerp Wayland desktop, consumed by [`mac`](https://github.com/thelerp/mac) and [`lerp`](https://github.com/thelerp/lerp).

| Path | Contents |
| --- | --- |
| `settings-core/` | C++17/Qt6 QML modules (`SettingsCore`, `LerpFiles`, `LerpPlugins`, `LerpSystem`) and `lerp-icon-cache` |
| `qml/LerpCore/` | Shared QML services, plugin host & built-ins, settings schema, helper scripts, and `lib/` |
| `bin/` | Core CLI helpers (`lerp-appearance`, `lerp-keybinds`, `lerp-monitor`, `lerp-plugin`, `lerp-share`, `lerp-window`, `lerp-workspace`) |

## Install

Install the C++ modules and `LerpCore` into `${XDG_DATA_HOME:-$HOME/.local/share}/lerp/qml`:

```sh
sh scripts/install-core.sh
```

Shells add that directory to `QML_IMPORT_PATH` and use `import LerpCore` and `import SettingsCore`.

## Test

```sh
sh tests/run.sh
```

## License

GNU General Public License v3.0 or later (`GPL-3.0-or-later`); see [`LICENSE`](LICENSE), [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md), and [`LICENSES/`](LICENSES/).
