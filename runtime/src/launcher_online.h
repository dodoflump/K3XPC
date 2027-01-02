// The launcher's ONLINE pages (docs/ONLINE.md): a name, the servers a player was invited to, and the link that leads to one. launcher.cpp draws them and passes keys, clicks and buttons on; what they
// do is in launcher_online.cpp, typing in launcher_entry.cpp. They are K2XPC's, less what Killzone 3 does not have yet: a server on this PC, friends, clans, public servers, a second player.
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iosfwd>
#include <string>
#include "launcher.h"
#include "launcher_entry.h"

void launcher_args(int& argc, char** argv);        // takes out an invitation or an account that was dropped on K3XPC.exe

namespace online {
struct Host { void* window = nullptr; std::function<void(const wchar_t* choose)> refresh; std::function<void()> start, save; std::function<bool()> ready;
    std::function<std::filesystem::path(const std::wstring& title, const wchar_t* kinds)> pick; std::function<std::filesystem::path(const std::wstring& title, const std::filesystem::path& name)> place; std::function<void(const std::filesystem::path&)> show; }; // Linux, where the launcher has them: a file to open, a place to save one, a folder to show
    // window: HWND; refresh: the buttons anew, with the one called `choose` chosen; start: the game; save: k3xpc.cfg; ready: the game can be started
using Add = std::function<void(const std::wstring& label, std::function<void()> act)>;
using Row = std::function<void(const wchar_t* label, const std::wstring& text, uint32_t color)>;
using Say = std::function<void(const std::wstring& text, uint32_t color)>;

bool key(const std::string& k, const std::string& v); // an entry of k3xpc.cfg; false: not one of these pages'
void keys(std::ostream& f);
void load();                                       // once k3xpc.cfg was read
bool direct();                                     // --play: whether the game can start without the launcher's window
LaunchChoice finish(LaunchChoice c);               // what was chosen, with the online settings (KZ_NET) when ONLINE is on

void attach(Host h);
void detach();                                     // the window is closing
bool open();                                       // one of these pages is shown, not the game's
int buttons(const Add& add, const std::wstring& keep); // theirs; the one to choose: that called `keep`, if it is still there; -1: the game's page has its own; -2: none, a key of the drawn keyboard is chosen
void main_button(const Add& add);                  // below PLAY on the game's page
void play();                                       // PLAY
bool back();                                       // Esc and B; false: on the game's page
const wchar_t* title();                            // of the page
bool list();                                       // it has a list to go through
const wchar_t* back_word();                        // what Esc does
bool steer(int d);                                 // goes through the list
bool click(float x, float y, bool down);           // the same for the mouse, and the drawn keyboard
void drop(const std::filesystem::path& file);      // a file dropped on the window
bool paste();                                      // Ctrl+V; false: what was copied is no link, and a text is being typed
void focus();                                      // the window came to the front: a link may have been copied meanwhile
void follow();                                     // every tick
std::wstring key_of_page();                        // everything these pages show that can change
void texts(const Row& row, const Say& say, const entry::Cell& cell, float& y);
void main_texts(const Row& row, bool ready);       // on the game's page
std::wstring host_message();                       // SERVER MSG there, the last of its rows: two lines at most, and only where there is room left. Somebody else's words: to read, never a link
}
