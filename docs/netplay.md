# Netplay: VF2 online, as VF3's

VF2 plays online the way VF3 Recomp does: the same rollback library (`src/net`, kept the same in all three games),
the same lobby (vf3-recomp's `tools/lobby`, a Cloudflare Worker: `game` "vf2"), the same Online screens and the same
words. What's VF2's own is below. VF3's `docs/netplay.md` has the shared parts in full: rollback, Auto input delay,
keeping in time, the handshake, the lobby, privacy and safety.

## What's VF2's own

- **The save state** (`model2a::save_state` / `load_state`, `src/machine/state_io.h`): the i960, the TGP, the
  scheduler and its timers, every RAM (the device RAMs by the 4 KB pages written since the last save), the I/O, the
  EEPROM and the UART; 7.1 MB. Save 0.16 ms, restore 0.13. Not in it: the sound board and the 3D's own state
  (picture only).
- **The match's board** (`src/host/vf2_netplay.*`, `vf2net::Adapter`): a cold start (`model2a::power_on`: a reset
  keeps work RAM and more, so a side that had played would start out of step) from the host's backup RAM, EEPROM and
  secret character; on both sides the scenery culling widescreen uses (a 16:9 and a 4:3 player run the same
  program), the WARNING shortened, the FREE PLAY notices hidden, the sound board held and the byte link; free play and
  "winner plays on" (the loser presses Start for a rematch); the boot run unseen.
- **The match's sound**: the match's board runs with its sound board held (the same on both sides: the i960 never
  hears back from it), and a second board, the sound board alone (`model2a::set_sound_only`: only the 68000 and the
  SCSP run), plays the bytes it sends, a MIDI byte's time apart, on a thread of its own to the real clock (main.cpp's
  `match_sound_start`), booted first as the match's board booted, a frame for each of its with that frame's bytes
  (`Adapter::boot_sound`): reset at the match's start with them all at once, its program was still starting for a
  second or two and a Start pressed then (its sound, and the select's music after it) was lost. Under rollback a frame's bytes go once (`Adapter::take_sound`): a
  wrong guess can leave a stray sound, never a late one. `vf2soundonly` checks the sound board alone against the
  game's own: each second's loudness alike (1.000 over 40 s of the attract).
- **The score** (`vf2net::Score`, found with `tools/vf2detect.cpp`): work RAM 0x4f and 0x51, each player's rounds
  won in the match on now (both back to 0 when it's over); 0x4c, the players in a fight (2 both, 1 player 2 alone, 0
  player 1 alone). Checked against the HUD's round markers over four matches and a challenger who joined and lost.
- **The names on the energy bars** (`src/machine/hud_names.*`): the HUD's name pictures (map 0, rows 6 and 7,
  columns 2-7 and 54-59; recognised by the round markers at columns 22-25 and 36-39) made again from the game's own
  box (its frame and checker), as wide as the name, and the name drawn in the game's orange, the flag's place left
  beside it (the host draws the 48 x 36 flag there, on the window's pixels: `model2a::hud_flag_at`); in the 2D
  picture only, never the board. `VF2_HUD_NAMES=P1,P2` for vf2run's pictures.
- **The character select in lockstep**, as VF3's (`vf2net::in_select`: the game's mode, work RAM 0x2b, 7 from Start
  to the VS screen, the challenger's select too): no frame on a guess, so a face never flashes as one is put right.

## Rooms and watching

As VF3's (its `docs/netplay.md` and `docs/spectate-design.md` in the private repo have the whole of it): the Online
screen is a room browser (the lobby's listed rooms, this game's: `game` "vf2"), Quick match, Create room and Enter code
its buttons, By address and Settings under More; Create room is a name and Listed in Rooms (off by default: the code
only); every match may be watched by anyone with its room's code (`src/net/watch.*`, the same files as VF3's: the host
sends the lobby the confirmed frames and the desync check's hashes 5 times a second on one WebSocket kept open (one
every 30 s while nobody watches, the lobby's `every`, woken by the first watcher), HTTPS if a network won't carry
one, on threads, never waited for; a watcher gets them on a WebSocket of its own, else the
HTTPS stream, else pieces, and runs its own board from the match's start a few hundred ms behind, checked against the
players' hashes; past the lobby's monthly ceiling the host is told `off` and stops sending, its match going on); a
room stays for the next in its line. Quick match games are listed too, to watch only (both players, a Quick match
label, no code), when the host's game sends the match (a new build's) and both players have More > Settings > Show
my Quick Match games in Rooms On (the default); either way one can be watched by its code. 400 watch a match at most
(one more: "Too many watching right now"); with the lobby down, each screen says so in one plain line and a match
already on carries on. A room code's host waits for its player, and holds a room that stays, on the room's own
WebSocket (`/v1/room/ws`; refused: `/v1/wait` and `/v1/hold` as before); the guest asks the watcher count once a
minute, only while the figures at the top are shown; the browser asks for the rooms every 15 s while it's open. The
lobby's off switches (`SWITCH_ROOMS`, `SWITCH_LISTING`, `SWITCH_WATCH`, `SWITCH_WEBSOCKETS`) and an older lobby (no
`features` in `/v1/online`) hide what's off: "Rooms aren't available right now. Quick match and Enter code still
work.", "Watching isn't available right now."; room codes and Quick match play as ever. Every line the new screens show is in `src/host/online_text.h` (whole sentences, `{name}`
places: `tr::fill`), for the translations. Links from the site: `vf2recomp://vf2/join/CODE` and `vf2recomp://vf2/watch/CODE`
(`src/host/links.cpp`: only exactly that form; the Mac's Info.plist, this user's registry or `.desktop` file on
Windows and Linux; none on Android). NET_VERSION is unchanged: the session's packets are the same, old and new builds
play each other as before; an old build's rooms are never listed and its matches send nothing to be watched.

What's VF2's own:

- **The guest's fighter** (Your fighter: Cheats' random fighters): the host's is in the session's blob, the guest's
  only in its hello. The start the host sends for watchers is the blob with the guest's `Identity::extra` after it
  (`vf2net::watch_blob`: the letters, their count, "VF2W"; every new host's, the plain match's with none), split off
  again by the watcher (`watch_blob_split`), which then plays the match as its guest does (`hosting` false, its
  `own_extra` the guest's). The lobby keeps the start as it is.
- **Sound**: a watcher catching up runs those frames unseen with the adapter's `mute` (their bytes for the sound board
  dropped), from the start and after a long spell cut off alike (`Spectator::on_catch_up`), so none come out late;
  the match's sound board (`match_sound_start`) starts at its first picture, booted as the players' was, and plays
  from there.
- **A late watcher runs the match from its start**, unseen: no watcher's state (a checkpoint) is ever handed to another,
  as one could be forged to the players' hash.
- **The WebSocket** (`src/net/http`'s `Socket`, VF3's): WinHTTP's own on Windows; on macOS and Linux the system's
  libcurl connected only, the upgrade and the frames written in `http.cpp`. Android ships no libcurl, so the APK
  carries its own (`tools/android/deps.sh` pins curl and mbedTLS, `android/app/CMakeLists.txt` builds them and points
  libcurl's default CA path at Android's own trust store, `/system/etc/security/cacerts`): the same `http.cpp` then
  runs unchanged on the phone. A build with no lobby address (`.lobby-url`/`VF_LOBBY_URL`) sends nothing and watches
  nothing, and Online says so.
  The lobby's frames are read strictly (`FrameReader`: a masked frame, a reserved bit
  or opcode, a control frame fragmented or over 125, a stray continuation, anything over 32 MB end the connection);
  `wsfuzz` (ASan/UBSan) reads valid streams cut every way back whole, refuses each forbidden case and takes random
  and spoilt streams without a fault.
- **Tests**: `watchsim` (no ROM, the shared one); `vf2net --watchers 2 [--watch-late F] [--watch-ms MS]` (the ROM):
  two boards watching through a stand-in lobby, one from the start and one joining late, each the straight run's at
  every checkpoint and matching the players' hashes (the late one every one of them, from the match's start), a random
  fighters' match too (`--p1 R --p2 S12`: the guest's
  fighter from the start's tail); the players' rollbacks and waits the same as with none. `menutest` draws every new
  screen and checks the link parser. The game: `VF2_WATCH_CODE=XXXXXX` (watch at pass 60), `VF2_HOST_PUBLIC=1` (a
  listed room with `VF2_HOST_ROOM`).

## Where it stands

| Part | State |
| --- | --- |
| Save states | `vf2soak`: every frame rolled back 7, 20,000 frames, identical; `--delay` 1, 3, 12 and `--only-misses` identical |
| The adapter, two boards | `vf2net`: 4,000 frames in step at 40 ms each way, jitter 8; 12,000 with the score counted the same on all three boards |
| The game online | Two copies through a stand-in lobby: a room code's match, 2,800 frames in step (30 ms each way); a random match, 1,800; the sound board alone playing (music and effects) |
| `src/net` and its tests | VF3's: `nettest` 22, `delaytest`, `netfuzz` 2,000 runs, `roomtest` |
| The Online screens | VF3's (`assets/ui`, `menutest`'s pictures of every one): the room browser, Create room, a room's page, More, watching |
| Watching | `watchsim` (0, 1 and 50 watchers: the players' every count the same); `vf2net --watchers 2`: both watchers' boards the straight run's at every checkpoint |
| To do | A match against another machine (the Mac and the Deck), a far one, the relay; the Windows build checked (it links Winsock and WinHTTP) |

```sh
build/bin/vf2soak vf2.zip --random 1 --frames 20000     # the save state, every frame rolled back
build/bin/vf2net vf2.zip --random 1 --frames 4000       # two boards, 40 ms each way
build/bin/vf2net vf2.zip --random 1 --frames 6000 --watchers 2   # and two watching, one joining late
build/bin/watchsim                                       # watching, no ROM: the players the same with 0, 1 and 50
build/bin/wsfuzz                                         # the WebSocket's frame reader, ASan/UBSan
build/bin/vf2soundonly vf2.zip --frames 2400             # the match's sound board against the game's own
SDL_VIDEO_DRIVER=offscreen build/bin/menutest /tmp/shots  # the Online screens as pictures, no ROM
```

Rooms 2 (VF3's docs/ROOMS2-DESIGN.md; src/host/online_room.cpp, as VF3's): `VF2_ROOM2_CREATE=1` and `VF2_ROOM2_ENTER=CODE` (at pass 60), `VF2_ROOM2_READY=now|esc|away` (READY or AWAY: Start or Esc 1 s into GET READY, or AWAY once in), `VF2_ROOM2_FIGHT=win|lose` (this player's input at the table), `VF2_ROOM2_LEAVE_AT=N`, `VF2_ROOM2_SHOT=1`, `VF2_TEST_STORY_AT=s:open,s:key:K,s:shot:NAME,s:leaveline,s:joinline,s:readyon,s:readyoff,...`, `VF2_TEST_VS_ROUNDS=n`, `VF2_TEST_NET_DROP=S,D[,N]`, `VF2_TEST_DESYNC_AT=F` (main.cpp says what each does).

Not netplay, but a test hook as these: `VF2_UPDATE_URL=u` points the update check (src/host/update_check.h: Game > Check for updates, GitHub's latest release asked at the start, once a day; not on Android) at u instead of GitHub's API: http(s)://..., or file://... or a path (a JSON file, read as a 200 answer). Test runs (VF2_HIDDEN, VF2_QUIT_AFTER) ask nothing without it; `make test`'s updatetest checks the versions and answers.

Tests with the real game: `VF2_HOST_ROOM=1`, `VF2_JOIN_CODE=XXXXXX`, `VF2_RANDOM=1` (at pass 60, as the menu's),
`VF_LOBBY=http://127.0.0.1:8787` (a lobby on this machine), `VF3_NET_LAG` (the shared library's: a worse network),
`VF2_DUMP_BEGIN=file` (the state a match starts from), `VF2_MATCH_SOUND=file` (what the match's sound board played).

The online version (`vf2net::NET_VERSION`): changed only with what a match depends on (the board, the recompiler,
the adapter, the match's settings, the protocol); a test build plays only the same build.

Every release plays the last one online (the private repo's `tools/compat/compat.sh vf2 check` says COMPATIBLE
first): what a match gains goes behind an option that adds to the online version, VF3's "+dural" way, the plain version
and its match as the release's before while the option's off.

Cheats' random fighters online (VF1's way), Online > Settings > **Your fighter**: Normal is the plain online version
(v0.1.16) and v0.1.16's match exactly (its "VF2B" blob, nothing in the hello's `Identity::extra`, the same save
states), so it plays v0.1.16. Random or Seed adds `vf2net::RANDOM_TAG` ("+random") to the online version, so the lobby,
Random and the handshake meet only others with a random fighter (Random v Normal online isn't possible: the two are
told so, `options_apart` in online.cpp), and such a match plays the random fighters' protocol (the adapter's
`random_fighters`, from the version): each player's fighter in the handshake's `Identity::extra` ("" Normal, "R"
Random, "S<place>" a named fighter by its place in the book: the book and its order are part of the tag, a change to
them a new one), the host's in its blob too; the blob ("VF2C", `start_blob_random`: backup RAM, EEPROM, the secret
character, the stage's place, then the match's seed and the host's fighter) gives both sides one seed for every random
choice (Random's draws, the colours). `begin` turns everything off and forgets it, cold-starts, then (VF2C only) turns
them on from the cold start's RAM. While they're on, a save state carries the ROM bytes they change as a match goes (the
empty ROM they're made in and the tables by fighter number) and what they know; a load makes a player's fighter again
if the state's is another. Your fighter changes the identity at once (main.cpp's `online_identity`), and not while
hosting, joining or playing. `vf2soak --p1 R --p2 R` (every frame rolled back 7, 20,000 frames) and `--p1 AKILAUPAI
--p2 AKILAUPAI` (5 back), identical; `vf2net --p1 R --p2 R` (60 ms each way, jitter 15, 2% lost) and `--p1 AKILAUPAI`
(100 ms, jitter 30, 5% lost) in step with a straight run (a fighter on either side makes vf2net and vf2soak play the
random fighters' match; none, v0.1.16's). `random_fighter.cpp` is built with the game's float flags (its colours are in
the game's tables).

Game > Customize's looks online (VF1 Recomp's way, `vf2_netplay.h`'s look forms): one look a side, the one of Player
1's looks' online fighter (Customize > Options > Online look; looks.ini's `online`, else the first fighter wearing one),
worn when that fighter's picked, the others as made. Only in a pool's match (the random fighters' protocol: each
player's own fighter in the hello, the host's in its blob), in the extra's own form: `C` (none), looks::online_code's `C`
+ letters (the fighter in 4 bits, then the look's fields as the share code has them without its check: the longest
look, its colours any 15-bit RGB, 32 letters, src/net's whole extra; colours are game state on both boards, so they go
too), or `C=` + one of the forms above (a random fighter, a seed's). A release's begin refuses an extra it can't read
(the match never starts), so it's sent only to a game that knows looks: the lobby says, with no change to src/net or
the lobby. This build asks as its online version with `+looks1` (`vf2net::LOOKS_FLAG`, matched exactly: the share
codes' version 2, the moves by rows; the flag reset to `looks1` for Customize's first release, the unreleased builds'
`looks1` and `looks2` never out; a new form, a new flag, so two builds that can't read each other's looks play as made,
never refused), in the same pool, accepting `looks1`: the lobby's terms are a release's (the pool's, or an older version's),
which it meets as ever, and each side is told the other's version (`them`: a Quick match's answer, a code's join answer,
a code room host's guest, a Rooms 2 seat). A code's room's host made its session before anyone's in it: its welcome says
its look, which a release's game only shows (its blob has the release form); when the guest comes, the host's session is
made again for them, as for their terms. By address: never (no lobby to say). A match has looks only when both sides'
extras are this form and either has a look worn (`C` alone and `C=` + a release's setting are none: `Adapter::begin`,
the same on both sides, a watcher's too); otherwise every player plays as a release's (player 1 from the blob, player 2
from their extra's release form), its watch start a release's (the release's terms, `watch_blob` with player 2's
release form: a release's watcher watches two Customize games wearing no look), and this player, if wearing one, is told
once a session "Your look shows only to players with Customize". `begin` forgets every offline look first (`random_fighters_forget`), then puts each
look on through Random fighter's own way (`model2a::set_custom_looks`: made on the carrier as the select ends; the save
state then holds them). Watchers: the watch blob with the host's look in its fighter's place (`watch_blob_looks`); the
match's terms `+looks1`, so a release's watcher is told "another version (Customize)". The VS reveal: "LOOK: AKIRA".
A Rooms 2 room: the room's Random and custom fighters rule (ROOM2_RULE_RANDOM; Off by default) covers looks too. Off:
the lobby's seat terms carry no random fighters (r2_ruled) and the game itself sends no look either way
(`Online::room_rule_off`): every match the select's fighters as made, the log naming the room's rule (no "Your look
shows only..." notice). On: a look goes to a game that knows them, as in a Quick match.
Tests: `vf2net --p1 AK-.... --p2 LI-.... --watchers 2` (each look's share code; "a look worn" printed as each fighter
is in a fight on their carrier), `vf2net --p1 C=R --p2 LI-....`; lookstest's online forms.

The random stage's textures (`vf2net::STAGE_FLAG`, "stage1"): a match's random stage is its count of fights (work RAM
0x5b) put at the host's place in the list, the stage (0x64) with it, through the first select after Start. Every release
since v0.1.16 puts them on the select's first frame (mode 7), but the game loads the stage's textures from the count
from the first frame before (mode 6): parts of round 1's stage drew the first stage's textures for 5 to 20 seconds (9 in
10 matches: every place but 0; stages 7 and 9 the longest). Offline Stage select puts them on mode 6's first frame
(main.cpp's `stage_select`), and so does this way: a 1P game's count put back to 0 as its fight starts (the 1P
ladder's fight number, 0x54, 1), and a challenger's select still the release's (mode 7). It changes the match's state
from mode 6 on, so it's played only between two builds that have it, with no change to src/net, the lobby or
NET_VERSION: this build tells the lobby its version with `+stage1` (matched exactly), in the same pool, accepting it,
so the lobby's terms are a release's and each side is told the other's version (`them`); a host whose guest has it
starts the match with the blob "VF2D" (start_blob_random's "VF2C" otherwise), and the guest and every watcher play the
blob's way, so the two sides never differ. Against any other build (a release, by address, a guest the lobby said
nothing of): the release's way, its states hash for hash (compat.sh's matches). A watched match with it: its terms with
`+stage1`, so a release's watcher, which can't start its blob, is told it's another version. A new form, a new flag.
Tests: `vf2net --stage N --stage-early` (in step; states differ from the release's from mode 6 on, as they should);
VF2_TEST_STAGE_PLACE=n (the host's place, for pictures of each stage).
Both flags in one build: its version `+stage1+looks1` (each flag found among the `+` parts), accepting both;
a match with both carries both in its terms (`+looks1+stage1`), and a watcher strips either, in either order.
