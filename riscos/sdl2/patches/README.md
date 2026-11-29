# SDL patches for riscos-mesa's RISC OS SDL

From David Sharp's RISC OS ports (dhewm3, the Doom 3 engine, and others), offered for
riscos-mesa's `patches/sdl2`, so that the ports can use the shared SDL in !MesaLibs instead of
their own copy.

**Base:** riscos-mesa `dd0c180` (29 Nov 2026): SDL 2.32.10 with `patches/sdl2` applied, as
`build/build-sdl2.sh` does. Apply them in order with `patch -p1` in the SDL source (`../build.sh` does).
They build together with no new warnings, with riscos-crossdev 1.14 and the 20.3.5-26 devkit,
configured as `build-sdl2.sh` does it.

| Patch | What it does | Tested |
|---|---|---|
| 01-iconbar-menu-info-help | Icon bar menu with Info ("About this program") and Help, beside Quit | dhewm3 since 0.2.0, Pi 4 |
| 02-app-dir-as-program-name | Finds the application when the program's name is the !App directory itself | dhewm3 since 0.2.0, Pi 4 |
| 03-iconbar-menu-options | Up to 4 ticked options on the icon bar menu, from `SDL_RISCOS_MENU_OPTIONS` | dhewm3 0.2.3, Pi 4 |
| 04-iconbar-menu-width | The menu is as wide as its longest item (needs 03) | dhewm3 0.2.4, Pi 4 |
| 05-pointer-hidden-after-f12 | The pointer stays hidden over the game after F12's command line | Built; not yet confirmed on a Pi |
| 06-window-back-on-screen | A window left partly off a smaller new desktop is moved back onto it | dhewm3, before rebasing |

Each patch starts with a description. The tests were made against the 22 November overlay,
which our ports still use. These are the same changes moved onto `dd0c180`, where only patch
06 needed reworking.

Already in riscos-mesa, so not here: the sprite mode word fix (riscos-mesa's of 23 Nov), and
the relative mouse fixes (screen pixels, the centre on a whole pixel, the first reading after
relative mode is taken and after a mode change).

`SDL_RISCOS_MENU_OPTIONS`, as dhewm3's `Game` Obey file sets it:

    Set SDL_RISCOS_MENU_OPTIONS Shadows=dhewm3$Shadows;Full screen=dhewm3$FullScreen

The program reads the variables (dhewm3 checks them four times a second) and writes them back
when the player changes the setting in the game, so the ticks stay right.
