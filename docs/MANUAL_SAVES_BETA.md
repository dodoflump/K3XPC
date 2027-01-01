# Manual saves for solo campaign (Windows beta)

Use five numbered slots and one quicksave to return to a point between
checkpoints. **Continue** and **Restart Last Checkpoint** still load the
game's own checkpoint. Manual saves are optional and disabled by default.

## Try the beta

This version targets K3XPC 1.2.4 on Windows with BCUS98234 update 1.14.
It supports offline solo campaign only. Co-op, split-screen and multiplayer
are excluded. The snapshot represents one player and one campaign world.

1. Build the Windows runtime from this branch using [BUILD.md](BUILD.md).
   Keep the new `K3XPC.exe` and its SDK files in a separate beta directory.
   Copy [Start-ManualSavesBeta.ps1](../tools/package/Start-ManualSavesBeta.ps1)
   beside that executable.
2. Use PowerShell 7.4 or later in the beta directory. Replace the example
   path below with the root of your existing built game. It should contain
   `game` and `UPDATE AND GAME DATA HERE`. The first command checks paths
   without launching. The second starts the beta.

   ```powershell
   .\Start-ManualSavesBeta.ps1 -GameRoot 'C:\Games\K3XPC' -CheckOnly
   .\Start-ManualSavesBeta.ps1 -GameRoot 'C:\Games\K3XPC'
   ```

3. Start a solo campaign in the beta profile. Reach a normal checkpoint,
   wait for the autosave to finish and regain control before trying to save.
   A valid checkpoint buffer and a known difficulty are required.

The script sets `KZ_MANUAL_SAVE_PROBE=1` for the launched process and uses
`manual-save-probe-userdata` beside the beta executable. The runtime checks
that profile path and the expected game functions before enabling the menus.
The launcher reuses the game files and gives the beta its own profile.
Keep that folder when updating and back it up before testing. A mission
change can trigger a normal autosave **inside the beta profile**.

## Controls

| Action | How to use it |
| --- | --- |
| Save, load or delete | Pause solo campaign and choose **Manual Saves (Beta)**. Overwrite and delete require confirmation. Back cancels. |
| Load after restarting | Choose **Campaign → Load Manual Save (Beta)**. The list includes the quicksave. |
| Quick Save | **F5** replaces the quicksave only. Wait for **Quick save complete** before exiting. |
| Quick Load | **F8** loads the quicksave without confirmation. Unsaved progress will be lost. |
| Change keys | Use **PC Settings → Mouse and Keyboard**. The menu shows the current bindings. If a default key was already in use, check for an unbound action. |

The files live under `manual-save-probe-userdata/manual_saves/` as
`campaign-1.kzs` through `campaign-5.kzs` and `quicksave.kzs`.

Use the hotkeys during ordinary gameplay. Menus, movies, death and some
scripted sequences can block requests. Avoid saving during vehicle sequences
or transitions. An accepted hotkey request can wait up to five seconds for
loading and checkpoint activity to settle. The save captures the moment
it runs. You can still take damage while a quickload is queued. Repeated
presses do not stack. Pausing, dying or leaving solo play can cancel a
pending request. After respawning, press Quick Load again once in control.

## What to expect after loading

The game reconstructs the world from its native campaign snapshot. In testing,
position, overall ammo, grenade counts and enemy kills persisted. Some
temporary details can change during reconstruction.

- **Rounds in the magazine.** A partially used magazine can come back full.
  The beta leaves the weapon's own restore behavior in place. It does not
  force individual weapon counters.
- **Enemy bodies.** Enemies killed before saving stayed dead in testing,
  but their bodies could disappear. The native restore does not reliably
  recreate temporary objects.
- **Health.** The game handles health and regeneration normally.

Exact magazine contents and body persistence are possible follow-ups.
Neither issue blocked campaign progress in the sections tested.

## How loading works

A same-section restore uses the game's native checkpoint reader. It supplies
the selected snapshot for the read, then restores the previous buffer when
the same world and allocation are still valid. If the snapshot and live
checkpoint are incompatible at the final read, the game may fall back to
its own checkpoint.

**Cross-mission loading is experimental.** Continue can lead to a different
checkpoint, so the beta first starts the saved section through Mission Select.
The start point must be available in this profile. The beta checks the
section and difficulty again before handing the snapshot to the game. A
mismatch stops the manual restore. Older slots with unknown difficulty can
only be loaded in their original section. Save again there in a new slot
to record the difficulty.

A loading screen covers the transition and blocks gameplay input. The beta
requests a skip for the mission intro as loading permits. Normal story
movies and audio settings are unchanged. A mission transition can wait up
to two minutes and the native restore has a separate 15-second timeout.
Pause and choose **Cancel Manual Load** to stop waiting. This leaves you
in the mission that has loaded. Reopen pause for the normal options.

The reader checks file size, format, title ID, context, snapshot structure
and checksum. It accepts V2 and V3 slots and ignores the old V3 magazine
extension. Use your own saves. The checksum detects accidental damage and
does not establish where a file came from.

## Review checklist

- Save in two different slots. Cancel an overwrite and a deletion, then
  restart the game and confirm the original slots still load.
- Load a different mission and difficulty. Verify the location, objectives
  and difficulty. Check that Continue and Restart still use native checkpoints.
- Rebind Quick Save and Quick Load. Check both menu hints and actual keys.
  Try repeated loads during a transition and a queued load interrupted by death.
- Check that co-op, movies and restricted states prevent manual saves.
- For unexpected behavior, include the section, difficulty, action and
  relevant `manual saves:` lines from `probe-stderr.log` in the beta directory.
  Copy those lines before the next launch.
