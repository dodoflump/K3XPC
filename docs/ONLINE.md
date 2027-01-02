# Online play for Killzone 3 (off by default)

The game brings its own online client, as Killzone 2 did: Sony's Medius for sign-in, lobbies and matches, and small XML files (SVO) for the rest. What it needs from the console is sockets, "the network is up", a signed-in identity and a web library.
Unless it is switched on nothing of this is there and `offline.cpp` answers as before: the program opens no connection for it, and the launcher asks nobody before ONLINE is opened (once a server is joined: the chosen one, from the start).

Most of it comes from [K2XPC-MP](https://github.com/Palamartchuk/K2XPC-MP) by Palamartchuk (`online/LICENSE.txt`), and is the same as online play in K2XPC. What the messages of Killzone 3 look like was written down by
[Project Helghast](https://github.com/undecuple/project-helghast) (`port/net/rt_capture.c`, MIT). K3XPC has no server in it.

**To play:** ONLINE in the launcher, then a server: a public one if there is one (JOIN), or a link that somebody sent (copy it, OPEN INVITATION). Choose a name, PLAY, and in the game MULTIPLAYER, FIND MATCH.

## Files
- **The same as in K2XPC:** `account`, `friends`, `invite`, `join`, `json.h`, `net_settings`, `p256.h`, `player_key`, `rpcn`, `server_browse`, `server_list`, `tls_link.h`, `tunnel`, `files.h`, `by_system.h`, `launcher_entry`. What they do and what goes over the network: K2XPC's docs/ONLINE.md. Their texts
  say K2XPC, and the launcher turns that into K3XPC. Only the place of the public list differs. Not all of it is used here: Killzone 3 has no server on this PC, no list of matches over all servers, no friends page and no second player.
- **`net.cpp`:** K2XPC's, without what knows addresses of Killzone 2. New are `getsockopt`, `socketpoll` and `net_dial`.
- **Only Killzone 3:** `kz3_http.cpp` (the console's cellHttp, 22 calls: one plain HTTP connection for each request, through the tunnel when there is one), `kz3_online.cpp` (further PSN calls, and cellVoice, which is there and silent), `kz3_people.cpp` (friends, presence, invitations), `launcher_online.cpp` (the ONLINE pages).
- Three things that only an online match uses, as in K2XPC: `cellAudio` takes the headset's port and levels above 1, and joining a thread that has ended says so.
- No hook and no export is new, so nobody's game code has to be built again.

## In the game
- **Friends and invitations** (`kz3_people.cpp`): the PSN calls for friends, presence and messages are answered from the server's `people.do`, asked every three seconds until a minute after the sign-out. Everybody who may play on the server is a friend. INVITES takes the newest invitation, without the console's window; a notice in the picture tells that one has come.
- **Keyboard and mouse:** online the game removes a player whose controller is still for 200 seconds ("due to inactivity"), and keys do not pass through a controller (INPUT_KZ3.md). So while they are in use, `show_life` in `input.cpp` lets the game see the left stick pushed for a moment every 10 seconds; nobody walks by it (`kz3_input.cpp`, 4DD428).
- **CHEATS and the mouse's AIM ASSIST are off online** (`net_online` in `net.cpp`): from the sign-in to the sign-out, and in a match until its level ends, also when the server is gone. The row AIM ASSIST says OFF there and does not change. What the player has set stays for the campaign, Co-op and BOTZONE, also after
  SET TO DEFAULT online. A controller keeps the aim assist of the PS3 game.
- `offline.cpp` logs the game's network errors; with online play on, `port_menu.cpp` leaves the game its own text for them.

## What the player has earned
Rank, points and unlocks online are the server's. It sends them at the sign-in, and the game writes them into the save, at +D3A8 of the profile (200 numbers with their names). The campaign and its statistics lie elsewhere in the save, and trophies are files of their own.
BOTZONE adds nothing to it: its matches have the byte +264 of the kind of game (15FCF80 +778) set, with which the end of a match counts nothing (51C5F8).
A save from a PS3 has there what was once earned on Sony's servers. The first sign-in replaces it, so the launcher copies every save before it goes online for the first time, into `userdata/before_online`, and without that copy it does not go online (`keep_save`). To have it back, the copy takes the place of the PROFILE.DAT in the save.

## Settings
- **ONLINE is off** until somebody joins a server, and ONLINE PLAY: OFF switches it off again. Then neither the launcher nor the game opens a connection to a server.
- **On the first page** of the launcher, while ONLINE is on, NOW says how many are on the chosen server, asked every 15 seconds (`/k2mp/info`; nothing is said of who asks but the version). Switched off, it asks nothing more, and an answer that is still on its way is thrown away; the same with another server and at the end of the launcher. SERVER MSG is a message from the server's host (`message`, up to 120 characters), two lines at most and only where there is room left. It is a stranger's text: only shown, never a link and never copied, and left out when it has anything invisible in it, line breaks or signs that turn the direction (`message_fits` in `join.cpp`).
- **The launcher says its version** to a server (`Client: K3XPC 1.3.1`), from the program's own version details, so that hosts know which ones are about. Anybody can say anything there, so nothing hangs on it. Whether the two fit together is `server_version`.
- **Public servers** are in `online/server.txt` of this repository, one link in each line. The launcher reads it from raw.githubusercontent.com when somebody who has no server opens ONLINE (so GitHub sees the player's address, and the servers on the list do too), and offers the first server that answers. It keeps a copy
  (`userdata/servers_public.txt`) for when the file cannot be reached. It is the only place that names a server: nobody's address is in the program.
- `userdata/player.cfg` has the name and its key, sealed for this Windows user; `servers.json` the servers. One of them that cannot be used is left out and stays in the file, the others work; a list that cannot be read is not written over. `online.cfg` and `online_root.der` are written before each start for the game.
- A copy of the account is kept in `%LOCALAPPDATA%\K2XPC\accounts`, where K2XPC keeps it too: it is the same account for both games. MY ACCOUNT, SAVE MY ACCOUNT writes it into a file.
- For tests: `KZ_LAUNCHER_SHOTS`, `KZ_LAUNCHER_KEYS` (also `=text` and `paste`), `KZ_LAUNCHER_CLIP=<file>` in place of the clipboard, `KZ_ONLINE_PUBLIC=<file>` in place of `online/server.txt`, `KZ_ACCOUNT_HOME`.

`KZ_NET=C:\test\net.cfg` names a settings file, whatever the launcher says, with one `name = value` a line, the same as for K2XPC. For a server on this PC two lines are enough:

    server = 127.0.0.1
    name = Player1

All names under scee.com, scea.com, sce.com and playstation.net lead to that server, everything else is refused. The game asks `killzone3ps3.online.scee.com` first, port 10071. The server has to give the address of its SVO with `http://`: https is not there.

## Tests
`bash tests/online/run.sh` builds and runs them; no game is needed. `off`: without `KZ_NET` nothing is different. `on`: sockets, ticket, web requests, what is off online. `shared`: K2XPC's tests of the shared files, and the public list.

Not here: voice chat (the game's voice library is there and silent), the choice between servers in the game, clan tournaments.
