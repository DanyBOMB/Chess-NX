# Chess NX

Chess NX is a C++ chess application for Nintendo Switch and desktop. It
supports offline play against a local, material-aware computer opponent and
online play through the official Lichess Board API.

Chess NX is an independent, unofficial homebrew project and is not affiliated
with, endorsed by, sponsored by, or associated with Nintendo, Chess.com, or
Lichess. Nintendo Switch, Chess.com, and Lichess are trademarks of their
respective owners.

## Desktop

In an MSYS2 UCRT64 shell, install CMake, Make, SDL2, SDL2_image, and libcurl
if needed:

```sh
pacman -S mingw-w64-ucrt-x86_64-gcc cmake make pkgconf \
  mingw-w64-ucrt-x86_64-sdl2-compat mingw-w64-ucrt-x86_64-sdl2-image \
  mingw-w64-ucrt-x86_64-curl
```

Configure, build, and run the regression and graphical smoke tests:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/chess-nx
```

Use the arrow keys or WASD to navigate, Enter or Space to select, Escape or B
to cancel/go back, and Q to quit. Choose Easy, Medium, or Hard before a match;
the bot searches progressively deeper at each difficulty.

## Nintendo Switch

With devkitPro, libnx, SDL2 ports, and switch-curl installed, configure and
build from an MSYS2 shell:

```sh
pacman -S switch-sdl2 switch-sdl2_image switch-curl switch-pkg-config
cmake -S . -B build-switch \
  -DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/Switch.cmake"
cmake --build build-switch
```

The resulting `build-switch/chess-nx.nro` bundles the game assets in RomFS.
`assets/icon.jpg` is a 256 x 256 Sphaira-compatible copy of the supplied
`assets/icon.png`; the original PNG is preserved. The JPEG is embedded in the
NRO application-icon section, separately from the in-game Chess NX logo.
Use the D-pad or left stick to move, A to select, B to cancel or return to the
main menu, L/R to review the previous/next match position, and Plus to quit.

## Gameplay and assets

The main menu offers offline play and Lichess.org online play; Nextendo and
Chess.com remain disabled placeholders. During a match, the supplied board,
piece textures, and Chess NX logo are used. Legal destinations,
captures, the selected square, the last move, and check are highlighted.
Promotion offers queen, rook, bishop, and knight choices. The interface shows
whose turn it is and game-ending states; it does not implement a clock.
Pieces slide between squares after moves. L/R history review restores complete
position snapshots without changing the live game and pauses play until the
latest position is selected again.

Move, capture, castling, check, promotion, game-start, game-end, and
notification effects play only when their WAV is present in the active custom
texture pack. Without an active pack, or when a pack sound is missing or
invalid, that cue is silent. Built-in audio files remain in the project but
are not loaded or played.

The engine and bot implement legal move generation, check, checkmate, stalemate,
castling, en passant, promotion, insufficient material, the 50-move rule, and
threefold repetition. The desktop tests include perft and targeted rules
regressions, along with graphical asset, input, and audio smoke tests.

## Lichess online play

Chess NX uses the official Lichess Board API. Select **Play online
(Lichess.org)**, then **Login with Lichess**. The app opens the system browser
on desktop or the Switch web applet, requests the `board:play` permission using
OAuth 2.0 Authorization Code with PKCE, and returns to Chess NX after
authorization. Each player signs in with their own Lichess account. The app
does not use browser automation, scrape the Lichess website, or use an
embedded client secret.

After login, **Account** refreshes the profile; **Quick Match** offers Rapid
10+0, Classical 30+0, and one-day Correspondence; **Challenge a Friend** sends
a direct Rapid 10+0 challenge by username; and **Incoming Challenges** lets
you accept or decline received challenges. In games, the board shows player
names, ratings when available, clocks when supplied, turn status, and game
results. Move choices, including promotion piece, are sent to Lichess and the
board is updated from the server stream. The client handles rejected moves,
draw offers, resignation, opponent disconnect notices, stream reconnects, and
rate limits. The offline engine is not used to evaluate or select moves during
online games.

Real-time Rapid and Classical searches stop when cancelled. Lichess does not
provide a documented cancellation endpoint for Correspondence seeks; cancelling
the local wait does not remove that seek from the Lichess lobby. Correspondence
seeks may remain visible there until Lichess matches or otherwise clears them.
Direct challenges use Rapid 10+0 in this version. Blitz matchmaking is not
offered.

The OAuth access token is stored as a plaintext local file so the app can
restore the session: `sdmc:/switch/ChessNX/lichess_token.txt` on Switch, or in
the desktop SDL preferences directory. Logging out revokes the token through
Lichess and removes the local file. Protect access to the console SD card and
desktop user account accordingly. No physical Switch, real Lichess account, or
live match has been used to validate runtime behavior; only compilation and
local tests have been performed.

## Custom texture packs

On Switch, create one folder per pack under `sdmc:/switch/ChessSkins/`. Chess
NX creates this root folder on startup if it is missing, without adding files
or pack subfolders. Open **Chess Skins** from the main menu, select a pack, and
press A to activate it. Press A again on the active pack to deactivate it.
The selection is saved separately in `sdmc:/switch/ChessNX/`; only one pack
can be active. L/R cycles between the pack list, file report, and installation
guide pages; B returns to the main menu.

```text
ChessSkins/
`-- CoolSkins1/
    |-- board.png
    |-- Audio/
    |   |-- capture.wav
    |   |-- castle.wav
    |   |-- game-end.wav
    |   |-- game-start.wav
    |   |-- move-check.wav
    |   |-- move-self.wav
    |   |-- notify.wav
    |   `-- promote.wav
    `-- Pieces/
        |-- bb.png  bq.png  bk.png  bp.png  bn.png  br.png
        `-- wb.png  wq.png  wk.png  wp.png  wn.png  wr.png
```

Use PNG images at exactly 1600 x 1600 for `board.png` and 300 x 300 for each
piece. Audio must be WAV. Missing, invalid, oversized, or incorrectly sized
image files are reported and fall back individually to the built-in assets;
missing or invalid audio files are silent and never fall back to built-in
sounds. A pack with no valid image or audio files cannot be activated. Only install packs whose assets you have permission to use or redistribute.

The bundled board and standard piece artwork comes from Green Chess. The
download page licenses those images under CC BY-SA 3.0; see
[`assets/ATTRIBUTION.txt`](assets/ATTRIBUTION.txt) for required credit and
license details. The download-page license covers the board and piece artwork
only, not the separate logo, application icon, or audio files.
