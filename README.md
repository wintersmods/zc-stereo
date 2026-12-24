# ZC Stereo

Play your own music in Assetto Corsa and hear it from the car's speakers.

ZC Stereo controls whatever is playing on your PC and plays it through four speakers placed inside the car. The sound comes from the doors and the back of the cabin, moves around you when you turn your head, and goes muffled when you look from outside. I made it for VR, so the buttons and sliders are big enough to hit with a mouse in a headset.

## What it does

- Shows the song, artist and cover, with play / pause, next and previous
- Keys or wheel buttons for those three, set under **Settings**, which work with the window closed
- Four speakers you can move, with markers in the car so you can see where they are. Positions are saved per car
- An optional subwoofer in the boot with its own volume, for tuned cars. It's off until you switch it on, and people outside can hear it thumping
- Three sounds: **Old** (a tired factory radio), **Standard** and **Clear**
- Speaker volume in the main window
- Pauses the music when you quit the game. You can turn this off under **Settings**
- Starts by itself. It turns your music player down in Windows so you don't hear the song twice, and puts it back when you leave the game

## What you need

- Assetto Corsa on PC with [Custom Shaders Patch](https://acstuff.club/patch/)
- Windows 11, or a recent version of Windows 10
- A music player that shows up in the Windows media controls. I use Apple Music. Spotify, iTunes, TIDAL, Deezer, foobar2000 and a few others are set up to work too, but I haven't tested them all

Music playing in a web browser can be controlled, but doesn't play through the car.

## Install

Copy the `apps` folder into your `assettocorsa` folder, or drag the zip onto Content Manager. In game, open **ZC Stereo** from the app bar on the right.

## Setting up the speakers

Press **Speakers** in the main window. Pick a speaker and use the sliders to move it. The one on the other side moves with it. The subwoofer only plays the low notes, so you need headphones or speakers that go low to notice it. **Test each speaker** beeps from each one in turn.

## If something is wrong

- **No sound from the car:** press **Test each speaker**. If you hear the beeps, the game side works, and the line at the top of the Speakers window says what it is waiting for.
- **The player stays quiet after a crash:** start the game again with the music playing and quit normally, or turn the player up in the Windows volume mixer.
- The helper writes a log to `%TEMP%\ZCStereo.log`. Please include it if you report a problem.

## How it works

The app is written in Lua. Lua can't record sound from another program, so a small helper, `ZCStereo.exe`, does that. It captures only the music player and hands the sound to the game through shared memory. It doesn't use the internet, records nothing to disk apart from its log, and closes itself with the game. The full source is in `helper`.

## Building the helper

On Linux with `g++-mingw-w64-x86-64-posix` installed:

    sh helper/build.sh

The tests in `tests` say at the top how to run them. The Python ones need `lupa` and `pillow`.
