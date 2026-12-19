# Changelog

## 1.0.1

### AutoIndicators 1.0.1 / RadioVolume 1.0.1
- Fix: with VISE's hot reload the settings were written into the hidden
  `plugins\.vise-hot` folder, so editing `plugins\<mod>\<mod>.ini` had no effect. Settings now
  always live in `plugins\AutoIndicators\AutoIndicators.ini` and
  `plugins\RadioVolume\RadioVolume.ini`; settings saved by 1.0.0 are moved there on first start.

## 1.0.0 — first release

### AutoIndicators 1.0.0
- Turn signals that follow the GPS route.
- Uses the game's own route data: only junctions the game marks on the route can signal,
  so plain curves never do.
- Separate thresholds for street junctions (25°), motorway / ramp forks — "keep left / right"
  (8°) and motorway exits and merges (3°).
- Signals 3.45 s ahead of the maneuver, between 29 and 138 m; off again once you are straight
  on the route. Holds the signal while stopped at traffic lights.
- `Ctrl+Shift+I` toggles it.
- Settings in `plugins\AutoIndicators\AutoIndicators.ini` and in VISE Menu.

### RadioVolume 1.0.0
- Hold the radio-wheel button (D-Pad Left / Q) and press Y / B (↑ / ↓) to change the radio
  volume, one level (10 %) per press.
- Volume slider under the game's radio panel, in the game's style, fading with the wheel; the
  label follows the game's language.
- Volume up / down buttons and keys in `plugins\RadioVolume\RadioVolume.ini` and in VISE Menu.
