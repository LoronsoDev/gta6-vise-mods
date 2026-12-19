# LoronsoDev mods for GTA VI (VISE)

Four mods for GTA VI **1.0.2.1** running on a larp-based runner with **VISE**
(tested: larp-more-better 0.7.0-hotfix2 + VISE 0.9.0).

| Mod | What it does |
|---|---|
| **AutoIndicators** | Turn signals that follow the GPS: the indicator for the next turn, exit or fork comes on a few seconds before it and goes off once you are through. |
| **RadioVolume** | Change the car radio volume without a menu: hold the radio-wheel button and press up / down. A volume slider is drawn under the game's radio panel, in the game's style. |
| **RealisticDamage** | Cars crumple and break like real ones: softer bodywork (yours and every car around you), parts and wheels that come off, and a damaged engine that keeps failing until it dies. |
| **ImmersiveLights** | Lights that react like a real car's: brake lights held while you stand still, flashing brake lights and hazards on emergency braking, hazards after a crash or a breakdown. |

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
   You should get `plugins\AutoIndicators.asi`, `plugins\RadioVolume.asi`,
   `plugins\RealisticDamage.asi`, `plugins\ImmersiveLights.asi` and
   `scripts\radio_volume_ui.luau` (RadioVolume only), depending on the zip.
3. Start the game. `vise.log` in the same folder shows a `… loaded` line for each mod.

### Use
**AutoIndicators** — set a GPS destination and drive. Nothing to press.
`Ctrl+Shift+I` switches it on and off.

**RadioVolume** — in a vehicle, hold the radio-wheel button and press:

| | Hold | Volume up | Volume down |
|---|---|---|---|
| Controller | D-Pad Left | Y | B |
| Keyboard | Q | ↑ | ↓ |

**RealisticDamage** — just drive (and crash). `Ctrl+Shift+D` switches it on and off.
- **Bodywork**: your car crumples about 2.25× as much as in the base game and every other car
  around you about 3.5× (separate settings). Each model keeps its own stiffness: a modern SUV
  still takes a hit better than an old sedan.
- **Parts**: bumpers, doors and bonnets can come off; wheels can bend and break off.
- **Engine**: once a crash takes the engine under the game's damage warning (70 %), it keeps
  failing while it runs — slowly when idling, faster the harder you drive. At the end it hangs on
  for a last gasp, then dies the game's own way: it stops, there is no fire, and it will not start
  again until the car is repaired.
- Mission cars are left alone unless you turn that on (the car you drive is always included).

**ImmersiveLights** — nothing to press. `Ctrl+Shift+L` switches it on and off.
- **Standing still** with the engine running, your car keeps its brake lights on, as if you held
  the brake.
- **Emergency braking** (hard braking from 50 km/h or more) flashes the brake lights and puts the
  hazard lights on, like a modern car. They go off once you drive on.
- **After a hard crash**, a car that stops puts its hazard lights on — yours and the cars around
  you. They go off once it drives on.
- **A broken-down car** (dead engine) standing still keeps its hazard lights on until it is
  repaired.
- It only switches off what it switched on itself, and leaves mission cars alone.

### Settings
Each mod writes its settings file the first time the game starts, with comments:
- `plugins\AutoIndicators\AutoIndicators.ini` — how early to signal, the angles for street
  junctions / motorway forks / exits, swap sides…
- `plugins\RadioVolume\RadioVolume.ini` — volume up / down buttons and keys.
- `plugins\RealisticDamage\RealisticDamage.ini` — deformation for your car and for the others,
  parts / wheels, mission cars, and the engine (threshold, minutes until it dies, wear when idling
  and at speed, last gasp).
- `plugins\ImmersiveLights\ImmersiveLights.ini` — each light on / off, and how hard and from
  which speed braking counts as an emergency.

Edit and save **while the game runs**: changes apply within about 2 seconds.
With **VISE Menu** installed, the same settings are in the menu (F4 / Insert) under
**Extensions & Custom Menus → Auto Indicators / Radio Volume / Realistic Damage / Immersive Lights**,
saved to the .ini at once.

### Uninstall
Delete the mod's `.asi` in `plugins\` (and `scripts\radio_volume_ui.luau` for RadioVolume) and
its settings folder (`plugins\AutoIndicators`, `plugins\RadioVolume`, `plugins\RealisticDamage`,
`plugins\ImmersiveLights`).

### Good to know
- **AutoIndicators only reads** game memory (the GPS route, read-only and guarded). It checks the
  data against the game's own functions on every route and falls back to the route's shape if
  anything does not match.
- **RadioVolume writes one value**: the game's media volume (0–10), and only after reading it
  back as a valid volume with the radio wheel open. If the values do not look right (another game
  version), it switches itself off and says so in `vise.log`. Volume changes made this way are not
  saved into the game's settings.
- **RealisticDamage** works through the game's own functions (stiffness, part breaking, engine
  damage); the only memory it touches is a guarded read of each car's own stiffness. Switching it
  off (`Ctrl+Shift+D`) puts every car's stiffness back.
- **ImmersiveLights** only uses the game's own light functions (indicators, brake lights) and
  reads speed and health; it changes nothing else.
- Text follows the game's language. While VISE has not loaded the game's own font, words with
  letters the fallback font lacks (ä, ł, Cyrillic, CJK) show the percentage only.
- All the mods are for **game version 1.0.2.1** only and refuse to start on anything else.

### Troubleshooting
Look in `vise.log` (next to `vise_core.dll`):
- `AutoIndicators: GPS slot layout did not check out` — it is using the fallback.
- `RadioVolume: turned off for this session: …` — the volume could not be read safely.
- `radio_volume_ui: game language id N` — the language the label uses.
- `RealisticDamage: turned off: …` / `ImmersiveLights: turned off: …` — a game call failed; the mod
  stops for the session.

---

## Español

### Requisitos
- GTA VI 1.0.2.1 en un runner basado en larp (larp, larp-more-better, VODKA, LarpCity…)
- [VISE](https://github.com/letilav0/VISE) 0.8.0 o superior, instalado en la carpeta del runner
  (la que tiene `larp.exe`, `vise_core.dll` y `xinput1_4.dll`)

### Instalación
1. Cierra el juego.
2. Descomprime el zip **en la carpeta de VISE** (la que tiene `vise_core.dll`).
   Según el zip, quedarán `plugins\AutoIndicators.asi`, `plugins\RadioVolume.asi`,
   `plugins\RealisticDamage.asi`, `plugins\ImmersiveLights.asi` y
   `scripts\radio_volume_ui.luau` (este solo en RadioVolume).
3. Arranca el juego. En `vise.log`, en esa misma carpeta, saldrá una línea `… loaded` por mod.

### Uso
**AutoIndicators** — pon un destino en el GPS y conduce. No hay que pulsar nada.
`Ctrl+Shift+I` lo activa y desactiva.

**RadioVolume** — en un vehículo, mantén el botón de la rueda de radio y pulsa:

| | Mantener | Subir | Bajar |
|---|---|---|---|
| Mando | D-pad izquierda | Y | B |
| Teclado | Q | ↑ | ↓ |

**RealisticDamage** — conduce (y choca). `Ctrl+Shift+D` lo activa y desactiva.
- **Carrocería**: tu coche se deforma unas 2,25 veces más que en el juego base y el resto de
  coches a tu alrededor unas 3,5 veces (ajustes separados). Cada modelo conserva su propia
  rigidez: un SUV moderno aguanta mejor un golpe que un sedán antiguo.
- **Piezas**: parachoques, puertas y capós se pueden caer; las ruedas se pueden doblar y soltar.
- **Motor**: cuando un choque deja el motor por debajo del aviso de daño del juego (70 %), sigue
  fallando mientras está encendido: despacio al ralentí y más rápido cuanto más fuerte conduces.
  Al final aguanta un último aliento y muere a la manera del propio juego: se para, sin fuego, y no
  vuelve a arrancar hasta que repares el coche.
- Los coches de misión no se tocan salvo que lo actives (el coche que conduces siempre cuenta).

**ImmersiveLights** — no hay que pulsar nada. `Ctrl+Shift+L` lo activa y desactiva.
- **Parado** con el motor encendido, tu coche mantiene las luces de freno, como si pisaras el freno.
- **Frenada de emergencia** (frenar muy fuerte desde 50 km/h o más): las luces de freno parpadean y
  se ponen los warning, como en un coche moderno. Se apagan al seguir circulando.
- **Tras un choque fuerte**, un coche que se queda parado pone los warning — el tuyo y los de
  alrededor. Se apagan cuando vuelve a circular.
- **Un coche averiado** (motor muerto) parado mantiene los warning hasta que se repare.
- Solo apaga lo que ha encendido él, y no toca los coches de misión.

### Ajustes
Cada mod crea su archivo de ajustes, con comentarios, la primera vez que arranca el juego:
- `plugins\AutoIndicators\AutoIndicators.ini` — con cuánta antelación avisar, ángulos para
  cruces / bifurcaciones de autopista / salidas, invertir lados…
- `plugins\RadioVolume\RadioVolume.ini` — botones y teclas de subir / bajar.
- `plugins\RealisticDamage\RealisticDamage.ini` — deformación de tu coche y de los demás,
  piezas / ruedas, coches de misión y el motor (umbral, minutos hasta que muere, desgaste al ralentí
  y en marcha, último aliento).
- `plugins\ImmersiveLights\ImmersiveLights.ini` — activar / desactivar cada luz, y desde qué
  velocidad y con qué fuerza una frenada cuenta como emergencia.

Edita y guarda **con el juego abierto**: se aplica en unos 2 segundos.
Con **VISE Menu** instalado, los mismos ajustes están en el menú (F4 / Insert), en
**Extensions & Custom Menus → Auto Indicators / Radio Volume / Realistic Damage / Immersive Lights**,
y se guardan al momento en el .ini.

### Desinstalar
Borra el `.asi` del mod en `plugins\` (y `scripts\radio_volume_ui.luau` en RadioVolume) y su
carpeta de ajustes (`plugins\AutoIndicators`, `plugins\RadioVolume`, `plugins\RealisticDamage`,
`plugins\ImmersiveLights`).

### Conviene saber
- **AutoIndicators solo lee** memoria del juego (la ruta del GPS, en modo lectura y protegido).
  En cada ruta comprueba los datos con las funciones del propio juego y, si algo no cuadra, usa la
  forma de la ruta.
- **RadioVolume escribe un único valor**: el volumen multimedia del juego (0–10), y solo después
  de leerlo y comprobar que es un volumen válido con la rueda de radio abierta. Si los valores no
  cuadran (otra versión del juego), se desactiva y lo dice en `vise.log`. Los cambios de volumen
  hechos así no se guardan en los ajustes del juego.
- **RealisticDamage** funciona con las funciones del propio juego (rigidez, rotura de piezas, daño
  del motor); la única memoria que toca es una lectura protegida de la rigidez de cada coche. Al
  desactivarlo (`Ctrl+Shift+D`) cada coche recupera su rigidez.
- **ImmersiveLights** solo usa las funciones de luces del propio juego (intermitentes, luces de
  freno) y lee velocidad y salud; no cambia nada más.
- El texto sigue el idioma del juego. Mientras VISE no haya cargado la tipografía del juego, las
  palabras con letras que la tipografía de reserva no tiene (ä, ł, cirílico, CJK) muestran solo el
  porcentaje.
- Todos los mods son **solo para la versión 1.0.2.1** del juego y no arrancan en otra.

### Problemas
Mira `vise.log` (junto a `vise_core.dll`):
- `AutoIndicators: GPS slot layout did not check out` — está usando el método de reserva.
- `RadioVolume: turned off for this session: …` — no pudo leer el volumen con seguridad.
- `radio_volume_ui: game language id N` — el idioma que usa el texto.
- `RealisticDamage: turned off: …` / `ImmersiveLights: turned off: …` — falló una llamada al juego; el
  mod se para en esa sesión.

---

## Building from source / Compilar

Needs Visual Studio 2022 or newer with the C++ tools (Build Tools is enough). Run `build.cmd`:
it compiles the plugins, runs the unit tests and writes the release zips to `dist\`.

Releases are built by GitHub Actions (`.github/workflows/release.yml`): bump `kVer` in the
plugin(s), add a `## X.Y.Z` section to `CHANGELOG.md` (the release version), then push a tag
`vX.Y.Z`. GitHub builds, tests and publishes the release with the zips.

## License
MIT — see [LICENSE](LICENSE). Third-party notices in [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
Credits: RadioVolume's idea and game offsets come from SpurgtFuglen's
[Radio Volume Control](https://github.com/SpurgtFuglen/Radio-Volume-Control) (MIT).
Built on [VISE](https://github.com/letilav0/VISE) by letilav0 (MIT).
