BT3 Xbox 360 {{VERSION}}
Version {{VERSION}}
================================================

THIS VERSION IS AN ALPHA (A PRE-RELEASE). The stable version is 1.2.3. This alpha adds
experimental support for modified ISOs (section 8). It is not recommended if you only want to
play the original ISO of BT3 or the original ISO of BT4: for those, use 1.2.3.

1. WHAT YOU NEED
----------------

* Xbox 360 that can run .xex files.
* Your own ISO of the USA release, SLUS-21678, for Budokai Tenkaichi 3 (BT3).

    Size:    3,020,816,384 bytes
    MD5:     350404a81de912347c8b262542fed970
    SHA256:  93f1f911e9a2bbdf92e5794fc3075ddf3f87db3df4b1cb8cfbb0448721c91172

* 10 GB of free space.

For Budokai Tenkaichi 4 (BT4), which is optional:

* Your own ISO of Budokai Tenkaichi 4, Beta 14 Rev2, English, unmodified. Size: 5,914,853,376
  bytes.
* A Windows or Linux PC to convert it (section 3, option B), with about 12 GB free.

For a modified ISO of either game, which is optional and experimental, see section 8.

2. INSTALLING
-------------

1. Copy the whole bt3-x360 folder to the console, to a place your dashboard scans for games,
   for example Hdd1:\Games\bt3-x360.
2. Copy your original USA ISO into that same folder, next to default.xex, and name it
   bt3.iso. Any name ending in .iso works, except bt3-x360.iso: that name is reserved for the
   converted ISO.
   (If you converted on a PC (section 3, option B), copy your bt3-x360.iso there instead and
   skip step 3.)
3. The game asks to convert your ISO. Choose Convert (section 3, option A).

After the conversion the game folder looks like this:

    default.xex
    default.dat
    default.swap
    bt3-x360.iso     the converted ISO (the game uses this one)
    bt3.iso          your original (you can delete it from the console, see below)
    saves\           created by the game the first time it saves

If you already have an earlier version (from 1.0.0 to 1.2.3, 1.3.0-alpha, 1.3.1-alpha or 1.3.2-alpha)

1. Copy default.xex, default.dat and default.swap from this package's bt3-x360 folder to your
   game folder on the console, replacing the old ones. The three go together: always replace
   all three.
2. Keep everything else. The converted bt3-x360.iso of the earlier versions still works (it has
   the same format), so it does not need to be converted again, and your saves folder is kept.
3. Start default.xex as before. If you only want BT3, that is all.

Adding Budokai Tenkaichi 4

1. Convert your BT4 ISO on a PC (section 3, option B). Three files come out:
   bt4-x360.000, bt4-x360.001 and bt4-x360.idx.
2. Copy the three to the game folder on the console, next to default.xex (and next to
   bt3-x360.iso, if it is there). No other file is needed.
3. Start default.xex. With both images in the folder the game opens BT4.

To play BT3 while the BT4 files are in the folder, create a text file named environment.txt in
the game folder with this single line:

    BT3_ISO=game:\bt3-x360.iso

Delete that file (or the line) to open BT4 again. The same file with BT3_ISO=game:\bt4-x360.idx
chooses BT4 explicitly. BT4 keeps its saves apart from the BT3 ones (section 4).


3. CONVERTING YOUR ISO (TWO WAYS)
---------------------------------

The game cannot use the original ISO directly. It needs a converted copy: the game's data
reordered for the Xbox 360 processor, and the button pictures changed to Xbox 360 buttons.
Your original ISO is only read, never changed. Pick one of the two ways below; both give a
converted copy that the game accepts. BT3 can be converted either way; BT4 only on a PC
(option B).

Option A: on the console

1. With your original ISO in the game folder (section 2), start the game.
2. The game asks:

     Convert ISO
     Convert this BT3 USA based ISO for Xbox 360? Free space must exceed the ISO size, and
     your original will be kept.

   Cancel is selected first. Press left to select Convert and press A. (B cancels.)
3. A progress screen lists each step: checking your original ISO, copying the game data,
   converting characters, stages, menus, battle data and sounds (each with a counter), and
   verifying the converted ISO. A bar and the elapsed time stay below. It takes about 10
   minutes on the internal hard drive, and up to 15. Do not turn off the console. The console
   reads the whole ISO, writes the converted one and then reads it back to make sure every
   byte was stored correctly.
4. At the end:

     ISO ready
     Conversion complete. The game will restart.

   Press A (OK). The game restarts by itself and from now on starts normally.

If something goes wrong:

* "Not enough space": free more space than the size of the ISO on the drive where the game
  is, and start again.
* "Conversion failed": the ISO has unsupported or damaged data, or the drive had a problem.
  Check your ISO (for the unmodified USA release, against the size and checksums in section
  1), copy it again and retry. If the message starts with "Unsupported file:", that file is
  what the converter cannot handle.
* "Converted files already exist or temporary files could not be created...": the names the
  converter reserves are already taken in the game folder (for example a bt3-x360.iso that is
  not the one the game made). Keep your original ISO, move the others away and retry.
* "This source ISO exceeds the console file size limit...": the ISO is over 4 GB. Convert it
  on a PC (option B).
* If the console turns off or you leave during the conversion, nothing is lost: the next start
  removes the unfinished file (bt3-x360.tmp) and asks again from the beginning.

After a successful conversion you can delete the original ISO from the console to get the
space back. Keep a copy on your PC: a future version may need a new conversion, and that one
also starts from the original.

Option B: on a PC, Windows or Linux (BT3, BT4 and modified ISOs of both)

Use the pc-converter folder of this package: pc-converter\windows on Windows,
pc-converter/linux on Linux. Neither installs anything. The Windows one carries its own
Python; the Linux one needs only Python 3.8 or newer, which most Linux systems already have.

1. On Windows, drag your ISO (BT3 USA, BT4 Beta 14 Rev2 English, or a modified ISO of one of
   them) onto converter.bat. You can
   also double click converter.bat and paste the path of the ISO when it asks.
   On Linux, open a terminal in pc-converter/linux and run:

       sh converter.sh /path/to/your.iso

2. It finds out which of the two games the ISO is, checks that it is the right one, shows the
   free space it needs and converts. It takes about 1 to 2 minutes. Your original ISO is not
   changed.
3. At the end it tells you in one line what to copy. The files are in a new folder next to the
   ISO (a second argument after the ISO chooses another folder):
     BT3: x360-bt3/bt3-x360.iso
     BT4: x360-bt4/bt4-x360.000, bt4-x360.001 and bt4-x360.idx
   A modified ISO can come out in more files. The converter then says, for example:
     Copy the 3 files in {folder} ({list of files}) into the game folder on the console (next
     to default.xex). Nothing else is needed.
4. Copy those files to the game folder on the console, next to default.xex. You do not need to
   copy the original.

If the ISO is not one the converter can use (another version of the game, incomplete, or
modified in a way it cannot handle) it refuses and says why, without leaving a half-written
file.

Why BT4 cannot be converted on the console: the converter on the console only knows the USA
BT3 ISO. BT4 is a mod with over 116,000 files in formats of its own, converted by rules that
exist only in the PC converter. Its converted image is 5.9 GB, and the console's hard drive
does not accept files over 4 GB, so the PC converter delivers it already split in parts
(.000 and .001) with an index (.idx).


4. SAVES
--------

The game saves as it did on the memory card, through its own menus. The files go to the saves
folder inside the game folder (saves\card1\BASLUS-21678DBZT3). BT4 keeps its saves apart, in
saves\bt4, so they never touch the BT3 ones. To back them up, copy the saves folder to your PC
while the game is not running.

Saves from the PlayStation 2 and PCSX2 can be imported, and saves from here can be exported
to them, as .psu files: see the next part. Saves from the PC port cannot be used here.


MOVING SAVES TO AND FROM THE PS2
--------------------------------

This works for the BT3 save only. Only the save of the USA game (SLUS-21678) works, and only as a .psu file, the format most
PS2 save tools use. Other formats (.max, .cbs, .xps, .sps) have to be converted to .psu first.

Importing a PS2 save

1. In the game folder, open the saves folder (create it if it is not there yet) and create a
   folder named import inside it: saves\import. Copy the .psu file into it. Files inside
   folders in import are ignored.
2. Start the game. When the ISO checks are done and before the game begins, a SAVE IMPORT
   screen lists the .psu files it found. Each one shows OK, or the reason it cannot be used
   (for example "not a BT3 USA save" or "PS2 save is damaged (checksum)").
3. Up and down choose the file. Left and right choose IMPORT or SKIP (SKIP is selected when
   the screen opens). A confirms. B is the same as SKIP. IMPORT only works on a file marked
   OK.
4. If you already have a save, it is copied to saves\backup first (saves\backup\001, then
   saves\backup\002 and so on). Then the imported save replaces it.
5. Nothing is deleted, only moved. The file you imported goes to saves\import\done, the
   others go to saves\import\skipped, and the ones that were refused go to
   saves\import\failed. A name that is already there gets _2, _3 and so on. After this the
   import folder has no loose .psu left, so the screen does not appear again until you copy
   a new file.

If a step fails, the screen says which one and shows the system code. Your current save is
not changed, or is put back; if it could not be put back, the screen says where its copy is.

Exporting your save

Create a folder named export inside the saves folder: saves\export. From then on, every time
the game saves successfully, it also writes saves\export\BASLUS-21678DBZT3.psu, replacing
the previous one. Without the folder nothing is written. If the export fails the game still
saves normally (the reason goes to the log, if the log is on). The file is dated
2007-11-13 12:00:00.

How to get the .psu from your PS2 side, and how to put it back

    Where your save is        Save to .psu                     Put a .psu back
    ------------------------  -------------------------------  ----------------------------
    PS2 with FreeMcBoot       wLaunchELF: copy the save        wLaunchELF: copy the .psu
                              folder, then "psuPaste" on       from the USB drive, then
                              the USB drive                    "psuPaste" on the memory card
    PCSX2                     mymc++ or mymcplus: export       mymc++ or mymcplus: import
                              the save from the card file      the .psu into the card file
    MemCard PRO 2 or SD2PSX   mymc++ or sd2psx-save-         the same tools, to import
                              converter                        the .psu into the card


5. IF THE GAME CRASHES
----------------------

If the game runs into an error, it shows:

    Unexpected error
    The game ran into an unexpected error and needs to close. A report was saved to crash.txt
    in the game folder. Press OK to return to the dashboard.

Press OK. Then, before starting the game again:

1. Copy crash.txt from the game folder to your PC (FTP or USB). It holds only technical data
   about the game at the moment of the error (the version, where in the code it stopped and
   the processor's state). No personal data.
2. Open an issue on the project's GitHub page with the "Crash report" form:

     https://github.com/Lucas-Tito/bt3xbx/issues/new/choose

   Attach crash.txt and fill in every field: the version ({{VERSION}}), which game (BT3 or
   BT4), what you were doing, the mode, the characters and the stage, whether you converted
   the ISO on the console or on the PC, and whether the ISO was modified (section 8). Without crash.txt a crash cannot be looked into, and the issue is closed.
3. One crash per issue. Search the open issues first: if yours is already there, add your
   crash.txt to it instead of opening a new one.

A problem that is not a crash (a wrong picture, wrong sound, a menu that does not work) goes in
the "Bug report" form. Please read the known issues below first.


6. KNOWN ISSUES
---------------

* Night stages, the desert at night above all, can look too dark. I'm not sure yet whether
  this comes from the game or from the TV setup. The console's "Reference Levels" video
  setting (System Settings, Console Settings, Display, Reference Levels) must match the range
  your TV expects; when they differ, dark tones get darker. Try the other options there and
  compare.
* On Namek, during the dragon (Shenlong) animation, parts of the sky and the water can turn
  black for a moment.
* Not every character, costume, transformation, stage, story battle and mode has been played
  on the console for this version. If one of them crashes, please report it (section 5).
* The online mode (Dragon Net Battle) and voice chat over a network are not available.
* On consoles running Bad Avatar, the system's message boxes can close by themselves before
  you can read them, and the game returns to the dashboard. Since 1.0.1 the ISO conversion
  question is drawn by the game and is not affected, but the boxes for a missing or
  unreadable ISO and the crash box still use the system's.
* A battle can take a moment longer to load while mipmaps are generated.
* The planet explosion animation runs slowly (about 3 seconds at around 15 frames per
  second), and split-screen battles can slow down.
* Tag Team with four views runs at around 28 frames per second, not 30. With 3 or 4 views, Tag
  Team draws half of the views in each frame, so each view is refreshed every other frame and
  looks less smooth. This only applies to Tag Team.
* Some BT4 stages are heavy and can run below 30 frames per second.
* Textures can sometimes disappear or turn transparent for a moment.
* BT4: the Ginyu body swap is not included. BT4 cannot be converted on the console (section 3).
* Modified ISOs (section 8) are experimental: expect problems in modes, characters, stages and
  menus nobody has tried, and a few character files that still stop the game.


7. TAG TEAM
-----------

Tag Team is a mode for up to 4 players on the same screen, with split screen, in BT3 and in
BT4. Connect the controllers before starting the game.

1. On the main menu, press Back. The TAG TEAM list opens (Back is the default of the "Mod Menu
   Button" option). Press it again to close the list.
2. Choose a mode, how many players, the teams and the stage, and start. The menus are in
   English and use the Xbox button names.

The options pages let you change the rules (revival, ring outs, transformations, cameras and
more). Your choices are saved in the saves folder when you leave an options page and stay the
same the next time you open the game. Duels start with no time limit; you can change it on the
team setup page. Online play is not part of this port.


8. MODIFIED ISOS (EXPERIMENTAL)
-------------------------------

This section is new in the alpha. Nothing in it applies if you use the unmodified games.

What is accepted: an ISO that is a modified version of the BT3 USA release (it must keep the
SLUS-21678 executable and the structure of the game's data), or of BT4 Beta 14 Rev2. Other
versions of the games (PAL, Japanese, other BT4 bases) are refused. An ISO whose data the PC
port itself cannot run does not run here either.

How: install and convert it as in sections 2 and 3. A modified BT3 ISO of less than 4 GB can
be converted on the console (option A) or on a PC (option B); a larger one, and every BT4, only
on a PC. A modified ISO can come out in more files than the unmodified one: copy all of them
(section 3, option B says how many).

What the game does: the files the converter recognises are converted, like in the unmodified
game. The others are stored as they are and converted when the game loads them. The game shows
this notice, and you have to accept it to go on:

    Unsupported ISO detected. This ISO contains modified files that are not part of a verified
    profile. They will be loaded through the experimental compatibility path.

Slightly damaged or inconsistent files are loaded the way the PC port loads them, as far as
that can be done safely. A few files cannot be, and the game stops when it loads one.

Files made by this version for a modified ISO need this version. Versions 1.2.0 to 1.2.3 do
not open them. Unmodified BT3 and BT4 files made by 1.2.0 to 1.2.3 keep working here.

Loose mod files in a folder named mods, inside the game folder, are not verified, and the ones
the converter does not know are not converted. The game warns you in red before it goes on.

Reporting: a problem that happens only with a modified ISO or with mod files is not a bug of
this port. Such an issue is closed with the label modded-setup and a short answer. If you can
reproduce the problem with an unmodified ISO converted by the official converter, open a new
issue with that crash.txt (section 5).
