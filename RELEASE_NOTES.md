The first release of Jr. Pac-Man. It runs the 1983 arcade game on a ColecoVision from your own MAME set.

- The TV shows the whole maze at half size, so nothing scrolls. The arcade doesn't draw the ghosts or the fruit when they're off its screen, so the plugin reads where they are from the game and draws them in the rest of the maze.
- Your MAME set "jrpacman" (MAME 0.288's) can go anywhere on the card. With cart firmware 1.11 or later, the cart looks for `/ARCADE/jrpacman.zip`, and if it isn't there it asks you to pick the set once and remembers where it is. With older firmware it looks only in `/ARCADE` and `/JRPACMAN`.
- USB pads work too, including Xbox 360, Xbox One and Series pads and the Logitech F310. The Xbox pad support is ported from OGX-Mini (MIT).

It's made with MAME 0.288's Jr. Pac-Man board, Z80, scheduler and Namco sound chip (BSD 3-Clause), TinyUSB (MIT) and OGX-Mini's Xbox pad drivers (MIT). The plugin is under the MIT license. The README and THIRD-PARTY.md have the full credits.

Source: https://github.com/plasticbugs/parrot-plugin-jrpacman/tree/v0.1.6
