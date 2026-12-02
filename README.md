# Jr. Pac-Man

Jr. Pac-Man, the 1983 Bally Midway arcade game, on a ColecoVision. It runs the arcade board from your own MAME set.

## Controls

- Stick on either controller, or a USB pad's d-pad or left stick: move Jr.
- \* or # (Select on a USB pad): coin
- 1 (Start on a USB pad): one player
- 2: two players. They take turns with the same stick, as on the arcade cabinet.
- 3 on either controller (Home on a USB pad): the settings page
- RESET, or both fire buttons and \* held for 2 seconds (Select and Start on a USB pad): back to the cart's menu

The settings page has the arcade's DIP switches: the lives, the bonus life, the difficulty and the coins. A change starts the game again and is kept in `jrpacman.dip` next to the set, with cart firmware 1.14 or later.

## What it needs

- Your MAME set "jrpacman" (MAME 0.288's set) can go anywhere on the card, as `jrpacman.zip` or as its loose files. The cart looks for `/ARCADE/jrpacman.zip` first. If it isn't there, the cart asks you to pick it the first time and remembers where it is. For loose files, pick any one of them. The plugin reads the zip as it is. Cart firmware older than 1.11 looks only in `/ARCADE` and `/JRPACMAN`.
- For game pads, a powered USB hub between them and the cart, because the cart can't power them.

## The picture

The arcade's maze is about twice as wide as its screen and scrolls sideways to follow Jr. Here the TV shows the whole maze at once at half size, so nothing scrolls. Only the parts of the picture that change are sent to the console.

The arcade doesn't draw the ghosts or the fruit when they're off its screen. The plugin reads where the game keeps them and draws them in the rest of the maze too.

The scores are above the maze, and the lives, prizes and credits below it, at the arcade's size.

## Credits

- MAME 0.288, BSD 3-Clause: <https://github.com/mamedev/mame>
  - Jr. Pac-Man's board, from `jrpacman.cpp` and `pacman.cpp` by Nicola Salmoria, with the decryption table by David Caldwell
  - the Z80, by Juergen Buchmueller and Andrei I. Holub
  - the scheduler, by Aaron Giles
  - Namco's sound chip, by Nicola Salmoria and Aaron Giles
  - the colour weights, by Couriersud
- Parrot Cart plugin template and SDK, by the Parrot Cart contributors, MIT: <https://github.com/plasticbugs/parrot-plugin-template>
- TinyUSB, by Ha Thach and contributors, MIT: <https://github.com/hathach/tinyusb>
- OGX-Mini's Xbox pad drivers, by wiredOpposite, OpenStickCommunity, Jason Skuby and Ryan Wendland, MIT: <https://github.com/wiredopposite/OGX-Mini>
- Raspberry Pi Pico SDK, BSD 3-Clause: <https://github.com/raspberrypi/pico-sdk>

Jr. Pac-Man is a trademark of its owner. This plugin isn't made or approved by them.

Source: <https://github.com/plasticbugs/parrot-plugin-jrpacman>

## License

MIT, except the parts from MAME, which are BSD 3-Clause. See LICENSE. THIRD-PARTY.md lists the parts that came from other projects.

## Building

To build `build/JRPACMAN.CVP`:

```sh
cmake -B build -G Ninja \
  -DPICO_SDK_PATH=$HOME/pico-sdk
ninja -C build
```

The tests read MAME's set from `JR_ROMS`, never from the repository:

- `test/compare.sh attract` and `test/compare.sh play`: the board against MAME 0.288, frame by frame, with the console's picture beside MAME's. `JR_DSW=8d` sets the DIP switches in both
- `test/dips.sh`: the settings page. The board started again with new switches against one powered on with them (`test/restart.c`), then the plugin on the model with a card as the menu leaves it, the same card again, and cards with no `jrpacman.dip`, each checked in MAME's real kernel too when `MAME_ROMPATH` has the ColecoVision BIOS
- `test/sound.sh`: the cart's samples against MAME's sound
- `test/actors.sh`: the ghosts and the fruit off the arcade's screen, at every frame of the attract, a two-player game, a game with levels cleared by the rack test, and games played at random. Where the arcade shows them, the places read from the game must be the arcade's own
- `test/bench.c`: the cart's time for each list (`tools/armcount`)
- `test/run.sh`: the plugin on a model of the console, then its lists in MAME. `jrpacman-roms` is the plugin as built; `jrpacman-wide`, `jrpacman-views` and `jrpacman-blank` are the other pictures below. `jrpacman-need` reads the set where the menu found it, in a folder of its own, and `jrpacman-wrong` a zip that isn't Jr. Pac-Man's
- `test/strips.sh wipe` and `test/strips.sh blank`: with 0.1.1's views, one move to another part of the maze, a picture for each frame

`-DJR_PICTURE=VIEWS` builds 0.1.1's picture instead, three fixed views of the maze at 3/4 size, and `-DJR_PICTURE=WIDE` a test build with the maze across the screen's full width.
