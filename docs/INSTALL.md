# Install Nostalgia-OM on OM-3

## v0.9.0 · OM SYSTEM OM-3 firmware 1.1

Back up the card and your recipes first. Run Spectra directly on Windows x64 or unzip the universal macOS app. Choose OM-3, open 固件安装 and select the stock 1.1 file or use automatic download. The matching patch and card files are embedded. On macOS, select the mounted SD card root manually. Keep `restore/` on your computer. If exporting to a folder, copy `DCOLYMP/` and merge `OM3MOD/` onto the card. Keep your personal film files. Replace all six system files together.

- `GUIDES.BIN`, `LABELS.BIN` and `TONES.BIN`
- `A53BENCH.DAT`, `S2SHIFT.DAT` and `AIRDROP.DAT`

Follow the OM-3 update steps in the [README](../README.md). Keep the modules on the card after updating. Select AirDrop or original Wi-Fi under the Wi-Fi button setting. For support, return to shooting before powering off, then check `OM3MOD/ADDIAG.TXT`.

## Historical Caduceus instructions

The following file lists only apply to older releases.


> [!WARNING]
> This is an unofficial, experimental change to the camera's firmware. You use it at your own risk (see
> [Safety](../README.md#safety)). Read this page once all the way through before you start.

Installing takes about 15 minutes. You make the update file on your computer, copy it to the SD card, and the camera
installs it from the card. You can go back to the camera's own firmware at any time.

## Before you start

You need:

- **An OM SYSTEM OM-3 on firmware 1.1.** To check, open the camera's menu: *Setup › Firmware*. If it shows another
  version, update the camera to 1.1 with OM Workspace first. Other cameras don't work.
- **A fully charged battery.** The camera must not switch off while it installs.
- **An SD card.** Your photos on it are not touched, but back them up anyway.
- **A computer** (Mac, Windows or Linux) with an internet connection.

<!-- picture: the camera's Setup › Firmware screen showing 1.1 -->

## Step 1. Download Caduceus

1. Open the [project page on GitHub](https://github.com/androidfanman/caduceus-om3).
2. Click the green **Code** button, then **Download ZIP**.
3. Unzip the file anywhere, for example on your Desktop. You get a folder called `caduceus-om3-main`.

<!-- picture: GitHub's Code button with Download ZIP -->

## Step 2. Make the update file

OM's licence doesn't allow anyone to share their firmware. So the update file is made on your own computer, from OM's
official OM-3 firmware 1.1. A small program (the "launcher") does this for you: it downloads OM's file from OM's own
server, checks it, adds the Caduceus changes and checks the result.

**On a Mac**

1. In the unzipped folder, right-click **`Make SD card files (Mac).command`** and choose **Open**. (The first time,
   macOS warns that it's from an unidentified developer. Right-clicking and choosing Open lets it run. If macOS still
   blocks it, open *System Settings › Privacy & Security*, scroll down and click **Open Anyway**.)
2. If macOS offers to install the *Command Line Tools*, accept, wait until they're installed, then do step 1 again.
   They include Python, which the launcher needs.
3. A Terminal window opens and asks which version to make. Press **Return** for the newest.
4. Wait until it says **Done**, then press any key to close the window.

**On Windows**

1. Install Python from [python.org](https://www.python.org/downloads/). In the installer, tick **Add python.exe to
   PATH** before you click Install.
2. In the unzipped folder, double-click **`Make SD card files (Windows).bat`**. If Windows SmartScreen warns, click
   **More info**, then **Run anyway**.
3. It asks which version to make. Press **Enter** for the newest.
4. Wait until it says **Done**, then close the window.

**On Linux:** in the unzipped folder, run `python3 firmware/patch.py`.

The launcher makes a new folder, **`SD card files`**, next to it:

```
SD card files/
  DCOLYMP/      the update for the camera        → copy to the card
  restore/      the camera's original firmware   → keep (to undo Caduceus)
  VERSION.txt   which version you made
```

(Versions before v0.29 also make an `OM3MOD` folder with `GUIDES.BIN`, `LABELS.BIN` and `TONES.BIN` to copy; from
v0.29 they are built into the firmware.)

If it says **Stopped** instead of Done, nothing was written: see [If something goes wrong](#if-something-goes-wrong).

<!-- picture: the launcher window showing Done -->

## Step 3. Copy the files to the SD card

1. Put the camera's SD card in your computer.
2. Copy the **`DCOLYMP`** folder from `SD card files` to the **top of the card**, next to the `DCIM` folder (not
   inside it).
3. **Get the films.** The 20 film sims come as two files in the
   [latest release](https://github.com/androidfanman/caduceus-om3/releases/latest) (under *Assets*): **`LOOKS.BIN`** (the
   films) and **`CURVES.BIN`** (their Color Mix and RGB curves, from v0.30). Download both. Make a folder **`OM3MOD`** at
   the top of the card (it may be there already) and put both files in it. The camera copies them into its own memory at
   the first half-press; after that the card needs nothing of ours. (You can also make your own films in the
   [Spectra](https://github.com/SengokuCola/Nostalgia-OM/releases); `CURVES.BIN` is for the 20 standard films.)
4. Eject the card properly before you take it out.

The card should now look like this:

```
DCIM/
DCOLYMP/E1479999.BIN
OM3MOD/LOOKS.BIN
OM3MOD/CURVES.BIN
```

<!-- picture: the SD card's folders in Finder / Explorer -->

## Step 4. Update the camera

1. Put the card in the camera. Check the battery is **fully charged**. Switch the camera **off**.
2. **Hold the OK button** and switch the camera **on**. Keep holding OK until the update starts.
3. The light stays **on (steady)** while the update is written. This takes about **two minutes**.
   **Don't switch off, open the battery door or take the card out.**
4. When the light starts **blinking**, it's finished. Switch the camera off.

If the light blinks straight away, without a steady phase, the camera didn't accept the file and nothing changed. The
copy on the card is most likely incomplete or damaged (making the files again won't help: if the launcher said
**Done**, the file it made is already checked). Copy the `DCOLYMP` folder to the card again (step 3), eject the card
properly, check the battery is fully charged and try once more. If you know how, you can compare the SHA-256 of
`DCOLYMP/E1479999.BIN` on the card with the one in the release's `SHA256SUMS`.

<!-- picture: the camera's light during and after the update -->

## Step 5. Tidy the card and start shooting

1. Put the card back in your computer and delete **`DCOLYMP/E1479999.BIN`**, so the camera isn't updated again by
   accident.
2. Put the card in the camera, switch it on and **half-press the shutter once**: that loads your films (the first
   time, from the card into the camera's own memory). From then on your films and the changes you make on the camera
   live in the camera: any card works, even a blank one (from v0.29.1 also no card at all).
3. Turn the mode dial to the COLOR position and open **Picture Mode**. After COLOR 1–4 you'll find **FILM 1–20**.

Next: [how to use it](USING.md).

## Updating from an earlier version

Do steps 1–5 again with the new version. On the card:

- **To v0.30 (from v0.29 or later):** copy `DCOLYMP`, and for the 20 films regraded with Color Mix and RGB curves put
  `CURVES.BIN` in `OM3MOD`. The camera takes it at the next half-press and keeps it (you can delete it afterwards);
  curves or a mix you changed yourself on a film stay. Your films, changes and custom modes stay in the camera.
- **From v0.29 to v0.29.1:** copy only `DCOLYMP`. Your films stay in the camera.
- **From v0.28 or older to v0.29 or v0.29.1:** copy only `DCOLYMP`. **Keep** `LOOKS.BIN`, `EDITS.BIN` and `BUNDLES.BIN` in
  `OM3MOD` for the first start: at the first half-press the camera copies your films and your changes into its own
  memory (once). `GUIDES.BIN`, `LABELS.BIN` and `TONES.BIN` aren't needed any more (the camera ignores them).
- **New film sims (v0.29):** copy the new `LOOKS.BIN` into `OM3MOD`. The camera takes a set of films once, if it never
  had it, and keeps your selection, your Extras and your changes to the films that didn't change. The new films reach
  every mode, custom modes included. A `LOOKS.BIN` the camera already had is ignored.
- **Between versions before v0.29:** replace `GUIDES.BIN`, `LABELS.BIN` and `TONES.BIN` with the new ones (always
  with their firmware) and keep `LOOKS.BIN`, `EDITS.BIN` and `BUNDLES.BIN`.

## Going back to an older version

Run the launcher again and type the version you want instead of pressing Return (all versions are listed in
[releases](../releases/README.md)). Copy `DCOLYMP` and the version's own `GUIDES.BIN`, `LABELS.BIN` and `TONES.BIN`
to the card, and update the camera as in step 4. Versions before v0.29 read your films from the card again: the card's
`LOOKS.BIN`, `EDITS.BIN` and `BUNDLES.BIN` as they were when you installed v0.29 (v0.29 keeps its changes in the
camera's memory, which older versions don't read).

On every version except v0.26.2 and v0.27, half-press the shutter once after switching on: that's when your films
load. (v0.26.2 and v0.27 loaded them by themselves at switch-on, which could rarely freeze the camera; v0.27.1 went
back to the half-press.)

## Going back to the camera's own firmware

1. Copy `restore/E1479999.BIN` from your computer's `SD card files` folder into the card's `DCOLYMP` folder.
2. Update the camera exactly as in [step 4](#step-4-update-the-camera).
3. If you like, delete the `OM3MOD` folder: the camera's own firmware ignores it.

The camera is then exactly as it came from OM, on firmware 1.1.

## If something goes wrong

**The camera freezes or switches off.** Take the battery out for a few seconds. Then (before v0.29) check that the
firmware and `OM3MOD/GUIDES.BIN` come from the same version (`VERSION.txt` in `SD card files` says which one you made). If it keeps
happening, turn Film Grain off on that film and [tell us](https://github.com/androidfanman/caduceus-om3/issues), with
your `OM3MOD` files if you can.

**Holding OK doesn't start the update.** Check that the file is at `DCOLYMP/E1479999.BIN` at the top of the card (not
inside another folder), that the battery is full, and that you hold OK *before* switching on.

**There are no films in Picture Mode.** Half-press the shutter once after switching on (that loads them). The first
time with v0.29, or after a Reset in the camera's menu, the camera needs `OM3MOD/LOOKS.BIN` on the card (step 3): check it is there and exactly 1,632
bytes; if not, download it again, or save it again from Spectra. Check the update really went on: v0.27 adds
rows called CRT, ART, COLOR and MONO to the camera's Button Function menu. If they aren't there, do step 4 again.

**Settings change on the camera but the photo doesn't.** Before v0.29: the card's `GUIDES.BIN` isn't the one made
with this firmware; copy it again from `SD card files/OM3MOD`. (From v0.29 it's built into the firmware.)

**My changes don't stay.** From v0.29 the camera keeps them in its own memory: it saves when you go back to shooting
from a menu or Picture Mode and when you switch off, so pulling the battery right after a change can lose that change.
Before v0.29 they were saved on the card at the next half-press (a locked or full card can't be written).

**New films from Spectra don't appear (v0.29).** The camera takes a `LOOKS.BIN` only if it never had that set
of films. Change anything in Spectra, export again, and half-press once with the card in.

**The launcher says "Stopped: this is not the official …".** The firmware file it found is damaged, renamed or for
another camera. Delete it and run the launcher again, so it downloads a fresh copy.

**The launcher says "Stopped: download failed" or "OM server offered …".** OM's server couldn't be reached, or it now
offers another firmware version. Get the official OM-3 1.1 file (`OLY_E_147_1100_0000_0000.BIN`) another way, put it
in Downloads or next to the launcher, and run the launcher again.

**On a Mac, nothing happens when I open the launcher.** Open Terminal, type `cd ` (with a space), drag the unzipped
folder onto the Terminal window, press Return, then type `python3 firmware/patch.py` and press Return.

**Sending us a debug log.** Download [`DEBUG.TXT`](https://github.com/androidfanman/caduceus-om3/releases/latest/download/DEBUG.TXT) and put it in the card's `OM3MOD` folder. Switch on,
use the camera until the problem happens (half-press a few times), then attach the `OM3MOD/CADLOG.TXT` it writes to
your report. Delete `DEBUG.TXT` afterwards. No `CADLOG.TXT` at all means the camera isn't running v0.27 or later.
[More about the log](https://github.com/androidfanman/caduceus-om3/tree/main/debug-log).

**Something else.** Copy the card's `OM3MOD` folder to your computer (your films are in it), delete it from the card
and switch on again. If that doesn't help, [go back to the camera's own firmware](#going-back-to-the-cameras-own-firmware).

## More questions

See the [questions and answers](FAQ.md).
