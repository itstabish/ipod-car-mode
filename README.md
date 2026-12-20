# iPod Car Mode

**Play an iPod Classic through a modern car's USB port, with sound, track info, artwork and steering-wheel controls.**

Many recent cars play music from an iPhone over USB but refuse a classic iPod. iPod Car Mode is firmware for the iPod Classic that makes the car accept it. It is a build of [Rockpod](https://github.com/nuxcodes/rockpod), a [Rockbox](https://www.rockbox.org) fork, with a "Car mode" added.

> **Test release.** Proven in one car so far: a 2024 Audi A4. Other cars are untested. If you try it, please [open an issue](https://github.com/itstabish/ipod-car-mode/issues) and say what happened, working or not.

## Quick start

You need an iPod Classic (6th or 7th generation) that already runs Rockbox or Rockpod.

1. **Download** `rockbox.zip` from the [Releases page](https://github.com/itstabish/ipod-car-mode/releases).
2. **Back up:** connect the iPod to a computer and copy its `.rockbox` folder somewhere safe.
3. **Install:** unzip `rockbox.zip` onto the iPod, replacing the `.rockbox` folder. Eject, unplug, and say Yes when the iPod asks to restart.
4. **Switch on:** Settings → General Settings → System → USB Connection → **Car**.
5. **Drive:** start a song on the iPod, plug it into the car's USB port, and pick the iPod source on the car.

To connect to a computer again, set USB Connection back to **Drive** first.

**[Installation guide →](carmode/README.md#installation-guide)** · **[Full guide: supported cars, settings, known limits, going back →](carmode/README.md)**

## Not running Rockbox yet?

Your iPod needs the Rockbox bootloader first. Follow Rockpod's installation instructions in [README-rockpod.md](README-rockpod.md), then come back to the Quick start. iPod Car Mode never touches the bootloader.

## Good to know

- Only the iPod Classic 6th and 7th generation are supported.
- The car sets the volume; the iPod's volume control does nothing in Car mode.
- Car mode keeps a diagnostic log on the iPod that records what you played and details of your car. Read it before sharing it. See the guide.
- Unofficial firmware, no warranty. Do not operate the iPod while driving.

## What is in this repository

- The complete Rockpod source code with the Car mode changes on top (the five most recent commits).
- [carmode/README.md](carmode/README.md): the full user guide.
- [carmode/run-iap2-tests.sh](carmode/run-iap2-tests.sh): a test that plays a pretend car against the Car mode code, on any computer.
- [carmode/build.sh](carmode/build.sh): builds the firmware yourself, in Docker.
- [README-rockpod.md](README-rockpod.md): Rockpod's own README, unchanged, covering everything else the firmware does.

## Credits and licence

Built on [Rockbox](https://www.rockbox.org) and [Rockpod](https://github.com/nuxcodes/rockpod). Licensed under the GNU GPL, version 2 or later, like both of them; see [docs/COPYING](docs/COPYING). This repository starts from an unmodified import of Rockpod's source; the people who wrote it are listed in [docs/CREDITS](docs/CREDITS), and its full history is in the [Rockpod](https://github.com/nuxcodes/rockpod) and Rockbox repositories. The RevisionOS project showed that a classic iPod can speak the newer Apple accessory protocol and was used as a protocol reference; no code was copied from it. Rockpod's USB accessory interface is based on ipod-gadget by Andrew Onyshchuk.

Not affiliated with or endorsed by Apple, Audi, Volkswagen Group, the Linux Foundation, Rockbox or Rockpod. iPod and iPhone are trademarks of Apple Inc.
