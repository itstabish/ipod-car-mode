# iPod Car Mode — user guide

This describes the first public test release. Its firmware code is the code that was tested in a car on 2026-12-20.

This is a **test release**. It has worked in exactly one car. Expect rough edges, and please report what your car does.

**In a hurry?** Jump straight to the [Installation guide](#installation-guide). Download: [Releases](https://github.com/itstabish/ipod-car-mode/releases).

## What it is

iPod Car Mode is a build of the Rockpod firmware with a "Car mode". Car mode makes an iPod Classic behave, over the USB cable, like an Apple device a modern car knows how to play music from. With it, the car can:

- play the iPod's audio digitally over USB,
- show track, artist, album, elapsed time and artwork,
- control playback from the car's screen and steering wheel (play, pause, next, previous).

## What it is not

- **Not CarPlay.** The car shows its own iPod/media screen, not the iPod's screen or apps.
- **Not Bluetooth.** It needs the 30-pin USB cable.
- **Not for other iPods.** See the next section.

## Which iPod

- **Supported:** iPod Classic 6th and 7th generation (the models Rockbox calls `ipod6g`: the 80, 120 and 160 GB "Classic").
- **Not supported:** iPod Video (5th gen), Nano, Mini, Touch, Shuffle. The code is specific to the Classic's hardware.

## Which cars

- **Tested and working:** one 2024 Audi A4 (MIB3 infotainment).
- **Likely:** other recent Audi, VW, Škoda, Seat/Cupra and Porsche models with the same infotainment generation. Not confirmed.
- **Unknown:** every other make. Cars differ in what they ask an iPod for, and this has only been tuned against one.
- **Unlikely to need it:** older cars that still support classic iPods directly.

**How to tell if your car is a candidate:** it plays music from an iPhone over a USB cable (as "iPod" or "Apple device", separate from CarPlay), and it rejects or ignores a classic iPod.

## Installation guide

Three parts: check what the iPod needs, back up, install. Then switch Car mode on under [Settings](#settings).

### 1. What must already be on the iPod

- The Rockbox bootloader, installed the normal way for Rockbox or Rockpod. This guide does not install or change the bootloader, and you should not need to touch it.
- A working Rockpod (or Rockbox) install, so there is a `.rockbox` folder on the iPod.
- Your music, in any format Rockbox plays.

### 2. Back up first

1. Connect the iPod to your computer so it appears as a disk.
2. Copy the whole `.rockbox` folder from the iPod to your computer. It is hidden on macOS and Linux; show hidden files to see it.
3. Keep that copy. It is your way back.

### 3. Install

1. Download `rockbox.zip` for Car mode.
2. With the iPod connected as a disk, unzip it onto the top level of the iPod so that it replaces the contents of the `.rockbox` folder.
3. Eject the iPod properly, then unplug it.
4. The iPod notices the new firmware and asks whether to restart. Choose **Yes**. If it does not ask, restart it by hand: hold Menu + Select for about six seconds until the screen goes dark and it starts up again. Your music and playlists are untouched.

Nothing in these steps touches the bootloader.

## Settings

On the iPod: **Settings → General Settings → System**.

- **USB Connection**
  - **Drive** (default): the iPod appears as a disk. Use this with a computer, to copy music or update. In a car, this makes the iPod look like a plain USB stick (see "Drive mode and its USB identity").
  - **Car**: the iPod talks to a car as an Apple device. It does not appear as a disk to the car in this mode.
- **Car USB Identity** (only matters when USB Connection is Car)
  - **iPod** (default): use this first.
  - **iPhone**: try this only if the car refuses the iPod identity. Untested in a car.
  - **Car Only**: for testing the audio stream against a computer. Not for cars; the tested car rejects it.

The setting takes effect the next time you plug in. **To get back to a computer, set USB Connection to Drive before plugging in.**

## Test in a car

1. Set USB Connection to **Car**, Car USB Identity to **iPod**.
2. **Start a song on the iPod.**
3. Plug the iPod into the car's USB data port (not a charge-only port) with a good 30-pin cable.
4. On the car, choose the iPod / Apple device source.
5. Check: sound, track info, artwork, time counting up, next/previous from the car, volume from the car.

If you plugged in before starting a song, you do not need to unplug: start a song on the iPod and the car picks it up within a second.

## Drive mode and its USB identity

Read this if you already use Rockpod.

- Standard Rockpod announces itself over USB with Apple's iPod identity. A modern car then sees "an iPod" it cannot talk to and refuses it.
- In this build, **Drive mode announces a generic identity instead** (USB ID 1D6B:0104, the Linux Foundation's "composite gadget" ID, which many hobby devices use). A car then treats the iPod as a plain USB stick and can usually play its files with the car's own browser. That is the fallback if Car mode does not work in your car.
- On a computer, Drive mode still appears as a disk, as before. On the tested Mac it occasionally needed a second plug-in before the disk appeared.
- A few Windows PCs have a special driver installed for that generic ID (people who develop Linux USB gadgets). On such a PC the iPod may be misread in Drive mode. This has not been seen in testing; it is a known possibility.
- **What changes for existing Rockpod users:** anything that relied on the iPod announcing Apple's identity in its normal mode (an older dock or car that worked with standard Rockpod's accessory support) now needs USB Connection = Car. Rockpod's "USB DAC" setting was not tested with this build in either mode; treat it as unverified.

## Known limits

- **One car tested.** Yours may behave differently.
- **Short dropouts.** In the tested car the sound cut out for about a tenth of a second roughly once every two minutes. They are hard to hear. A fix exists and is waiting for a car test.
- **The car's play button does nothing when no track is loaded** (for example after the iPod has restarted). Start a song on the iPod, before or after plugging in. Pause and play from the car work normally once something is playing.
- **Plugging in with a track loaded but paused** has not been tried.
- **The iPod's own volume control has no effect in Car mode.** The car sets the volume. This is normal for digital USB audio.
- **Battery.** While connected in Car mode the iPod runs its processor at full speed to keep the USB audio stable. It uses more power than normal playback. It charges from the car at the same time; on a weak USB port it may gain charge slowly.
- **Files that are not 44.1 kHz (48 kHz, 96 kHz and so on).** Car mode always sends the car 44.1 kHz audio. Rockbox's Frequency setting defaults to Automatic, which switches the iPod to 48 kHz for 48 kHz files; in Car mode such a file would then most likely play slightly slow and low in pitch. This was not tested (all test tracks were 44.1 kHz). **To be safe, set Settings → Playback Settings → Frequency to 44.1 kHz**; Rockbox then converts every file to 44.1 kHz.
- **Not yet tested:** very long drives, the car sleeping and waking with the iPod attached, phone calls interrupting playback, browsing the iPod's library from the car's screen.
- The car asks for two things Car mode does not answer yet (power updates stop, app launch). No effect was seen.

## The log

Car mode keeps a diagnostic log on the iPod. **In this release it is always on** while USB Connection is Car.

- **Where:** `.rockbox/carmode.log`, and the previous one as `.rockbox/carmode.old.log`. Each is at most 1 MB; older entries are dropped.
- **How to get it:** set USB Connection to Drive, plug into a computer, copy the two files.
- **What it records:**
  - the firmware version and the mode used,
  - every USB request the car made and how the iPod answered,
  - the whole conversation between car and iPod, as readable lines and as raw data,
  - for each audio stream: how long it ran, how many packets were sent, and timing figures.
- **Personal details in it:**
  - **what you played**: title and artist of each track appear as readable `now playing:` lines, and titles, artists and albums are inside the raw data,
  - **your car**: the infotainment unit's name, model code, software version and a serial-style identifier (lines starting `name:`, `model:`, `firmware:`, `serial:`),
  - times are in seconds since the iPod started; there are no dates, clock times or locations.
- **Read the log before you post it anywhere.** It is a plain text file. Blank the `serial:` line. If you would rather not reveal what you listened to, share the log privately instead; the raw data cannot easily be cleaned by hand.
- **Disk use:** while connected in Car mode the log is written to the iPod's disk every few seconds.

When reporting a problem, say: car make, model and year; iPod model; which identity you used; what the car's screen showed; and attach the log.

## If your car does not work with Car mode

- Try Car USB Identity = iPhone.
- Set USB Connection back to **Drive** and plug in. Most cars will then list the iPod's folders like a USB stick.
- Send the log from the Car mode attempt. That is how support for another car gets added.

## Going back

- **Stop using Car mode:** set USB Connection to Drive. Nothing else changes.
- **Remove this firmware:** connect as a disk, replace the `.rockbox` folder on the iPod with the copy you backed up, eject.
- **Back to Apple's firmware:** the bootloader's normal boot choice works as before. Car mode does not change it.

## Safety and responsibility

- This is unofficial firmware, provided without warranty. You install it at your own risk.
- Do not operate the iPod while driving. Use the car's controls.

## Credits and licence

- **Rockbox** (rockbox.org) and **Rockpod**, the fork this is built on. Licensed under the GNU GPL, version 2 or later. The source code for this build is published alongside the download.
- **RevisionOS** showed that a classic iPod can speak the newer Apple accessory protocol to a modern car, and was used as a protocol reference. Car mode's protocol code was written from scratch for Rockbox; no code was copied from RevisionOS.
- **ipod-gadget** by Andrew Onyshchuk, which Rockpod's existing USB accessory interface is based on and credits.
- Not affiliated with, authorised by or endorsed by Apple, Audi, Volkswagen Group, the Linux Foundation, Rockbox or Rockpod. iPod, iPhone and CarPlay are trademarks of Apple Inc. Audi and MMI are trademarks of AUDI AG.
