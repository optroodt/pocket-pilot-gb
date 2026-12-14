# Pocket Pilot

A small, forgiving 2D flight game for the original Game Boy (DMG). Pick two
European cities, take off, cruise over the clouds, do a roll or two, and land
at the other end. It's built to be fun rather than realistic. The physics are
simple, stalls recover on their own, and the plane gets a soft cushion near
the ground when the gear is down.

`build/pocketpilot.gb` runs in any Game Boy emulator (SameBoy, BGB, mGBA,
Gambatte, Emulicious) or on a flash cart. It's a 128 KB MBC1 cartridge.

## Aircraft

Choose the plane on the route screen (top line, LEFT/RIGHT). A preview shows
the selected aircraft.

| Plane | Character |
|---|---|
| **Boeing 737** | Easy all-rounder: quick to respond, short take-off |
| **Boeing 747** | "Queen of the Skies", with its hump and four engines. Heavier, so it speeds up and slows down more lazily and needs a little more speed to lift off |
| **Airbus A380** | Full-length double deck. The heaviest and slowest to respond |
| **Concorde** | Delta wing, and the nose droops whenever the gear is down. Much faster (about 450 kt flat out, 0:48 for Amsterdam–Paris versus about 1:04), but it needs more speed to take off and comes in faster to land |

## Controls

| Button | In flight |
|---|---|
| **A** (hold) | Throttle up |
| **B** (hold) | Throttle down. On the ground at idle it works as the brakes |
| **UP / DOWN** | Nose up / nose down (5° steps, up to ±25°). You can invert this in the route menu |
| **SELECT** | Raise / lower the landing gear |
| **LEFT / RIGHT** (away from your heading) | **Bank** into a turn and reverse direction |
| **LEFT / RIGHT** (toward your heading) | **Roll** (a full 360° aileron roll) |
| **START** | Pause. Press SELECT while paused to go back to the route menu |

Banking and rolling only work once you're at least 1,000 ft up. On the ground,
LEFT/RIGHT turns the plane around when you're taxiing slowly.

Route menu: UP/DOWN picks a line (PLANE, FROM, TO, PITCH), LEFT/RIGHT
changes it, and A takes off.

## How to fly

1. Hold **A** to open the throttle. When the speed reaches about 100 kt, press
   **UP** to lift the nose. You'll lift off at about 110 kt.
2. Press **SELECT** to raise the gear. Climb, then level off. Planes fly a
   little faster at higher altitudes.
3. The HUD shows the destination code, an arrow, and the distance in NM. When
   the game says **DESCEND NOW**, lower the nose a step or two and reduce
   throttle to around 30–40 %.
4. Lower the gear with **SELECT** (a GEAR! warning flashes if you forget).
   Keep the nose only slightly down. The ground shadow shows how high you are.
5. After touchdown, hold **B** to brake. Stopping anywhere on the destination
   airfield counts as arriving. If you land short in a field, open the
   throttle and taxi over, or take off again.

The landing is rated BUTTER, SMOOTH or FIRM. You crash only if you land with
the gear up, come down hard and very fast, or hit the ground nose-first at a
steep angle. After you arrive, press A to fly the route back.

## Instrument panel (two lines)

```
SPD 139  ALT  5225FT      speed in knots, altitude in feet
THR=====  ;   PAR<  82    throttle bar, gear (wheel = down, ^ = up),
                          destination, direction and distance (NM)
```

Warnings (GEAR!, STALL!, PULL UP) blink in place of the destination.

![Screenshots of Pocket Pilot](./images/screenshots-2.png)

## Building

You need [GBDK-2020](https://github.com/gbdk-2020/gbdk-2020) (tested with 4.4.0).

```sh
make GBDK_HOME=/path/to/gbdk/      # note the trailing slash
# -> build/pocketpilot.gb
```

The generated graphics sources (`src/gfx_*.c`, `src/gfx.h`) are already
included. To regenerate them, for example after changing the plane model or
the tile art, you need Python 3 with numpy and Pillow:

```sh
make gfx
```

## Project layout

```
src/main.c        game: physics, world streaming, HUD, menus, sound
src/gfx_*.c/.h    generated tile data (plane frames are auto-banked)
tools/gen.py      builds every tile: font, scenery, HUD icons, explosion
tools/plane3d.py  tiny 3D renderer with the four aircraft models; draws all frames
                  (11 pitch angles, 12-frame bank turn, 12-frame roll, gear up/down)
tools/playtest.py headless play-test harness (PyBoy) with scripted flights
```

## Technical notes

- The world is a 1D strip about 63,000 px wide. Its tiles are generated on the
  fly from a hash of the column and height and streamed into the 32×32 BG map
  as the camera scrolls. This covers the countryside (trees, pines, houses,
  windmills), the cities, the airports (runway, approach lights, terminal with
  the city's name, tower, hangar, windsock) and the clouds.
- The plane is 40×32 px, made of 10 sprites in 8×16 mode. Frames come from a
  3D model (70 frames per aircraft) and are uploaded into a double-buffered
  VRAM slot, a quarter of a frame per game frame. The mirror flag switches
  together with the tiles, so turns never show a reversed frame.
- Buttons are sampled in the vblank interrupt, and the gear button is
  debounced, so no press is lost even when a frame runs long.
- The hot paths (VRAM writes, the HUD, the physics) avoid GBDK's general
  helpers and 32-bit math. The game holds 60 fps in all states, as measured
  in the emulator.
- Sound: an engine rumble on the noise channel follows the throttle. There are
  also blips for the gear and menus, warning beeps, a touchdown chirp, a crash
  and an arrival chime.
