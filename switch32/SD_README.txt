Vista: where things go on the SD card
=====================================

Copy this folder's contents onto the root of the SD card and MERGE folders
(never "Replace": that would delete what is already on the card).
Vista also makes these folders itself the first time it starts.

Coming from switch/vita3k32 (Vista's folder before it was renamed)? Its first
start moves everything from switch/vita3k32 into switch/vista by itself and
makes your HOME menu shortcuts again. Make Vista's own HOME menu icon again
for the new place (sphaira: Homebrew > Vista > Install Forwarder), delete the
old icon, and delete switch/vita3k32 once only its old .nro is left in it.

switch/vista/vista.nro
    The emulator.

switch/vista/install/
    Things to install. They show in the home screen's Library (press R):
    (a console that is not online can get everything this way, from a computer)
    pick one and Install, or press Y there to install everything.
      - a game:      a folder for it (any name) holding its .pkg and its
                     work.bin; its update and DLC .pkg files can go in it too.
                     Several games: one folder each, all at once.
                     (One game can also go straight in install/, .pkg and
                     work.bin side by side, or as one .zip of the two.)
      - homebrew:    .vpk, .zip or .7z
      - a port of an Android game (so_loader): its .vpk and its data folder
                     side by side, or the port's whole folder; the data
                     goes to ux0:data by itself
      - firmware:    PSVUPDAT.PUP (from PlayStation's PS Vita system software page)
      - the shader compiler: the PIB Configuration Tool's .vpk, as its GitHub
                     release has it (2 MB): Vista takes the compiler out of it

switch/vista/wallpapers/
    Your own pictures (.png or .jpg, 1280x720 looks best) for the home
    screen: Settings > Theme > Wallpaper. Screenshots you take on the Switch
    (saved to the SD card) are listed there too.

switch/vista/icons/
    Icons you chose for games (Choose icon in a game's options, from
    SteamGridDB: it needs your free API key from steamgriddb.com, under
    Settings > Network). Delete one to go back to the game's own.

switch/vista/forwarders/
    The HOME menu shortcuts' settings (Add to HOME Menu in a game's options).
    Delete a shortcut from the HOME menu itself.

switch/vista/vita/
    The Vita's own drives: ux0: is vita/ux0, ur0: is vita/ur0.

  vita/ur0/data/libshacccg.suprx
      Sony's shader compiler, for vitaGL homebrew (Mario Kart Wiita, GTA SA...).
      Without it, the Library shows "Shader compiler" under Ready to install:
      Download gets it from the PIB Configuration Tool's release on GitHub
      (needs the Switch online; the file is checked before it is installed).
      Offline: put the tool's .vpk in switch/vista/install instead.
      (This SD_CARD folder has it already, taken from the PIB Configuration
      Tool; it is not part of the build and is never replaced.)

  vita/ux0/data/
      Homebrew data, as each one's guide says (ux0:data/gtasa,
      ux0:data/mkw, ...). A port's page in the Store says which of your own
      game's files it needs, about how big they are, and the folder here.

  vita/ux0/tai/config.txt
      taiHEN plugins for games, e.g. Minecraft Enhanced:
          *PCSE00491
          ux0:app/PCSE00491/sce_module/mce.suprx
      (ioPlus and other kernel plugins are not needed.)

  vita/ux0/app/<TITLE ID>/
      Installed games. Files a guide says to copy "into ux0:app/<ID>" go here.

  vita/ux0/rePatch/<TITLE ID>/   and   vita/ux0/reAddcont/<TITLE ID>/
      Mods: files here replace the game's own (app0:) or its add-ons'
      (addcont0:) files of the same name.

switch/vista/vita3k.log
    What happened in the last session; vita3k-previous.log is the one before.
