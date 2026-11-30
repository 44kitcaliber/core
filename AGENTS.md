# AGENTS.md

**core** — presentation-agnostic backend for Lerp: C++ Qt6 QML plugins (`settings-core/`), shared `LerpCore` QML services/plugins/schema/assets (`qml/LerpCore/`), and core CLI helpers (`bin/`).

## Map & Verify

| Area | Path | Verify |
| --- | --- | --- |
| C++ QML modules | `settings-core/` (`SettingsCore`, `LerpFiles`, `LerpPlugins`, `LerpSystem`) | `cd settings-core && sh build.sh --test` |
| Shared QML & schema | `qml/LerpCore/` (`Paths.qml`, services, `settings/schema/`, `plugins/`) | `sh tests/run.sh` |
| Helper scripts & CLI | `qml/LerpCore/assets/`, `bin/` | `sh -n qml/LerpCore/assets/*.sh && bash -n bin/*` |

Full offline gate: `sh tests/run.sh < /dev/null`.

## Anti-Slop Rules

- **No banners or prose walls**: never write `// ── ... ──`, `/* === ... === */`, or multi-sentence headers restating signatures.
- **Comment *why*, never *what***: brief one-liners only for non-obvious invariants, Qt/Wayland quirks, or ownership rules.
- **No impossible guards**: never write `typeof root !== "undefined"`, `typeof Qt !== "undefined"`, or null checks on same-module QML singletons.
- **Reuse shared helpers**: use `Paths.{asset,assetUrl,fileUrl,fromFileUrl}` in QML, `AppHelpers.runTool()` in built-in plugins, `qml/LerpCore/assets/_common.sh` in shell helpers, and `settings-core/src/{FileUtils,Json}.{h,cpp}` in C++.
- **Zero dead code**: remove unused properties, signals, methods, schema keys, and shims immediately instead of keeping pass-through wrappers.
- **No doc sprawl**: do not create new `.md` files unless asked. Keep diffs tight and warning-free.

## Invariants

1. **Presentation-agnostic core**: zero shell-specific UI chrome or brand-specific presentation strings in `LerpCore` or `settings-core`.
2. **One writer for `config.json`**: `SettingsStore` owns atomic writes; never write `config.json` from shell scripts directly.
3. **Atomic file writes**: write via `QSaveFile` or temp-file + `rename` — never `remove` the target before renaming.
4. **XDG paths only**: use `Paths.*` / `XdgDirs` / `${XDG_*:-...}`; zero personal paths or secrets.
5. **Evidence only**: run `sh tests/run.sh` before reporting done. Commit only when asked.
