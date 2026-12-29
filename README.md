# ATV's Freestyle

![Cover art: a rider on a red ATV throwing up dirt, with a large helmet and the PURE logo behind](docs/img/gallery/25-cover.jpg)

**Native ARM64 Android port of the game PURE (PC, 2008), made through static
recompilation.** The ATV racing game runs directly on your phone's processor, with
no emulator, and adds touch controls, its own menu, a photo mode, multiplayer over
Wi-Fi, a No Limits mode, and a full Brazilian Portuguese translation.

This project **does not contain or distribute any game files**. The app uses your
own copy, and all the work on it is done on your device.

![Rider jumping over the ice next to a yellow helicopter, captured in photo mode in version 1.2](docs/img/gallery/23-ice-helicopter.jpg)

> **Current version: 1.3.** Download the APK from the
> [Releases](../../releases/latest) page. You need your own copy of PURE for PC, and
> the steps are in [How to install](#how-to-install).
>
> **New in 1.3:**
>
> - **[Local Multiplayer](#local-multiplayer).** The original LAN mode of the game, for
>   phones on the same Wi-Fi network.
> - **[No Limits](#no-limits-freedom-off-the-track).** Freeride with your own rules: how
>   long it lasts, unlimited boost, and a rider who walks back to the ATV after a crash.
> - **[Speedometer](#speedometer)** with speed, gear, and engine RPM.
> - **Pinch to zoom** in [photo mode](#photo-mode).

## Contents

- [What the app does](#what-the-app-does)
- [Where it was tested](#where-it-was-tested)
- [Requirements](#requirements)
- [How to install](#how-to-install)
- [Languages](#languages)
- [Photo mode](#photo-mode)
- [Local Multiplayer](#local-multiplayer)
- [No Limits: freedom off the track](#no-limits-freedom-off-the-track)
- [Speedometer](#speedometer)
- [Controls](#controls)
- [Performance overlay and temperature emoji](#performance-overlay-and-temperature-emoji)
- [Graphics and SGSR 1](#graphics-and-sgsr-1)
- [Yellow filter, bloom, and motion blur](#yellow-filter-bloom-and-motion-blur)
- [Video drivers and Turnip](#video-drivers-and-turnip)
- [Side menu](#side-menu)
- [Guided setup](#guided-setup)
- [Do not delete the game folder](#important-do-not-delete-the-game-folder)
- [Which version of the game you need](#which-version-of-the-game-you-need)
- [Saves](#saves-in-a-folder-you-choose-and-never-erased)
- [What is still missing](#what-is-still-missing)
- [Reporting a problem](#reporting-a-problem)
- [Technical details](#what-it-is-and-what-it-is-not)
- [Credits](#third-party-code-credits)

## What the app does

| Area | What you get |
|---|---|
| **Game** | Campaign, single event, tutorials, and the original Freeride under Trials |
| **Local Multiplayer** | The original LAN mode, with rooms for up to 16 riders on the same Wi-Fi network |
| **No Limits** | Ride off the track and explore the map without being taken back, with your own rules |
| **Speedometer** | Speed, current gear, and engine RPM during the race |
| **Photo mode** | Freezes the race, clears the screen, and lets you turn the camera around the rider and zoom in |
| **Languages** | App in English or Brazilian Portuguese, with the game in its original English or fully translated |
| **Touch controls** | Made for this game, with adjustable position, size, and vibration |
| **Button style** | Xbox, PlayStation, PC, or automatic |
| **Performance overlay** | GPU, CPU, RAM, power draw, temperatures, FPS, 1% low, frame time, and resolution |
| **Temperature emoji** | Shows at a glance how hot your phone is |
| **Graphics** | FPS limit, SGSR 1, shadow boost, and an image that matches your screen shape |
| **Image options** | Remove the yellow filter, the bloom, and the motion blur, or just soften them |
| **Graphics cards** | Adreno and, since version 1.2, Mali |
| **Video drivers** | System driver or an imported one, such as Turnip |
| **Stored effects** | Visual effects that were already built are reused, with fewer stutters |
| **Saves** | In a folder of yours, outside the app, with nothing erased |
| **Extras** | Unlock all tracks, events and garage slots, check for updates, and report problems |

## Where it was tested

### Adreno

Most of the testing was done on this device:

| | |
|---|---|
| Phone | Poco F6 |
| Processor | Snapdragon 8s Gen 3 |
| Graphics card | Adreno 735 |
| Screen | 2712 x 1220 |
| Video driver | **The original Qualcomm driver that comes with the system** |

Averages taken from the logs of a few races on the Poco F6, with the game rendering
at 1600 x 720:

| Situation | Average FPS |
|---|---|
| Freeride (track GL_R1) | about 86 |
| Race (track TL_R1) | about 72 |
| Sprint (track TL_R2) with the battery at 43 °C | about 37 |

Heat makes a difference: after some time playing, the phone itself slows down to
cool off. A lower FPS limit helps keep the temperature under control.

### Mali

Up to version 1.1, the game closed right after opening on Mali graphics cards. Version
1.2 fixes that, and the fix **was tested on only one Mali device**, by a player who
reported the problem and sent the logs:

| | |
|---|---|
| Phone | Nothing A001 |
| Processor | MediaTek MT6878 |
| Graphics card | **Mali-G615 MC2** |
| System | Android 16 |
| Result | Steady 40 FPS with the FPS limit at 40, with the battery at up to 36 °C |

Other Mali models should work too, but they have not been tested. **If you have a
problem on a Mali graphics card, please
[open an issue](#reporting-a-problem) and attach the logs.**

Other devices and custom drivers may work, but they have not been tested yet.

## Requirements

- Android 10 or newer, on a 64-bit phone (ARM64, ARMv8.2).
- A graphics card with Vulkan 1.3, required by DXVK 2.6.
- Your own copy of PURE for PC, already installed, in the
  [right version](#which-version-of-the-game-you-need).
- File access permission, so the app can read the game and write the save to the
  folder you choose.

## How to install

1. Copy the folder of PURE, already installed on your PC, to your phone. It is the
   one that contains `Pure.exe` and the `Data` folder.
2. Download the `.apk` file from the [Releases](../../releases/latest) page, under
   **Assets**.
3. Open the file and allow the installation if Android asks.
4. Choose your language and follow the [guided setup](#guided-setup).

New versions install over the old one and nothing is lost. The app looks for a new
version when it opens, and you can also use **Extras > Check for updates**.

If you used a test version (0.61 or earlier), uninstall it first, because the
signature has changed. The save in the folder you chose is not erased.

## Languages

![First setup screen, with the choice between English and Brazilian Portuguese](docs/img/gallery/00-setup-language.jpg)

A new installation starts by asking for your language. If your phone is in
Portuguese, Brazilian Portuguese comes selected; with any other language, English
does. Anyone updating from 1.0 stays in Portuguese and does not see this screen.

| Language | App | Game |
|---|---|---|
| **English** | Setup, side menu, and messages in English | Original text and voices, with subtitles always on in narrated videos |
| **Português (Brasil)** | Everything in Brazilian Portuguese | Translated text and dubbed narrator, with optional video subtitles |

You can switch at any time in the side menu, under **Localization**. The change
applies right away, but a game screen that was already open may need to be opened
again.

### Brazilian Portuguese

With the app in Portuguese, the **Localização** section has three separate
options:

- **Tradução (translation):** game menus, tips, and messages in Brazilian
  Portuguese. Button prompts also follow the chosen button style.
- **Legendas em vídeos (video subtitles):** Portuguese text in narrated videos.
  Off by default.
- **Dublagem (dubbing):** the narrator speaks Portuguese, in the videos and during
  the game. The voice was generated by artificial intelligence, and **the original
  voice was not cloned**. The riders stay in English.

The end of a race with the translation on:

![End of a race with the game translated into Brazilian Portuguese](docs/img/gallery/11-game-in-portuguese.jpg)

## Photo mode

![Rider upside down above the ATV in the air, captured in photo mode](docs/img/gallery/17-photo-mode-1.jpg)

![Rider on the ice, facing the mountains, with a helicopter in the sky, captured in photo mode](docs/img/gallery/24-mountain-sky.jpg)

![A trick in the air with the sea in the background, captured in photo mode](docs/img/gallery/18-photo-mode-2.jpg)

Photo mode stops the race at any moment you want, even in the middle of a trick.

- **The race freezes** and the game's own display disappears, for a clean image.
- **Drag your finger across the screen** to turn the camera around the rider. The
  camera does not go into the ground.
- **Pinch with two fingers** to zoom in and out.
- Take a screenshot the way you normally do on your phone.
- **To leave,** use Android's back gesture or button, or press B (Circle) on the
  controller. The race continues from where it stopped.

There are two buttons with a camera icon: one in the **bottom left corner of the
screen**, during the race, and one in the **side menu**, next to the title. With a
controller, open the menu with Select and press A.

## Local Multiplayer

The LAN mode of the original game works again, in the **main menu**. Everyone needs
the app and has to be on the **same Wi-Fi network**. No internet is needed.

- One player creates a room and the others find it in the list. The game accepts up to
  16 riders.
- A message on the screen says who left the room or the race. During a race, the
  computer takes over that rider's ATV, and their results stay as they were.
- If the host leaves, another player becomes the host.
- Names above the riders can be turned on or off when you create the room.

It was tested with **two phones**, a Poco F6 and a Xiaomi Mi 9 Lite. Larger rooms have
not been tested yet.

## No Limits: freedom off the track

**No Limits** is in the main menu, works without internet, and lets you **leave the
track and explore every corner of the map without being taken back.** Before you start,
you choose:

| Option | What it does |
|---|---|
| **Duration** | No Limits (no clock), or from 3 to 15 minutes |
| **Thrill Bar** | Full gives you unlimited boost, with the special trick always ready. Normal works as in the original |
| **Automatic Reset** | With No, the rider gets up after a crash, walks back to the ATV, and gets on. Accelerate to skip it and return to the track |

The final results appear even if you leave before the end.

The game's original Freeride, which could only be opened in an online lobby, is now
under **Trials**. There, and in Race, Sprint, and Freestyle events, leaving the track
still takes the rider back, as in the original.

The three images below were taken off the track, in version 1.2, when this mode was
still called Freeride.

The beach, next to a stranded ship:

![Off the track: ATV on the beach, next to a stranded ship](docs/img/gallery/19-freeride-beach.jpg)

A hill covered in flowers, facing the sea:

![Off the track: ATV on a hill with flowers, facing the sea](docs/img/gallery/20-freeride-hill.jpg)

A steep slope:

![Off the track: ATV going down a steep slope above the sea](docs/img/gallery/21-freeride-slope.jpg)

## Speedometer

It sits next to the Thrill bar and shows your speed, the current gear, and the engine
RPM. The speed is in mph with the game in English and in km/h with the game in
Portuguese. Like the rest of the race display, it goes away during special tricks,
replays, the pause menu, and photo mode.

Each of the three items can be turned off in the game's main menu, under **Options >
Speedometer**. With all of them off, the speedometer does not appear.

## Controls

### Touch controls

![What each button does during a race](docs/img/gallery/04-controls-buttons.jpg)

- **Steering:** drag the circle on the left.
- **Pedals:** green throttle, red brake and reverse, nitro on the blue flame.
- **Tricks:** Y, B, and A in the air. The star is the special trick and glows when
  it is ready.
- **AUTO:** holds the throttle for you, leaving bigger nitro and brake buttons.
- **Pause** and **photo mode** sit in the corners of the screen.

Tricks take a single finger: in the air, slide from the throttle to the trick
button and keep dragging to do the variation.

![In the air, slide from the throttle to the trick and keep dragging to do the variation](docs/img/gallery/05-controls-tricks.jpg)

![With AUTO on, the ATV accelerates by itself](docs/img/gallery/06-controls-auto.jpg)

The buttons fade away after a few seconds without use and come back when you touch
the screen. In the game menus they become a directional pad with confirm and back
buttons, and there is a keyboard button for typing names.

Under **Controls**, in the side menu, you can:

- change the position and size of each group of buttons;
- turn the short vibration on touch on or off;
- hide the on-screen buttons.

### Button style

![The three button styles: Xbox, PlayStation, and PC](docs/img/gallery/14-button-styles.jpg)

| Style | What appears |
|---|---|
| **XBX** | A, B, X, and Y |
| **PS** | Cross, circle, square, and triangle |
| **PC** | Keyboard keys, with one color for each action |
| **AUTO** | Follows the connected controller. Without one, it uses the PC keys |

The style applies to the on-screen buttons and to the prompts inside the game.

### Physical controller

Connect a controller to your phone and play. The touch buttons disappear when you
use it and come back when you touch the screen. The whole side menu also works
with the controller: **Select** opens it, the directional pad moves through the
options, A confirms, B goes back, and LB and RB change section.

## Performance overlay and temperature emoji

![Performance overlay in row and column layouts, and the five temperature emojis](docs/img/gallery/07-overlay-emojis.jpg)

The overlay sits on top of the game and shows system information in real time. Each
item can be turned on or off separately:

| Item | What it shows |
|---|---|
| **GPU** | Graphics card usage |
| **CPU** | Processor usage |
| **RAM** | Memory in use |
| **PWR** | Power draw in watts |
| **CPU °F** | Processor temperature |
| **BAT °F** | Battery temperature |
| **FPS** | Frames per second |
| **1% low** | FPS at the worst moments, which reveals the stutters that the average hides |
| **Frame Time** | Time of each frame, with a graph |
| **RES** | Game and screen resolution |

With the app in Portuguese, both temperatures are in Celsius. In versions up to 1.2 they
were in Celsius in English too, as in the picture above.

The layout can be a **row**, across the top, or a **column**, on the side.

The **temperature emoji** sums up how hot the phone is in one picture:

| Emoji | Temperature |
|---|---|
| 🥶 | Below 86 °F (30 °C) |
| 🙂 | 86 °F to 99 °F (30 °C to 37 °C) |
| 😥 | 99 °F to 104 °F (37 °C to 40 °C) |
| 🥵 | 104 °F to 109 °F (40 °C to 43 °C) |
| 🔥 | Above 109 °F (43 °C) |

It works separately from the overlay and can sit in six positions on the screen, or
be turned off.

![Performance overlay and temperature emoji options in the side menu](docs/img/gallery/10-menu-overlay.jpg)

## Graphics and SGSR 1

- **FPS limit:** 24, 30, 40, 60, 120, or unlimited. The game menus stay at up to 60,
  to produce less heat.
- **True full screen:** the image uses the shape of your phone's screen, without
  stretching.
- **Shadow boost:** brightens the rider and the ATV when they are against the sun.
  It has light and strong levels.
- **Image color, bloom, and motion blur:** explained
  [below](#yellow-filter-bloom-and-motion-blur).
- **Sharper image (SGSR 1):** explained [below](#sgsr-1).

### Yellow filter, bloom, and motion blur

The original game covers every track with a yellowish filter, a strong glow, and a
speed blur. Under **Graphics**, in the side menu, you can now remove each one or only
soften it:

| Option | Choices | What it changes |
|---|---|---|
| **Image color** | Original, Soft, Neutral | The yellow filter. Soft removes half of it, and Neutral removes all of it. The brightness stays the same |
| **Bloom** | Original, Soft, Off | The glow around the sky and bright areas |
| **Motion blur** | Original, Soft, Off | The speed blur, which gets stronger with nitro |

The three options start as **Original**, so the game looks the way it always did until
you change them. They apply to races and to the loading screen. The game menus and the
garage do not change.

The same place on the track with each **Image color** choice:

![The same place on the track with the image color at Original, Soft, and Neutral](docs/img/gallery/22-image-color.jpg)

### Default settings

The first time it opens, the app checks the phone's graphics card and memory and
picks a starting point:

| Phone | Examples | Resolution | Quality | Shadows | FPS limit |
|---|---|---|---|---|---|
| **Entry level** | Adreno below 650, or less than 4 GB of RAM | 540p | Low | No | 40, or 30 if the screen does not reach 120 Hz |
| **Mid-range** | Adreno 650 to 735, most Mali and Xclipse | 720p | High | Yes | 60 |
| **High-end** | Adreno 740 or newer, Immortalis, with 8 GB of RAM or more | 1080p | High | Yes | 60 |

The 120 and unlimited settings are only used if you choose them. Resolution,
quality, and shadows are changed in the game's own video options, and the defaults
apply to a new save: if you already have a save, it keeps the options stored in it.
Only the mid-range level was tested on real phones.

### SGSR 1

**Snapdragon Game Super Resolution 1** is a Qualcomm technique that upscales the
game image to the screen resolution with sharper edges. The game is rendered at a
lower resolution, and the final image looks more defined than with a regular
upscale. It uses the graphics card a little more and can be turned off.

The same scene at 720p, enlarged 3 times:

![The same scene at 720p, enlarged 3 times, with SGSR 1 off and on](docs/img/gallery/12-sgsr1-zoom.jpg)

The full-screen comparison:

![Full-screen comparison of SGSR 1](docs/img/gallery/13-sgsr1-full-screen.jpg)

## Video drivers and Turnip

The game uses the system video driver, and all testing was done with it. If you
want, you can **import a custom driver, such as Turnip** for Adreno graphics cards.

- The file is a `.zip` with a `meta.json` and the driver's `.so`, the same format
  used by emulators and Winlator.
- You can import several and keep one on at a time. With all of them off, the system
  driver is used.
- The change applies when the game opens. The **Reopen now** button does it right
  away, but the current race is lost.
- If the game closes right after opening with an imported driver, the next time it
  opens the app offers to go back to the system driver.

If the game does not open at all, touch and hold the app icon and choose **Drivers and
Effects**: there you can import a driver or go back to the system one. The app also
warns you when the phone's own driver is too old for the game, which needs Vulkan 1.3.

The system driver is not changed: the imported one is used only inside this app.
Turnip has not been tested in this project yet, so results may vary.

![Side menu: Driver and Localization options](docs/img/gallery/15-menu-driver-localization.jpg)

## Side menu

The menu opens on top of the game and freezes the race. To open it, drag from the
**left edge** of the screen, use Android's **back**, or press **Select** on the
controller.

![Side menu home screen, with the photo mode button next to the title](docs/img/gallery/08-side-menu.jpg)

| Section | What it has |
|---|---|
| **📷 next to the title** | Enters photo mode, during a race |
| **Controls** | On-screen buttons, style, position, size, and vibration |
| **Performance overlay** | Overlay items, layout, and temperature emoji |
| **Graphics** | FPS limit, shadow boost, image color, bloom, motion blur, and SGSR 1 |
| **Driver** | Import, turn on, turn off, and remove drivers |
| **Localization** | Language of the app and the game |
| **Advanced** | Technical settings, explained below |
| **Extras** | Updates, bug reports, and credits |
| **Quit game** | Asks for confirmation and closes the game. The current race is lost |

![Side menu: Controls and Graphics options](docs/img/gallery/09-menu-controls-graphics.jpg)

Under **Advanced** (everything is off by default):

- **Measure processor usage:** writes to the logs where the game spends its time. It
  is meant for investigating slowness and makes the game slower.
- **Steady frame pacing:** tries to keep the same time between frames.
- **Asynchronous DXVK (gplasync):** reduces stutters when a new effect appears, but
  the effect may show up slightly late.
- **Unlock all tracks, events and garage slots:** opens everything to play, **without
  changing your progress**. When you turn it off, your own progress applies again, and
  the ATVs you built in the extra slots are kept.

Under **Extras**: check for updates, send logs and report a bug, and credits.

![Side menu: Advanced and Extras options](docs/img/gallery/16-menu-advanced-extras.jpg)

## Guided setup

The first time it opens, the app asks for your [language](#languages) and for file
access permission, and then follows these steps:

1. **Logs folder:** where the records used to find problems are kept.
2. **Save folder:** where your progress is kept.
3. **Performance and Stability:** video driver and effects folder, both optional.
4. **Game folder:** the one that contains `Pure.exe` and the `Data` folder. The app
   checks whether the files are from the right version, and warns you if some of them
   are missing or were changed.
5. **Recompiling the game:** the game code is translated to ARM64 on your phone, only
   once, while tips appear on the screen.

In Brazilian Portuguese there are two more steps, to choose the translated text and
the dubbed narrator.

| Step 4: game folder | Step 5: recompiling the game |
|---|---|
| ![Step 4: game folder](docs/img/gallery/02-setup-game-folder.jpg) | ![Step 5: recompiling the game](docs/img/gallery/03-setup-recompiling.jpg) |

### The effects folder

![Step 3: Performance and Stability](docs/img/gallery/01-setup-performance.jpg)

Visual effects are built while you play, which can cause small stutters the first
time. They are stored, and from then on the game runs more smoothly. If you choose a
folder in step 3, the effects stay there even after you update, reinstall, or clear
the app data. Without a chosen folder, they are kept inside the app and are lost when
you reinstall it or clear its data.

## Important: do not delete the game folder

The APK recompiles **only the game executable (`Pure.exe`) and the DLLs**
(`fmodex.dll`, `fmod_event.dll`, `binkw32.dll`). The translated code is stored inside
the app, which is why it takes up only a few dozen MB.

**Everything else** (textures, tracks, models, sounds, music, and videos from the
`Data` folder) **is read from the original game folder** while you play, and
`Pure.exe` is also opened from that folder at every start. None of it is copied into
the app.

So **do not delete the game folder** after installing or recompiling: without it, the
game does not open. Saves and settings are kept in a separate folder, chosen by you
(see below).

<a name="qual-versão-do-jogo-é-necessária"></a>

## Which version of the game you need

The translator was prepared for **one specific version** of the game files. It knows
where each function is inside `Pure.exe` and the DLLs. In another version the code
is at other addresses, and the game does not open or closes by itself.

The known version is **PURE for PC, version 1.0.0.1**: `Pure.exe` with a build date
of August 28, 2008, from Disney Interactive Studios, the release version. No patch is
needed. The files must be exactly these (SHA-256):

| File | Size | SHA-256 |
|---|---|---|
| `Pure.exe` | 5,685,248 bytes | `32a186879efa1bbe45704cf274e8fadfeef20f78ccc27b3b36bf587c38a2e45a` |
| `fmodex.dll` | 774,144 bytes | `37cad9b096de4ab38004260ae0fd1dde2b9a2b536a0810645a4992b1b1001175` |
| `fmod_event.dll` | 212,992 bytes | `6caf675ef6a753a3c0685884243e7ccbfc8d22fac46b38efc1c01126e516ec0e` |
| `binkw32.dll` | 171,008 bytes | `088cd328b6fad2514500714c777fa7dc8e30a9f61ea7dc96549a7835459c4ef6` |

When you choose the game folder, the app checks these four files. If any of them is
missing or different, it warns you and lets you choose another folder or continue
anyway.

While recompiling, the app also checks the contents of the seven rider animation
files used on the loading screen (`rider_01` to `rider_07`). If any of them was
altered, it warns you that the game may close while loading an event. You can still
continue.

The app needs the **installed folder** (the one with `Pure.exe` and the `Data`
folder). An ISO or the installation DVD does not work directly: they contain the
Windows installer with compressed files. Install the game on a PC and copy the
installed folder to your phone.

## Saves: in a folder you choose, and never erased

In the folder you pick for the save, in the second step, the app creates a folder
called **`Save`** with the game progress and settings. It can be any folder on the
phone, for example `ATVsFreestyle/`, next to the game folder.

Since the save is kept outside the app's internal storage:

- **Updating the APK does not touch the save.** The game continues from where you
  stopped.
- **Uninstalling the app or using "Clear data" does not erase the save either:** the
  `Save` folder stays there.
- **To back up, just copy the `Save` folder** somewhere else whenever you want.

### The `Save_Old` rule

After "Clear data" or a reinstall, the guided setup appears again. If you choose the
same folder and it already has a `Save` folder with files, the app **does not erase
or mix** that save: it asks whether you want to **continue where you left off** or
**start a new game**. With a new game:

1. The existing `Save` folder is renamed to **`Save_Old`**.
2. If there is already a `Save_Old`, the name used is **`Save_Old2`**, then
   **`Save_Old3`**, and so on. No old folder is overwritten.
3. A new, empty `Save` folder is created, and the game starts a new save.
4. The app shows on screen which name the old folder was given.

**To go back to an old save:** with the game closed, rename the current `Save` folder
to something else (for example `Save_New`) and remove the `_Old...` from the name of
the folder you want, leaving just **`Save`**. The game always reads the folder called
`Save`.

### Changing the folders later

Touch and hold the app icon. The shortcuts are **Game folder**, **Save folder**,
**Logs folder**, and **Drivers and Effects**. When you choose another folder for the save,
logs, or effects, the existing files are **moved** to it the next time the game opens.
Each file is copied and checked, and only then is the original erased. If anything
fails, nothing is erased.

If the new folder already has a `Save` with files, the app asks which of the two you
want to use. The other one is kept.

If no folder is chosen, the save is kept in the app folder
(`Android/data/com.atvsfreestyle/files/userdata`). In that case, uninstalling the app
or clearing its data erases the save too.

## What is still missing

- **Online play:** the original servers no longer exist, so it was removed from the main
  menu. Playing on the same Wi-Fi network works, in
  [Local Multiplayer](#local-multiplayer).
- **Rider voices in Portuguese:** only the narrator is dubbed.

## Reporting a problem

In the side menu, under **Extras**, tap **Send logs and report a bug**. The app packs
the logs into a `.zip` file in the Download folder and opens the report page. Attach
the file and say what you were doing when it happened, which phone you have, and
whether you were using an imported driver.

Since version 1.2 the logs are more complete. They include the phone model, graphics
card, app settings, messages from the system about this app, and the list of files in
the game folder with their checksums, but not the files themselves. Issues on GitHub
are public, so take a look at the `.zip` first if you want to.

## What it is (and what it is not)

- **Static recompilation:** during the guided setup, the app reads the x86 code of
  `Pure.exe` and the DLLs (FMOD and Bink) and translates each function to ARM64, only
  once. The result is stored in the app, and nothing is translated while the game
  runs.
- **It is not dynamic recompilation** (translation during the game, like Box64/FEX):
  there is no JIT.
- **It is not an emulator:** there is no interpreter or virtual CPU. If a function is
  missing from the recompilation, the game closes with an error instead of falling
  back to an emulated mode.
- **What surrounds it:** the game was made for Windows and DirectX 9. The APK
  therefore has its own layer that replaces the Windows functions (files, threads,
  sound, controller), and DirectX 9 becomes Vulkan through DXVK (translation of
  graphics calls, not emulation).

The translated code still keeps the "shape" of x86 (registers and the game's 32-bit
memory). The idea is the same as in projects like N64Recomp and XenonRecomp.

In short: **a native ARM64 port made through static recompilation.**

## How it works

1. **Analysis.** `recomp/analyze.py` and `recomp/gen.py` find where each function
   starts, the jump tables, and the function pointers.
2. **Translation on the phone.** `recomp/a64/` reads the user's files and writes ARM64
   code directly, with no built-in compiler. The APK carries no game code.
3. **The game's "Windows".** `runtime/` loads the executable into memory, answers the
   Windows calls, and handles files, threads, sound, and controllers. The rewritten
   functions, such as the photo mode camera and No Limits, are in
   `runtime/overrides.c` and the files next to it.
4. **Image.** The game's DirectX 9 becomes Vulkan through DXVK.
5. **Game screens.** The screens that need adjusting, such as the main menu and the
   Portuguese text, are converted in the device's memory. The original files are not
   changed.
6. **App.** `android/apk/` has the guided setup, the touch controls, the side menu,
   and the overlay.

## Building the prototype (Linux)

This is the development path, which generates C from the executable and runs on a
computer. For Android, see `android/build_native.sh` and `android/build_apk.sh`.

Requirements: Python 3.10+, `pip install angr pefile capstone unicorn`, gcc, and make.

```sh
python recomp/analyze.py /path/to/Pure/Pure.exe build/analysis.json   # ~5 min
python recomp/gen.py /path/to/Pure/Pure.exe build/analysis.json build/gen
make -j4 GEN=build/gen                                                # ~3 min
./build/atv /path/to/Pure
```

Useful variables: `ATV_TRACE=1` lists each imported function called;
`ATV_TRACE_CALLS=1` lists the indirect calls; `ATV_USER_DIR` sets the folder for saves
and settings (default `./userdata`).

The expected executable is described in
[Which version of the game you need](#which-version-of-the-game-you-need).

## Principles

- No game file, and no code generated from one, is uploaded to this repository. What
  is in `build/` is derived from the game and is **never** versioned.
- Performance options must not reduce image or sound quality without your choosing it.
- The app never erases the user's save.

## Third-party code credits

- [DXVK](https://github.com/doitsujin/dxvk) 2.6.2 (zlib) with the
  [dxvk-gplasync](https://gitlab.com/Ph42oN/dxvk-gplasync) patch (`android/dxvk-gplasync-2.6.2-1.patch`).
- [libadrenotools](https://github.com/bylaws/libadrenotools) (BSD-2-Clause), to load the imported video driver.
- [Snapdragon Game Super Resolution 1](https://github.com/SnapdragonGameStudios/snapdragon-gsr)
  (BSD-3-Clause, © Qualcomm Innovation Center, Inc.), in the "Sharper image (SGSR 1)" option.
  The full license is in `src/dxvk/shaders/atv_sgsr1.glsl`, inside `android/dxvk-2.6.2-android.patch`.
- **Opus 1.5.2** (Xiph.Org and contributors, 3-clause BSD license): reads the
  Portuguese narrator recordings. The code is not in this repository; see `OPUS=` in
  `android/build_native.sh` and https://opus-codec.org/license/.

## Setup image credits

The silhouettes in the guided setup are filled with public domain (CC0) landscape
photos, taken from the Ubuntu Budgie wallpaper packages. No game image is included in
the APK.

| Step | Photo | Author |
|---|---|---|
| 1 | boats (tinted sepia) | Quangpraha |
| 2 | outdoor mineral pool | Brodie Vissers |
| 3 | forest road (with a painted puddle and splashes) | Monika Murren |
| 4 and language screen | sea coast | Pasquale Vitiello |
| 5 | trakking | Pitchanok |
| 6 | foggy mountain ridge | Rosan Harmens |
| 7 and storage access screen | sundown beach | Quino Al |

## About the images on this page

The photo mode and Freeride pictures are real captures, taken on a Poco F6. The end of
race screen is also real. The setup, controls, overlay, and menu screens were generated
on a computer with the app's own code (version 1.1, and version 1.2 for the Controls
and Graphics options), the last three over one of those captures. The image color
comparison uses real captures from the Poco F6. The numbers in the overlay are an example. The SGSR 1 comparison was computed
from a capture of the game.

## Disclaimer

PURE, its name, and its images belong to their owners. This is a fan-made project with
no official purpose and no connection to Disney or Black Rock Studio, and it requires a
copy of the game.
