==============================================================
  MINICRAFT @VERSION@ FOR R36S  (ArkOS / dArkOS)
==============================================================

WHAT YOU NEED
-------------
- An R36S running ArkOS or dArkOS.
- PortMaster. On the console, open the "Options" menu, then
  "Tools": "PortMaster" should be listed there.
  If it is not, install it first from https://portmaster.games


WHERE THE GAME GOES (copying to the SD card from a PC)
------------------------------------------------------
1. Turn the console off.
2. Take out the SD card that holds your games and put it in the PC.
   - With ONE card: open the partition called EASYROMS.
   - With TWO cards: use the second one (the games card, "roms2").
3. Open the folder called  ports
4. Copy these two things from this .zip INTO "ports":

        Minicraft.sh        (a file)
        minicraft           (a folder)

5. It must look EXACTLY like this:

        ports/
        |-- Minicraft.sh
        `-- minicraft/
            |-- minicraft.aarch64
            |-- minicraft.gptk
            |-- port.json
            `-- ...

   WRONG:  ports/minicraft_..._r36s-arm64/Minicraft.sh
   RIGHT:  ports/Minicraft.sh

6. Eject the card safely, put it back in the console, turn it on.
7. Go to the "Ports" menu and open "Minicraft".

If it is not listed: press Start on the main menu and restart
EmulationStation, or reboot the console.


CONTROLS
--------
  D-pad / sticks ....... Move (in 3D: walk and turn)
  A  or  R1 ............ Attack / use held item / confirm
  B, X  or  L1 ......... Inventory / use furniture / back
  Y .................... First-person view on or off
  Start ................ Menu key
  Select + Start ....... QUIT THE GAME

The game does not save: when you quit, your progress is lost.


IF SOMETHING GOES WRONG
-----------------------
- Put the card back in the PC and open  ports/minicraft/log.txt
  It records what happened the last time you started the game.
- If  ports/minicraft/minicraft-crash.txt  exists, the game
  closed because of an error. Send both files with your report.
- "version GLIBC_... not found": you are not using this zip,
  but the regular Linux build.
- Some R36S units are "clones" that ship with EmuELEC instead of
  ArkOS (the partition is called EEROMS or EMUELEC). This port is
  made for ArkOS / dArkOS with PortMaster.
