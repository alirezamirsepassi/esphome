# ESPHome components

External components for [ESPHome](https://esphome.io).

| Component | What it does | Docs |
|---|---|---|
| [`mhi`](components/mhi) | Mitsubishi Heavy Industries air conditioners on their CNS service socket: climate, vanes, silent mode, and the values the unit reports about itself (coil and air temperatures, humidity, compressor, current) | [docs/mhi.md](docs/mhi.md) |

## Use

```yaml
external_components:
  - source: github://alirezamirsepassi/esphome
    components: [mhi]
```

A full configuration is in [example.yaml](example.yaml).

## Status

Written in December 2026 for an SRK35ZS-W indoor unit. Reports from other MHI models are welcome in the issues.

## Credits

The SPI bus code of `mhi` follows hberntsen's [mhi-ac-ctrl-esp32](https://github.com/hberntsen/mhi-ac-ctrl-esp32)
(MIT), which itself builds on absalom-muc's [MHI-AC-Ctrl](https://github.com/absalom-muc/MHI-AC-Ctrl). MHI's air
temperature tables are from [pywfrac](https://github.com/blues-sechseck/pywfrac) (MIT).

## Development

The components follow ESPHome's layout and checks, so a component folder can move into ESPHome unchanged.
`.clang-format` and the ruff settings in `pyproject.toml` are copied from ESPHome 2026.12.1.

```sh
ruff format components && ruff check components
clang-format -i components/*/*.h components/*/*.cpp
```

Build tests are in `tests/components/<name>/`, laid out as in ESPHome's repository. To compile one outside ESPHome's
tree, put its `common.yaml` under a minimal ESP32 config with
`external_components: [{source: {type: local, path: components}}]` and run `esphome compile`.

ESPHome's own lint runs from an ESPHome checkout: copy `components/<name>` to `esphome/components/` and
`tests/components/<name>` to `tests/components/`, then run `script/ci-custom.py` on those files.

On macOS with a Nix-provided Python, `uv pip install esphome` into a Python 3.12 or 3.13 venv failed on 2026-12-20:
`crcmod` built a 3.14 wheel. A venv on Python 3.14 installs cleanly.
