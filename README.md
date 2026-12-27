# Dewfog

Dewfog: a free multiplayer game for kids and families. Zap particles, build atoms and molecules, and share what you make with the community. Together we're building an Earth-like planet full of plants, animals and other surprising creatures. Play online with friends or offline on your own. Visit www.dewfog.com for the latest about the game.

A top-down exploration and combat game written in C with [raylib](https://www.raylib.com/) 5.5.
A game for kids: you roam a drifting asteroid in deep space, fetching particles with slime to build atoms and molecules.
The colour scheme (near-black teal, mint glow, pale mist, a touch of magenta) is inspired by dewfog.com.

## Build & run

    make run      # builds ./game and starts it
    make clean

raylib is vendored as a prebuilt static library in `vendor/raylib`, so no system packages are needed.
Building also needs `python3` with Pillow, for placeholder pictures the game paints over when it starts.
The players and the particles are glowing creatures drawn with shapes, in `src/ghost.c` and `src/spark.c`, so they need no sprite files. (`set2.py` and `particles.py` still build the old pixel sprites, which you never see in the game any more.)
`make art` saves a picture of every particle and player, with a see-through background, in `build/art` (it needs a screen).

The background music is `intro_tune.mp3`, streamed on a loop. It is loaded from the same folder as `./game`; if it is missing the game simply runs silently.

## Characters

| | Health | Speed | Special |
|---|---|---|---|
| Kael | 5 | 170 | Balanced |
| Sola | 4 | 215 | Sees furthest, fastest attacks |
| Ironleaf | 8 | 140 | Toughest |
| Pip | 5 | 165 | Longest reach |
| Marigold | 6 | 155 | Heals a heart every 8 s |
| Tumble | 4 | 145 | Double damage |

Stats live in `src/characters.c`.

## How to play

1. Choose **1 Player**, **2 Players** or **Online**. Two players share one keyboard and screen; online, up to 4 friends each play on their own computer (see below). Either way you build the same molecule together.
   Each picks a character, then together you pick a raw material to build: **Water** (H2O), **Methane** (CH4), **Ammonia** (NH3), **Oxygen** (O2) or **Carbon dioxide** (CO2).
2. Sling slime at particles. Your **slime fetcher** shoots out a sticky slime tongue. A particle it **zaps**
   gets stuck in the goo and is pulled back to you, and it counts when it arrives.
   The fetcher holds 30 globs (the bar next to your hearts). When it runs low, walk into a bubbling
   **slime pool** to fill it up. Pools never run dry, and the ones you've seen show on the map.
3. Atoms build themselves, one after another, as soon as you have enough parts.
   They use real numbers: Hydrogen is 1 proton + 1 electron; Carbon is 6 of each; Nitrogen 7; Oxygen 8.
4. When all atoms are built, zap photons: each bond between atoms needs one spark of light.
5. Molecule done! Pick a new one. Leftover parts carry over.
6. Every molecule you build goes on your **collection shelf** (on the "What will you build?" screen).
   Build all five for the finale: fireworks, a fanfare and the title **Master Molecule Maker**. Then keep exploring!

About half of the particles that appear are ones you still need, so you never get stuck.

## Playing online

No server needed: one player's game is the host and the others join it.

1. **Host:** choose **Online**, then **Host a game**. The screen shows your address (like `192.168.1.20`). Pick your character, and friends can join from then on, even mid-game.
2. **Friends:** choose **Online**, then **Join a game**, type the host's address and press Enter.
3. The host picks what to build and moves on after each molecule; everyone else follows along.

- Up to 4 players. Everyone needs the same version of the game.
- On the same home network (Wi-Fi) it works right away.
- Over the internet, the host's router needs port **7777** (TCP) forwarded to the host's computer, and friends type the host's public address.
- If the host quits, the game ends for everyone. If a friend leaves, everyone else keeps playing.
- Address with a different port: `192.168.1.20:7800`.

## Running a dedicated server (for example on Amazon)

Normally one player's game hosts. If you want a game that's always there, even when no one in particular is
hosting, run the **dedicated server**. It has no window or sound and no player of its own. It picks the next
molecule by itself: the first one the team hasn't made yet, shown on everyone's screen for 4 seconds before
building starts, and the next one 8 seconds after a molecule is finished. While nobody is connected, the game
waits.

```sh
make server                      # builds ./dewfog-server
./dewfog-server                  # port 7777, a new random world
./dewfog-server --port 7777 --seed 12345
```

Players join it like any hosted game: **Online → Join a game**, then type the server's address. The server and
every player's game must be built from the same source.

**On Amazon (EC2):**

1. In the AWS console, launch an EC2 instance using **Ubuntu Server 24.04 LTS** (x86_64). The server is tiny,
   so `t3.micro` or `t3.small` is plenty. Download the key pair (`.pem` file) when asked.
2. In the instance's **security group**, add an inbound rule: *Custom TCP*, port **7777**, source `0.0.0.0/0`
   (anyone) or only your friends' addresses. Keep SSH (port 22) limited to your own address.
3. Give the instance an **Elastic IP**, so its address doesn't change when it restarts.
4. Build on your own computer and copy the server over:
   ```sh
   make server
   scp -i mykey.pem dewfog-server ubuntu@SERVER_IP:~
   ```
   The binary only needs the standard system libraries (glibc 2.38 or newer, which Ubuntu 24.04 has), so
   nothing else needs installing. Amazon Linux 2023's glibc is too old for a binary built here; use Ubuntu.
5. Log in and try it: `ssh -i mykey.pem ubuntu@SERVER_IP`, then `./dewfog-server`. Join from the game using
   `SERVER_IP`. Press Ctrl+C to stop it.
6. To keep it running after you log out, and restart it after a reboot, make it a service. Create
   `/etc/systemd/system/dewfog.service` (with `sudo nano`) containing:
   ```ini
   [Unit]
   Description=Dewfog game server
   After=network-online.target

   [Service]
   User=ubuntu
   ExecStart=/home/ubuntu/dewfog-server --port 7777
   Restart=always

   [Install]
   WantedBy=multi-user.target
   ```
   Then `sudo systemctl enable --now dewfog`. See the log with `journalctl -u dewfog -f`.

When you update the game, copy the new `dewfog-server` over, run `sudo systemctl restart dewfog`, and give
everyone the new game build too. A server costs money while it's running, so stop the instance when you
don't need it.

## Exports for dewfog.com

Every game is recorded and saved to the `exports` folder next to the game, as a `.dewfog` file. It is
saved again after every atom and molecule, so nothing is lost if the game is closed. This covers solo,
2 players, hosting and the dedicated server, which saves to its own `exports` folder (or `--exports DIR`). A
computer that joined someone else's game doesn't save, because the host's file already covers everyone.

The start screen shows how many molecules and atoms are saved. To **import** a `.dewfog` file (for example
from another computer), drag it onto the game window. The game checks it and copies it into `exports`. If it
already has that game, it keeps whichever save got further.

**Why it can't be cheated:** a `.dewfog` file doesn't just say "I made 3 water". It holds the world number and
every player's input on every frame. A checker plays the whole game again with exactly the same rules and
accepts the file only if the replay makes exactly what the file claims. An edited file is rejected. The only
way to get molecules is to really make them in the game.

For that to work, the rules give the same result on every computer, to the last bit:

- The rules use their own random numbers (stored in the game) and their own sine, cosine and exponent
  (`src/dmath.c`), not the system's.
- Inputs and frame times are rounded to fixed steps before the rules use them, and the recording stores
  exactly those.
- Everything is built with `-ffp-contract=off`, so the compiler can't fuse maths steps differently on
  different processors.
- `build/gen/rules.h` holds a fingerprint of the rules' source code, made by the Makefile. Any change to the
  rules changes it. A file is only checked by a build with the same fingerprint, and online players also need
  matching fingerprints.

**The checker** (for the website):

```sh
make verify
./dewfog-verify exports/*.dewfog
```

It prints one line of JSON per file, `{"valid":true,"game_id":"…","molecules":{"Water":2,…},"atoms":{"H":4,…},…}`
or `{"valid":false,"reason":"…"}`, and exits with 1 if any file is invalid. An hour of play checks in about
a second. Notes for the website:

- **Count each game once, by `game_id`.** The same game saved later has the same id, so keep only the upload
  that made the most. All players of an online game share one file, so it is counted once.
- **Molecules may be spent only once.** A game can take leftover molecules from earlier games (`"brought"`,
  by `game_id`, alongside `"used"`). Check that each game's leftovers (brought + made - used) are taken at
  most once in total, and that every game something was taken from is there and valid. The stats page does
  this, oldest game first, and lists a game that breaks the rule as rejected with the reason.
- **Keep a checker for each `rules` fingerprint** that was ever released, so old files still check after the
  game is updated. The Makefile does this for you: every `dewfog-verify` it builds is also copied to
  `checkers/dewfog-verify-<rules>`, and the stats page picks the one that matches each file. Don't delete
  that folder.
- Files are about 1 MB per hour of play.

**The stats page** (`web/`): a local page in the style of dewfog.com that checks a whole folder of exports
and shows what they add up to.

```sh
make stats        # builds the checker, then serves the page
# open http://127.0.0.1:8137 and choose a folder (or drop .dewfog files on the page)
```

Each file is checked with `dewfog-verify` by a small server (`web/serve.py`, Python, no extra packages).
It only listens on this computer, and files are never uploaded anywhere. The page shows molecules and atoms
built, the particles that went into them, games per day, a table of games, and rejected files with the
reason. Each game is counted once, by `game_id`, using its furthest save. The website can reuse
`web/index.html`: only the `/api/verify` call needs a server.

**How close we are to Earth.** All verified molecules and built blocks go into one shared planet with six layers, each
fed by one molecule or by built blocks:

| Layer | Molecule | Target | On the planet |
|---|---|---|---|
| oceans | water (H2O) | 50 | the seas rise |
| air | oxygen (O2) | 30 | a glowing sky and clouds |
| plants | carbon dioxide (CO2) | 30 | green spreads over the land |
| soil | ammonia (NH3) | 20 | bare rock turns to brown soil |
| warmth | methane (CH4) | 20 | the ice caps melt |
| homes | built blocks | 40 | little houses appear on the land |

Earth % is the average of the six layers, each counted up to its target. When all six are full, the planet
comes alive and birds appear. These are game-scale numbers, not real ones, so they can grow with the
community: change them in `EARTH` at the top of the script in `web/index.html`.

## Particles

| Particle | Colour | Lives on | What zapping it gives |
|---|---|---|---|
| Proton | red | regolith | +1 proton |
| Neutron | green | crystal fields | +1 neutron (sleepy until slimed) |
| Electron | blue | regolith, stardust | +1 electron (fast, zig-zags) |
| Photon | yellow | stardust | +1 light, used to join atoms |
| Quark | orange | regolith | come in threes; 3 quarks = a free proton or neutron |
| Gluon | pink | crystal fields | +1 heart (touching one makes you sticky and slow) |
| Neutrino | cyan | anywhere (rare) | a free part you still need |

### Superposition

After the team has zapped 10 particles, some electrons (and a few photons) arrive **fuzzy**: three
see-through copies in a soft cloud, because the particle is in all three places at once. When slime hits one
of the copies, or a player bumps into one, the particle settles into one of the three spots at random (a
real quantum dice roll). If it lands on the copy the slime hit, the slime counts ("Lucky guess!"). If not, the
blob is used up and the particle is now solid and can be zapped as normal. Fuzzy particles drift gently and
never hurt anyone until they settle.

In the lab and on the molecule cards, electrons are drawn the same way: as a flickering cloud of places they
might be, not little balls on rings. Atoms with more electrons have denser clouds, and anything past the first
2 electrons sits in a wider outer shell. The atom you're building shows its cloud filling in as you collect
electrons, and neighbouring atoms' clouds overlap where they bond.

### Entanglement

After 20 zaps, some electrons arrive as an **entangled pair**: two electrons a little way apart, joined by a
shimmering thread, each with a small turning arrow because its spin isn't decided yet. Sliming either one
**measures** it: it turns out spin up or spin down at random, and at that same moment its partner is decided too,
always the opposite way. The thread snaps, because measuring uses up the entanglement. Zap the partner as well
for a **bonus part** ("Pair complete!"). Measuring one never moves or controls the other. It only decides what
the other one's spin turns out to be, which is what real entanglement does.

### Slime colours

A pool fills your fetcher with its own colour, and each colour is good at different particles. The charged
slimes teach that **opposite charges attract and the same charges push apart**:

| Slime | Looks and sounds | Extra good on (3x power) | Pushed away by |
|---|---|---|---|
| Green goo | classic bloop-splort | nothing special: normal on everything | nothing |
| Red + slime | crackles with sparks, fizzy zip | electrons, and the tongue bends toward them | protons (same charge) |
| Blue - slime | bubbly, low gloop | protons, and the tongue bends toward them | electrons (same charge) |
| Yellow sticky slime | thick and drippy, stretchy boing | neutrons, photons and neutrinos (no charge); grabs from further away | nothing |

There is always a green pool next to the start. Colours are in `src/slime.c`, and pools are placed in `src/world.c`.

### Building

Molecules you've made can be turned into blocks, and blocks can be placed one by one to build a shelter.
Choose a kind of block with **Q** (B on a gamepad) and place it on the tile in front of you with **F** (X).
Press F facing a block to pick it back up.

| Block | Made from | One batch makes | The chemistry |
|---|---|---|---|
| Ice block | 1 water (H2O) | 4 | water freezes into ice |
| Stone | 1 CO2 + 1 water | 6 | carbon dioxide in water slowly turns to rock, like limestone |
| Hedge | 1 CO2 + 1 water + 1 ammonia (NH3) | 8 | plants grow from CO2 and water, and ammonia feeds them |

Blocks and molecules are shared by the whole team. A new batch is made automatically when you place a block
and none are ready. Using molecules never lowers how many you've *made*.

**Molecules from saved games come along.** When a game starts, it takes the molecules left over in your
saved games (the `exports` folder, including files you imported) into its stock. A file dropped onto the
window during a game is checked and brought in straight away. Each saved game's leftovers can only be used
once: what other games already took from it is subtracted. Every "bring" is part of the recording, so the
replay checker starts from exactly that stock. Files made with older rules are imported using the checker
kept for those rules in `checkers/`.

**Particles can't get through a block**, but you and your slime can, so a closed ring of blocks is a shelter
you can walk in and out of. Neutrinos pass through everything, as real ones do. Blocks can't go on top of a
particle, a beacon, a slime pool or an observer eye.

The blocks still standing when a game is saved go into its export, are checked by the replay like everything
else, and count toward the **homes** layer of the Earth on the stats page. Recipes are in `src/build.c`.

### Observing

Too many particles chasing you? **Observe** (E, right-click, or Y on a gamepad). Looking makes the wave
function collapse: every particle within about 10 tiles has to become definite. A particle in superposition
settles on one spot, an entangled spin is decided, and all of them **freeze for 5 seconds**. Frozen particles
can't move or bump you, but you can still slime them.

You start with one observation and can carry up to three, shown as eyes next to your slime tank.
To get more, find a glowing **observer eye** on the map (24 per world; the ones you've seen show on the
minimap as pink dots). A picked eye closes and opens again after 90 seconds, so friends get a turn too.
The numbers are in `src/sim.h` (`OBSERVE_RADIUS`, `OBSERVE_FREEZE`, `OBSERVE_MAX`, `EYE_REGROW`).

Particle stats are in `src/particles.c`. Atoms and molecules are in `src/chemistry.c`, so it's easy to add more.

## Controls

The keys and buttons below are the usual ones. To change them, press **C** (or **Y** on a gamepad, or click
**Controls**) on the "How many players?" screen. There are four sets: one player alone, Player 1 and Player 2
when two share the keyboard, and **Gamepad**. Every gamepad uses the Gamepad set.

- **Changing a key:** click a box (or move there with the arrows or d-pad and press Enter or A), then press the new
  key. On the Gamepad tab, press the new button on any gamepad instead. Each action can have up to three.
- **Clearing a box:** press Delete (or X on a gamepad). Every action always keeps at least one.
- **Usual keys / Usual buttons:** puts the set you're looking at back to normal.
- **Fixed on gamepads:** the left stick always moves, the right stick always aims and zaps, and Start always
  brings you back. Menus always use A to pick and B to go back, so a remap can't lock you out of them.
  Start and the big middle button can't be used.
- **Clashes:** if the new key already does something else in the same game (the same set, or the other player's
  set when two share the keyboard), the two actions swap keys, and the screen says what changed.
- **Kept keys:** Esc, Backspace, Delete, F11, M (map) and N (music) can't be used.
- **Key names:** follow your keyboard layout. On a Swedish keyboard, Player 2's usual "place block" key shows as `-`.
- **Saving:** settings go in `keys.cfg` next to the game. Delete that file to get the usual keys back.
  Your keys are only on this computer and don't change the game rules.

The zap key also brings you back after too many bumps (R works too for the one player and Player 1).
The mouse belongs to the one player, or Player 1.

One player:

| Key | Action |
|---|---|
| Left/Right, Enter / click | Pick a character |
| WASD / arrows | Move |
| Hold Space / J | Shoot slime the way you face |
| Hold left mouse | Shoot slime at the mouse pointer |
| E / K / right-click | Observe: freeze the particles around you |
| Q / Tab | Choose a kind of block |
| F / L | Place a block in front of you (or pick one up) |
| R or Space | Try again after too many bumps |

Two players on one keyboard:

| | Player 1 | Player 2 |
|---|---|---|
| Pick a character | A/D, then Space | Left/Right, then Enter |
| Move | WASD | Arrows |
| Shoot slime | Hold Space (or hold left mouse to aim) | Hold Enter (or Right Ctrl / Numpad 0) |
| Observe | E (or right-click) | Right Shift (or Numpad 1) |
| Choose / place a block | Q / F | . / / (or Numpad 3 / Numpad 2) |
| Come back after a bonk | Space or R | Enter (any zap key) |

The camera zooms out to keep you both on screen, and you can't wander further apart than fits.
If one of you gets bumped out, you come back right next to the other.

Gamepads (any controller raylib recognises, such as Xbox, PlayStation or Switch Pro):

| | Gamepad |
|---|---|
| Move / choose | Left stick or d-pad |
| Pick, start, continue | A (bottom face button) or Start |
| Back / un-pick (character screen) | B |
| Shoot slime the way you face | Hold A, right bumper or right trigger |
| Aim and shoot | Push the right stick |
| Observe | Y (top face button) or left bumper |
| Choose / place a block | B / X |
| Come back after a bonk | Any zap button, or Start |

Button names on the Controls screen are Xbox names. On PlayStation, A is Cross, B is Circle, X is Square and Y is Triangle.

Playing alone, any gamepad works. With two players, gamepad 1 is Player 1 and gamepad 2 is Player 2,
so with one gamepad Player 1 uses it and Player 2 uses the arrows. The keyboard keeps working alongside gamepads.

Everyone:

| Key | Action |
|---|---|
| Backspace | Back to "How many players?" (on the character screen) |
| M | Toggle the large map |
| N | Music on/off |
| F11 | Fullscreen |

## Layout

- `src/sim.c`: the game rules (players, particles, slime, zapping, building, beacons). It has no input,
  drawing or sound: it takes one `PlayerInput` per player, steps the game, and reports `SimEvent`s.
  In an online game it only runs on the host.
- `src/main.c`: the client: screens, reading input, turning sim events into effects/sounds/messages, HUD
- `src/replay.c`: recording games, the `.dewfog` export file, and checking a file by replaying it
- `src/dmath.c`: random numbers and maths that give the same result on every computer (for replays)
- `src/verify.c`: `dewfog-verify` (`make verify`), the checker the website runs on uploads
- `src/server.c`: the dedicated server (`make server`), which runs the sim with no window or player
- `src/net.c`: online play over TCP. The host runs the sim and sends snapshots (~30/s) plus events; joining
  computers send their input and draw the snapshots. Offline games never use it. A joining computer
  moves its own player immediately (prediction, using the same `SimPredictMove` the host uses), then
  replays any inputs the host hasn't used yet on top of each snapshot and smooths out small differences.
- `src/world.c`: procedural asteroid (noise), tiles (void, nebula, stardust, regolith, crystal, meteor), collision, fog of war, minimap, beacons
- `src/characters.c`: playable characters and their stats
- `src/spark.c`: how the particles look: glowing little creatures in the same style as the players, each with its own shape and colour (drawing only, not part of the rules)
- `src/glow.c`: the eyes, arms, wisps and soft light the players and particles share (drawing only)
- `src/ground.c`: how the terrain looks: the rounded coast and its cliffs, crystals, boulders, craters, beacons and built blocks (drawing only; what is solid is still up to `src/world.c`)
- `src/ghost.c`: how the players look: glowing ghosts with big eyes, little arms and a wispy tail that streams behind them, each with its own colour and something to wear (drawing only, not part of the rules)
- `src/keymap.c`: which keys do what for one player, Player 1 and Player 2, and which gamepad buttons do what, changed on the Controls screen and saved in `keys.cfg` (this computer only, not part of the rules)
- `src/particles.c`: particle enemy types, stats and sprite textures
- `src/slime.c`: slime colours and which particles each one is good at (part of the rules)
- `src/build.c`: the blocks you can build and their recipes (part of the rules)
- `src/entity.c`: player and particles, movement, AI, drawing
- `src/chemistry.c`: atoms, molecules, building progress, the building panel
- `src/fx.c`: sparkles, floating "+1" bubbles and the observing wave
- `src/space.c`: the deep-space backdrop: nebula clouds, three layers of stars, a ringed planet and shooting stars, each moving at its own depth (drawing only, not part of the rules)
- `src/sfx.c`: sound effects, synthesised in code (a sound for each slime colour, refill and empty sounds, the finale fanfare)

## License

Dewfog is free software under the GNU General Public License v3.0 (see `LICENSE`).
raylib, in `vendor/raylib`, has its own zlib/libpng license (`vendor/raylib/LICENSE`).
