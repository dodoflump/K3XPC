// Online play (net.cpp). Off, and without any effect, unless KZ_NET names a settings file.
#pragma once
#include "runtime.h"
ImportFn net_lookup(const char* name);   // the online version of an import; nullptr: offline.cpp's is used
void net_callbacks(PPUContext& ctx);     // what the network has to tell the game, on its own thread
bool net_online();                       // a match with other players, or signed in at a server (from the sign-in to the sign-out). SKIRMISH and the campaign: no
struct NetSettings;
void net_go(const NetSettings& s, const std::string& id); // the next sign-in is at this server, id: of its certificate (warzone.cpp); while the game is signed out
std::string net_at();                    // the id of the server the game is at, or was at last; empty: none yet
bool net_interrupted();                  // the line to the server was cut a moment ago, and the server answers again (only known with a tunnel)
void net_import(const char* name, ImportFn f); // one more function that is there only with online play on
bool net_says();                         // log = 1 in the settings
uintptr_t net_dial(const std::string& host, u16 port, std::string& wrong); // a connected TCP socket to one of the game's servers by its old name, the same way as the game's own sockets, tunnel and all; ~0 and a reason. Waits up to 7 seconds
u32 net_errno(u32 e);                    // sets the game's error number; returns -1
void kz3_callbacks(PPUContext& ctx);  // Killzone 3: what the console tells the game later (kz3_online.cpp)
