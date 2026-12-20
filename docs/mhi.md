# MHI air conditioner (`mhi`)

Controls a Mitsubishi Heavy Industries split air conditioner through the CNS socket on its indoor unit's control
board, and reads what the unit reports about itself. ESP32 only: the board must be the SPI device, with the AC as
the controller, which ESPHome's `spi` component does not do.

Tested on one unit: an SRK35ZS-W indoor unit, on Tinytronics' Universal Air Conditioning Controller (ESP32-S3).
Other MHI units with a CNS socket speak the same protocol as far as the community has seen; the values marked
"SRK35ZS-W" below were measured on that unit only.

## Wiring

The CNS socket carries +12 V, ground and three SPI lines. The AC is the bus controller and clocks a frame about 30 times
a second; the board answers in the same exchange. Use a board made for it: Tinytronics' controller, or the boards in
hberntsen's and absalom-muc's projects.

## Example

```yaml
mhi:
  id: ac
  mosi_pin: GPIO48
  miso_pin: GPIO34
  clk_pin: GPIO21

climate:
  - platform: mhi
    name: None

select:
  - platform: mhi
    vertical_vanes:
      name: Vanes up-down
    horizontal_vanes:
      name: Vanes left-right

switch:
  - platform: mhi
    active_mode:
      name: Active mode
    silent_mode:
      name: Silent mode
    three_d_auto:
      name: 3D Auto
```

A full configuration with every entity is in [`example.yaml`](../example.yaml).

## Hub: `mhi`

- **mosi_pin** (**Required**, pin): the line the AC sends on.
- **miso_pin** (**Required**, pin): the line the board answers on.
- **clk_pin** (**Required**, pin): the AC's clock. The bus has no chip select; the component finds the gap between
  frames by watching this pin with the RMT peripheral, so the ESP32 variant needs one (not the C2 or C61).
- **long_frame** (*Optional*, boolean): `true` (default) for the 33-byte frames of ZS-W and later units, `false` for
  the 20-byte frames of older ones. With short frames the left/right vanes and 3D Auto are not available.
- **external_temperature_sensor** (*Optional*, ID of a sensor): the room temperature the AC should regulate on
  instead of its own sensor, which sits under the ceiling. When the sensor becomes unavailable, the AC goes back to
  its own.

## Climate

`climate` platform `mhi`, with `mhi_id` if there is more than one hub. All the usual climate options apply.

- Modes: off, heat/cool (the unit's auto), cool, heat, dry, fan only.
- Fan modes: quiet (the remote's Ultra Low), low, medium, high, auto.
- Target temperature 18–30 °C in 1 °C steps.
- Current temperature: the AC's room temperature (frame byte DB3) through MHI's own table. It reads warm while the
  unit is off (about 2 °C high on the SRK35ZS-W), because the sensor sits in still air inside the casing.
- Action: heating, cooling, drying, fan or idle, from the compressor bit in the frame.

## Selects

- **vertical_vanes**: Up, Up/Center, Center/Down, Down, Swing.
- **horizontal_vanes**: Left, Left/Center, Center, Center/Right, Right, Wide, Spot, Swing.

Picking a position turns 3D Auto off.

## Switches

- **active_mode**: on (default), the board sends commands and asks for the values below; off, it only listens and
  the sensors that need asking go unknown. While a controller is active the remote's timers do not work, and the AC
  switches itself off a few minutes after an active controller goes quiet. Restore mode defaults to
  `RESTORE_DEFAULT_ON`.
- **silent_mode**: the outdoor unit's silent mode. The AC keeps it across power-off. A silent mode set with the
  remote cannot be cleared from the board, and the other way round.
- **three_d_auto**: 3D Auto, which moves both vanes by itself.

## Binary sensors

Read from every frame, so they change within a frame.

- **hot_start**: after a heating start, the indoor fan is held back until the coil is warm (about 1–2 minutes).
- **compressor**: the compressor runs.
- **compressor_demand**: this indoor unit calls for the compressor.
- **defrost**: the outdoor unit defrosts. Not yet seen during a real defrost.
- **heating**: the unit is on and heating.

## Sensors

Except `frame_errors`, `power` and `energy`, these are values the AC sends only when asked ("operation data"). The
component asks for the configured ones in turn, one at a time, so each refreshes every few seconds to a minute
depending on how many are configured. A value that has not been answered for five minutes goes unknown.

- **frame_errors**: frames that failed their checksum or were missed. Fewer than ten a day is normal.
- **internal_setpoint**: the setpoint the unit actually regulates to. On the SRK35ZS-W it is the target +2 °C in
  heating, +1 °C more with 3D Auto, and −1 °C in economy mode.
- **return_air_temperature**: the intake air, through MHI's table.
- **indoor_u_bend_temperature**, **indoor_gas_header_temperature**: the indoor coil's two thermistors.
- **humidity**: relative humidity of the intake air. 30 means "30 % or less"; in a heated room it sits there most of
  the time. Units without the sensor also answer 30.
- **indoor_fan_step**, **outdoor_fan_step**: fan speed steps, 0 = stopped.
- **run_energy**: the unit's own energy counter for the current run, in 0.25 kWh steps; resets at power-on.
- **indoor_run_hours**, **compressor_run_hours**: in steps of 100 h.
- **outdoor_air_temperature**: through MHI's table.
- **outdoor_coil_temperature**: the outdoor coil's thermistor.
- **outdoor_coil_fine_temperature**: a second, finer reading of the outdoor coil. Other projects call it the indoor
  capillary sensor; on the SRK35ZS-W it follows the outdoor coil at about three counts per count of the sensor
  above. The conversion is fitted on that unit only.
- **compressor_frequency**: in Hz.
- **current**: the outdoor unit's current, in A.
- **power**: current × 230 V, in VA.
- **energy**: power integrated since boot, in kWh.
- **discharge_pipe_temperature**: 30 means "30 °C or colder".
- **discharge_superheat**: in K.
- **expansion_valve**: the electronic expansion valve's opening, in pulses.
- **protection_state**: MHI's compressor protection number. 0 is normal; 4 (high-pressure control in heating) and
  8 (anti-frost) are routine; others point to a problem.

## What the unit does not report

The remote's high power, economy, night setback and allergen clear have no flag of their own: high power shows only
as indoor fan step 9, economy as fan code 0 with the internal setpoint 1 °C lower, night setback as a 10 °C target, allergen clear as
fan mode. The remote's timers are invisible on the bus. Any press on the remote clears the board's set-bits in the
frame; the values stay readable.

## How it works

The bus code follows hberntsen's [mhi-ac-ctrl-esp32](https://github.com/hberntsen/mhi-ac-ctrl-esp32): the ESP32's
SPI peripheral as the bus device with DMA, in its own task, and a chip-select signal generated from clock idle with the RMT
peripheral. Everything above it is written for this component. The protocol is from absalom-muc's
[notes](https://github.com/absalom-muc/MHI-AC-Trace/blob/main/SPI.md), the
[Wi-Fi module reference](https://github.com/blues-sechseck/Mitsubishi-WF-RAC-Integration/blob/main/docs/wf-rac-module-reference.md)
(hot start, humidity, defrost and compressor bits, the coil thermistor model, and MHI's air temperature tables via
[pywfrac](https://github.com/blues-sechseck/pywfrac)), and captures on an SRK35ZS-W.

Operation data is asked by putting a group in the board's DB6 and an item number in DB9, with DB10–DB12 = `FF FF FF`.
Group `0x80`, the one MHI's Wi-Fi module uses, reaches every item; the four item numbers both units have (`1E`, `1F`,
`80`, `81`) are asked in their own group (`0xC0` indoor, `0x40` outdoor), because group `0x80` returns both units'
answers for them. The component never sends a request with DB10 = `00`, which writes into the AC, except item `21`
for silent mode, and never asks for items `F1` or `F8` (settings registers).
