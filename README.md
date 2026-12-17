# gta-crashfixes

Small, standalone crash fixes for **GTA Vice City** and **GTA San Andreas** (PC, classic builds), plus
**gamedetect**, a tiny C library and command-line tool that tells which GTA game and which build an
executable is.

Each fix is one `.asi` plugin with one source file. It checks the game build first and does nothing at
all on any other build, or if the code it would touch is not the stock code. None of the fixes changes
gameplay: each one turns a specific crash into the behaviour the game would have had without the bug.

| Plugin | Game / build | Crash it removes |
|---|---|---|
| `VCExitCameraFix.asi` | Vice City 1.0 | crash when quitting to the desktop, `gta-vc.exe+DFAE3` |
| `SAScriptCommandFix.asi` | San Andreas 1.0 US | crash when a CLEO script uses a command nobody provides (`null+0`, return `0x469FF7` / `0x469EF7`) |
| `SAVorbisStubFix.asi` | San Andreas 1.0 US | crash when a cutscene, the radio or music starts with an ASI loader in place of `vorbisFile.dll` (`null+0`, return `0x50250E`) |
| `SAFrameUnlinkFix.asi` | San Andreas 1.0 US | random crash while moving around the map, `gta_sa.exe+3F05D8` |

## Install

1. Install an ASI loader if you do not have one yet (for example
   [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader)).
2. Copy the `.asi` files you want next to the game exe (or into the `scripts` folder, if your loader
   uses one).
3. Start the game. Each plugin writes a short `<plugin>.log` next to itself: one line when it is
   installed, and one line each time it prevented a crash (the first few times only).

To remove a fix, delete its `.asi`. The plugins do not write to any game file.

## Build

Requirements: Windows, Visual Studio 2019 or newer (or the Build Tools) with the C++ workload.

```bat
build.bat
```

builds `build\*.asi` (x86), `build\gtadetect.exe` (x86), `build\gtadetect64.exe` (x64), and runs the unit
tests in `tests\` (they feed the fixes made-up faults; no game is needed).

## The fixes

Addresses are virtual addresses in the stock exe of the build named. No game code or data is included in
this repository; the plugins only compare a few bytes at each patch site before touching it.

### VCExitCameraFix — Vice City 1.0, crash on exit at `gta-vc.exe+DFAE3`

- **Symptom.** Choosing *Exit game* in the menu ends with a crash instead of a clean exit. The fault is in
  the camera's matrix destructor (`gta-vc.exe+DFAE3`), called from the C runtime's exit.
- **Root cause.** At start-up the game registers the destructor of the global camera object (`TheCamera`,
  `0x7E4688`) in its chain of global destructors, using a 12-byte node `{next, destructor, object}` at
  `0x703688` (registered by the static initializer at `0x486EA0`). On the affected machines the node's
  *object* field is overwritten while the game runs: at exit it holds a small number instead of
  `0x7E4688`, so the chain walker (`0x645C00`) calls the camera destructor on a bogus address. All
  affected setups we looked at ran a CLEO library; the exact writer is not identified yet.
- **Fix.** The exit path's call to the chain walker (`call 0x645C00` at `0x66393F`) is redirected through
  a stub. The stub checks the node; if it differs from what the game registered, it restores the
  destructor and object fields, and if the *next* field no longer points into the exe image it cuts the
  chain there (what follows are the game's own static objects; nothing is saved by their destructors).
  Then it continues into the original chain walker with all registers untouched.
- **Guard.** Vice City 1.0 confirmed by `gamedetect`, plus the exact bytes of the registration code and
  of the exit call.

### SAScriptCommandFix — San Andreas 1.0 US, CLEO command without a handler

- **Symptom.** The game crashes a few seconds after a save is loaded; the crash address is tiny
  (`0x00000000`, `0x0000FFFF`, `0x00000507`, ...) and the return address is `0x469FF7` or `0x469EF7`.
  Usually a CLEO script needs a newer CLEO version or a CLEO plugin that is not installed.
- **Root cause.** The script interpreter calls each command's handler through a table of function
  pointers: `CRunningScript::Process` at `0x469FF5` (`call edx`) and `CRunningScript::ProcessOneCommand`
  at `0x469EF5`. For a command nobody registered the slot is empty, or (in the second function) the
  command number indexes past the end of the game's own table; the call jumps to address 0 or garbage.
- **Fix.** A vectored exception handler matches exactly this fault: an execution fault at an address
  below `0x10000`, a return address of one of the two call sites, and `ecx` pointing at a script object
  with a sane instruction pointer. It then stops that one script (its wake-up time is set to the maximum,
  so the interpreter never runs it again) and returns from the call the way a handler returns
  (`ret 4`, `al = 1`). Everything else keeps running. The log names the script and the command, so the
  player knows which mod needs what.
- **Guard.** San Andreas 1.0 US confirmed by `gamedetect`, plus the bytes of both call sites. No game code
  is patched; the exception handler is the only hook.

### SAVorbisStubFix — San Andreas 1.0 US, ASI loader as `vorbisFile.dll` without `vorbisHooked.dll`

- **Symptom.** The game crashes when the radio, a mission audio stream or a user track starts; crash
  address 0, return address `0x50250E`.
- **Root cause.** An ASI loader installed as `vorbisFile.dll` forwards the game's Ogg Vorbis calls to the
  original library, which it expects as `vorbisHooked.dll`. If that file is missing, its `ov_*` exports
  are `jmp [pointer]` stubs with an empty pointer, so every `ov_*` call of the game's Vorbis decoder jumps
  to 0; the first one is `ov_open_callbacks` (`0x502509`).
- **Fix.** A vectored exception handler recognises this exact fault (execution at an address below
  `0x10000`, with the return address of one of the decoder's seven `ov_*` calls on the stack:
  `0x50250E` open, `0x502520` info, `0x5024AD` read, `0x502428` clear, `0x502628` / `0x502656` /
  `0x50269E` time total / tell / seek) and continues in the plugin's own implementation of that function,
  with the stack left as the game set it up. The plugin serves a **silent stream of the track's real
  length**: the open reads the Ogg headers through the game's own callbacks (channels and sample rate from
  the identification header, the length from the last page's granule position), `ov_read` returns
  silence up to that length, and the time functions follow it. Cutscenes and missions keep their timing
  (a cutscene waits for its audio to finish, so simply failing the open would leave it stuck); only the
  sound is missing. The log tells the player to restore `vorbisHooked.dll`.
- **Guard.** San Andreas 1.0 US confirmed by `gamedetect`, plus a direct call at each of the seven sites.
  No game code is patched.

### SAFrameUnlinkFix — San Andreas 1.0 US, `gta_sa.exe+3F05D8`

- **Symptom.** A random crash while driving or flying, reading address `0x9C` (or garbage `+0x9C`). Not
  tied to any one mod.
- **Root cause.** `RwFrameRemoveChild` (`0x7F05A0`) unlinks a frame from its parent by walking the
  parent's child list (`+0x98`, then each child's `next` at `+0x9C`). It is reached from
  `CEntity::DeleteRwObject` when the renderer drops a far entity. In the crashing cases the frame's parent
  pointer (`+0x04`) refers to memory that was already freed and reused, so the walk reads garbage or runs
  off the end of a list that never contained the frame.
- **Fix.** The function's first instruction becomes a jump to a guard that performs the same walk under an
  exception handler. If the frame is on its parent's list (the normal case) the original code runs
  unchanged. If not, the parent is not touched and the frame is detached exactly as the original code
  detaches it after a successful unlink (continuing at `0x7F05FA`). A dirty-list link of the frame that
  is no longer readable is dropped together with its dirty bits.
- **Guard.** San Andreas 1.0 US confirmed by `gamedetect`, plus the 11-byte stock prologue. If another
  plugin already hooked the function, this one stays off.

## gamedetect

`gamedetect/gamedetect.h` + `gamedetect/gamedetect.c` (C99, no dependencies beyond Windows for the
file/process readers).

| Game | Builds |
|---|---|
| GTA III | 1.0, 1.1, Steam |
| GTA Vice City | 1.0, 1.1, Steam |
| GTA San Andreas | 1.0 US, 1.0 EU, 1.01 US, 1.01 EU, Steam, Rockstar Games Launcher |
| GTA V | Legacy (`GTA5.exe`), Enhanced (`GTA5_Enhanced.exe`) |

How:

- **III / VC / SA**: the C runtime start of each build is at a known address, so one dword there names the
  build (the same probes [plugin-sdk](https://github.com/DK22Pac/plugin-sdk) uses). For the main builds a
  second, independent witness is checked: a data string at its known address (`confirmed = 1`). Data
  rather than code, because by the time a plugin looks, another plugin may have hooked any function.
- **Packed or protected exes** (SecuROM, UPX, ASPack, the launcher build): the start-up code is not
  readable yet, so the build is only *named* (`how = entry`) by the PE entry point, by the packer stub's
  final jump to a known start, or by a section name. The variant (`hoodlum`, `compact`, `securom`,
  `packed`, `encrypted`) comes from the section table.
- **GTA V**: a PE32+ x64 image whose version resource names `GTA5.exe` or `GTA5_Enhanced.exe`.

Everything is read through a callback, so the same code checks an exe file on disk (sections are mapped
the way the Windows loader maps them) or the running process:

```c
#include "gamedetect.h"

gd_info gi;
if (gd_detect_self(&gi) && gi.build == GD_SA_10US && gi.how == GD_HOW_CODE && gi.confirmed) {
    /* safe to patch San Andreas 1.0 US addresses */
}
```

Command-line tool:

```
> gtadetect "C:\Games\GTA San Andreas\gta_sa.exe"
C:\Games\GTA San Andreas\gta_sa.exe: game=sa build=sa-1.0us variant=hoodlum how=code confirmed=1 machine=014C ep=00424570 sections=01
```

Exit code 0 when every file was identified. `gtadetect.exe` (x86) and `gtadetect64.exe` (x64) read the
same files; only the process that hosts the library differs.

## Credits

The fixes were found while analysing crash reports for LC Mods ([libertycity.net](https://libertycity.net)).
Build probe addresses follow plugin-sdk. Thanks to the authors of the ASI loaders, CLEO and SilentPatch,
whose work made modding these games possible.

## Author and license

Written by Evgenii Sokolov. MIT — see [LICENSE](LICENSE).

---

## Кратко по-русски

Отдельные `.asi`-исправления вылетов GTA Vice City 1.0 и GTA San Andreas 1.0 US и библиотека
`gamedetect`, определяющая игру и сборку по exe (III, VC, SA, GTA V Legacy/Enhanced). Каждое исправление
сначала проверяет сборку и байты в месте правки и на любой другой сборке ничего не делает. Установка:
ASI-загрузчик, затем `.asi` рядом с exe игры. Сборка: `build.bat` (Visual Studio с C++). Лицензия MIT.
