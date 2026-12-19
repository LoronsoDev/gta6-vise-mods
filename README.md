# LoronsoDev mods for GTA VI (VISE)

Two small quality-of-life mods for GTA VI **1.0.2.1** running on a larp-based runner with
**VISE** (tested: larp-more-better 0.7.0-hotfix2 + VISE 0.9.0).

| Mod | What it does |
|---|---|
| **AutoIndicators** | Turn signals that follow the GPS: the indicator for the next turn, exit or fork comes on a few seconds before it and goes off once you are through. |
| **RadioVolume** | Change the car radio volume without a menu: hold the radio-wheel button and press up / down. A volume slider is drawn under the game's radio panel, in the game's style. |

*[Español más abajo](#español)*

---

## English

### Requirements
- GTA VI 1.0.2.1 on a larp-based runner (larp, larp-more-better, VODKA, LarpCity, …)
- [VISE](https://github.com/letilav0/VISE) 0.8.0 or newer, installed in the runner's folder
  (the folder with `larp.exe`, `vise_core.dll` and `xinput1_4.dll`)

### Install
1. Close the game.
2. Extract the zip **into the VISE folder** (the one with `vise_core.dll`).
   You should get `plugins\AutoIndicators.asi`, `plugins\RadioVolume.asi` and
   `scripts\radio_volume_ui.luau` (RadioVolume only).
3. Start the game. `vise.log` in the same folder shows `AutoIndicators 1.0.0 loaded` and
   `RadioVolume 1.0.0 loaded`.

### Use
**AutoIndicators** — set a GPS destination and drive. Nothing to press.
`Ctrl+Shift+I` switches it on and off.

**RadioVolume** — in a vehicle, hold the radio-wheel button and press:

| | Hold | Volume up | Volume down |
|---|---|---|---|
| Controller | D-Pad Left | Y | B |
| Keyboard | Q | ↑ | ↓ |

### Settings
Each mod writes its settings file the first time the game starts, with comments:
- `plugins\AutoIndicators\AutoIndicators.ini` — how early to signal, the angles for street
  junctions / motorway forks / exits, swap sides…
- `plugins\RadioVolume\RadioVolume.ini` — volume up / down buttons and keys.

Edit and save **while the game runs**: changes apply within about 2 seconds.
With **VISE Menu** installed, the same settings are in the menu (F4 / Insert) under
**Extensions & Custom Menus → Auto Indicators / Radio Volume**, saved to the .ini at once.

### Uninstall
Delete `plugins\AutoIndicators.asi`, `plugins\RadioVolume.asi`, `scripts\radio_volume_ui.luau`
and the `plugins\AutoIndicators` and `plugins\RadioVolume` folders.

### Good to know
- **AutoIndicators only reads** game memory (the GPS route, read-only and guarded). It checks the
  data against the game's own functions on every route and falls back to the route's shape if
  anything does not match.
- **RadioVolume writes one value**: the game's media volume (0–10), and only after reading it
  back as a valid volume with the radio wheel open. If the values do not look right (another game
  version), it switches itself off and says so in `vise.log`. Volume changes made this way are not
  saved into the game's settings.
- Text follows the game's language. While VISE has not loaded the game's own font, words with
  letters the fallback font lacks (ä, ł, Cyrillic, CJK) show the percentage only.
- Both mods are for **game version 1.0.2.1** only and refuse to start on anything else.

### Troubleshooting
Look in `vise.log` (next to `vise_core.dll`):
- `AutoIndicators: GPS slot layout did not check out` — it is using the fallback.
- `RadioVolume: turned off for this session: …` — the volume could not be read safely.
- `radio_volume_ui: game language id N` — the language the label uses.

---

## Español

### Requisitos
- GTA VI 1.0.2.1 en un runner basado en larp (larp, larp-more-better, VODKA, LarpCity…)
- [VISE](https://github.com/letilav0/VISE) 0.8.0 o superior, instalado en la carpeta del runner
  (la que tiene `larp.exe`, `vise_core.dll` y `xinput1_4.dll`)

### Instalación
1. Cierra el juego.
2. Descomprime el zip **en la carpeta de VISE** (la que tiene `vise_core.dll`).
   Quedarán `plugins\AutoIndicators.asi`, `plugins\RadioVolume.asi` y
   `scripts\radio_volume_ui.luau` (este solo en RadioVolume).
3. Arranca el juego. En `vise.log`, en esa misma carpeta, saldrá `AutoIndicators 1.0.0 loaded` y
   `RadioVolume 1.0.0 loaded`.

### Uso
**AutoIndicators** — pon un destino en el GPS y conduce. No hay que pulsar nada.
`Ctrl+Shift+I` lo activa y desactiva.

**RadioVolume** — en un vehículo, mantén el botón de la rueda de radio y pulsa:

| | Mantener | Subir | Bajar |
|---|---|---|---|
| Mando | D-pad izquierda | Y | B |
| Teclado | Q | ↑ | ↓ |

### Ajustes
Cada mod crea su archivo de ajustes, con comentarios, la primera vez que arranca el juego:
- `plugins\AutoIndicators\AutoIndicators.ini` — con cuánta antelación avisar, ángulos para
  cruces / bifurcaciones de autopista / salidas, invertir lados…
- `plugins\RadioVolume\RadioVolume.ini` — botones y teclas de subir / bajar.

Edita y guarda **con el juego abierto**: se aplica en unos 2 segundos.
Con **VISE Menu** instalado, los mismos ajustes están en el menú (F4 / Insert), en
**Extensions & Custom Menus → Auto Indicators / Radio Volume**, y se guardan al momento en el .ini.

### Desinstalar
Borra `plugins\AutoIndicators.asi`, `plugins\RadioVolume.asi`, `scripts\radio_volume_ui.luau`
y las carpetas `plugins\AutoIndicators` y `plugins\RadioVolume`.

### Conviene saber
- **AutoIndicators solo lee** memoria del juego (la ruta del GPS, en modo lectura y protegido).
  En cada ruta comprueba los datos con las funciones del propio juego y, si algo no cuadra, usa la
  forma de la ruta.
- **RadioVolume escribe un único valor**: el volumen multimedia del juego (0–10), y solo después
  de leerlo y comprobar que es un volumen válido con la rueda de radio abierta. Si los valores no
  cuadran (otra versión del juego), se desactiva y lo dice en `vise.log`. Los cambios de volumen
  hechos así no se guardan en los ajustes del juego.
- El texto sigue el idioma del juego. Mientras VISE no haya cargado la tipografía del juego, las
  palabras con letras que la tipografía de reserva no tiene (ä, ł, cirílico, CJK) muestran solo el
  porcentaje.
- Los dos mods son **solo para la versión 1.0.2.1** del juego y no arrancan en otra.

### Problemas
Mira `vise.log` (junto a `vise_core.dll`):
- `AutoIndicators: GPS slot layout did not check out` — está usando el método de reserva.
- `RadioVolume: turned off for this session: …` — no pudo leer el volumen con seguridad.
- `radio_volume_ui: game language id N` — el idioma que usa el texto.

---

## Building from source / Compilar

Needs Visual Studio 2022 or newer with the C++ tools (Build Tools is enough). Run `build.cmd`:
it compiles both plugins, runs the unit tests and writes the release zips to `dist\`.

Releases are built by GitHub Actions (`.github/workflows/release.yml`): bump `kVer` in the
plugin(s), add a `## X.Y.Z` section to `CHANGELOG.md`, then push a tag `vX.Y.Z`. GitHub builds,
tests and publishes the release with the zips.

## License
MIT — see [LICENSE](LICENSE). Third-party notices in [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
Credits: RadioVolume's idea and game offsets come from SpurgtFuglen's
[Radio Volume Control](https://github.com/SpurgtFuglen/Radio-Volume-Control) (MIT).
Built on [VISE](https://github.com/letilav0/VISE) by letilav0 (MIT).
