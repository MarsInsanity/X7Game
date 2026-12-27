X7 Game - your data (X7DATA)
============================

Everything here is yours: X7 Game never deletes or formats this partition
once it exists, also when you flash a newer X7 Game image onto the card
(with balenaEtcher or Rufus in image mode; back up first anyway).

  roms\<system>\   your games, one folder per system (RecalBox names):
                   nes, snes, gb, gbc, gba, megadrive, mastersystem,
                   gamegear, pcengine, psx, neogeo, mame, fbneo, ...
                   (mame and fbneo: arcade games, run by FB Alpha 2012:
                   CPS-1, CPS-2 and Neo Geo sets, by their zip names)
  bios\            BIOS files some systems need (e.g. PlayStation)
  saves\           game saves and save states
  screenshots\     screenshots
  cheats\          cheat files: cheats\<system>\<game>.cht, in the system's
                   folder as in roms\ and with the game file's name (e.g.
                   cheats\snes\Super Metroid (USA).cht); cheats\<emulator
                   core>\<game>.cht also works. Files from
                   libretro-database can be copied as they are: <game>.cht,
                   then <game> (<ending>).cht for GameShark, Action Replay,
                   Game Genie, Game Buster, Code Breaker, CodeBreaker,
                   Xploder and Pro Action Replay
                   (PlayStation: system\pcsx4all\cheats\<disc ID>.txt first,
                   else cheats\psx\<game>.cht; a cheat that crashes its game
                   at start: edit or delete that game's cheat file here)
  music\           music (mp3, flac, ogg, ...)
  videos\          videos (mp4, ...)
  photos\          pictures
  overlays\, shaders\, system\, userscripts\
                   for the frontend and emulators (coming later)

Missing folders are created again at every start. You can add your own.

On the console this drive is /share.

Updates: copy an x7game-...x7update file here and switch the console on.
