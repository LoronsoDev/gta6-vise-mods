# Changelog

## Unreleased

### RadioVolume
- The volume is kept for the next start: when the radio wheel closes, it is written to the game's
  own settings and the game saves them. If they are not where expected, nothing is written and
  vise.log says so.
- Works in Tequila's native mode, where the game's module is `tequila.exe`.

## 1.2.1

### AutoIndicators 1.0.2, RealisticDamage 1.0.2, ImmersiveLights 1.0.1
- Fix: no longer refuses to start when a VISE setup names one of the game functions it uses differently
  ("… is not 0x… on this build; not starting" in vise.log). The mods call those functions by
  their id, so the name check is now only a note in the log; the game version check stays.

RadioVolume is unchanged.

## 1.2.0

### ImmersiveLights 1.0.0 — new
- Brake lights held while your car stands still with the engine running, as a driver holds the
  brake at a red light.
- `Ctrl+Shift+L` toggles it; settings in `plugins\ImmersiveLights\ImmersiveLights.ini` and in
  VISE Menu.

### RealisticDamage 1.0.1
- Gentler default deformation: your car 2× (was 2.25×), other cars 3× (was 3.5×). Settings you
  already saved are kept.

The other mods are unchanged.

## 1.1.0

### RealisticDamage 1.0.0 — new
- Softer bodywork: your car crumples about 2.25× and every other car around you about 3.5× as
  much as in the base game (separate settings, 0.5–20×). Each model keeps its own stiffness.
- Bumpers, doors and bonnets can come off; wheels can bend and break off.
- Damaged engines keep failing: under the game's damage warning (70 %) an engine wears down while
  it runs (slower idling, faster at speed; 7 minutes by default), hangs on for a 15 s last gasp,
  then dies the game's way — stopped, no fire, no restart until the car is repaired.
- Mission cars are left alone unless you turn that on.
- `Ctrl+Shift+D` toggles it; settings in `plugins\RealisticDamage\RealisticDamage.ini` and in
  VISE Menu.

AutoIndicators and RadioVolume are unchanged (1.0.1).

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
