<p align="center"><img src="docs/img/social.png" alt="ClauDS: Claude Code, on your 3DS. An open handheld shows a chat on the top screen and big buttons on the bottom one."></p>

<p align="center">
<a href="https://github.com/aaronyaml/ClauDS/releases/latest"><img src="https://img.shields.io/github/v/release/aaronyaml/ClauDS?label=download&color=18b2b8&style=for-the-badge" alt="Download the latest release"></a>
<img src="https://img.shields.io/badge/tested_on-a_real_2DS_XL-ff7a60?style=for-the-badge" alt="Tested on a real 2DS XL">
<img src="https://img.shields.io/badge/price-free,_forever-b0a0f0?style=for-the-badge" alt="Free, forever">
</p>

**Your old 3DS can write code now.** ClauDS puts [Claude Code](https://code.claude.com) on a Nintendo 3DS or 2DS. Read on the top screen, poke things on the bottom one, or hold it up and talk.

Your computer does the heavy lifting. The console is the comfy bit you hold.

*(Say it "Claudius": CLAW-dee-us.)*

<p align="center"><img src="docs/img/demo.gif" width="570" alt="A tour of the app: picking a session, reading a chat, approving a command, installing a game mod, and talk mode"></p>

## What can it do?

- 🎮 **Run real coding sessions.** Start one, or pick up what you were doing on your computer and watch it update live.
- 🗣️ **Talk.** Say something, pause, hear the answer.
- 📸 **See.** Point the camera at a thing and ask about it.
- ✨ **Start from nothing.** Name a new project and Claude gets going in a fresh folder.
- 🕹️ **Mod your games.** Give Claude a mod, or make one together, and it goes on the SD card wirelessly. Changed your mind? Taking it off, or putting it back, is one request.
- 🧰 **Make apps for the console, on the console.** Describe a homebrew app and play it a few minutes later.
- 😴 **Close the lid.** Claude keeps working and your answer is there when you're back.

Whenever Claude needs a decision, you get big friendly buttons. **A** for yes, **B** for no.

## Get started

**You'll need**

- a 3DS or 2DS family console with [custom firmware](https://3ds.hacks.guide) and the Homebrew Launcher (the original DS and DSi won't work)
- a Mac or Linux computer with Python 3.9 or newer
- [Claude Code](https://code.claude.com) on that computer, signed in to your own Claude plan. No API key needed.

**1. Put the app on your console.** Grab `ClauDS.cia` from the [latest release](https://github.com/aaronyaml/ClauDS/releases/latest), copy it to `/cias/` on the SD card, and install it with FBI. ClauDS shows up on the HOME Menu.

**2. Start the bridge on your computer.** That's the little program that connects the two. [Download this repository](https://github.com/aaronyaml/ClauDS/archive/refs/heads/main.zip), unzip it, and run:

```
bash bridge/start-mac.command        # Mac: sets itself up the first time
python3 bridge/clauds_bridge.py      # Linux
```

**3. Say hello.** The bridge shows a QR code. Open ClauDS, press **A**, point the camera at it. Done! 🎉

<details>
<summary><b>No camera, no HOME Menu version, or on Linux?</b></summary>

- **Broken camera:** put both on the same Wi-Fi and choose **Compare a code**. Check that both show the same six digits, then say yes on each.
- **Homebrew Launcher instead of the HOME Menu:** copy `ClauDS.3dsx` to `/3ds/ClauDS/`. This version can't update itself.
- **Linux:** run `pip install pillow faster-whisper` first if you want pictures and voice input, and `python3 bridge/clauds_bridge.py setup` to choose what to share.
- **Another console:** type `p` in the bridge window to pair it.

</details>

<details>
<summary><b>Choosing which projects show up</b></summary>

The first time it starts, the bridge asks whether to show everything you've used Claude Code for on this computer. Rather pick? Say no, then share folders one at a time:

```
python3 bridge/clauds_bridge.py add ~/code/my-project
```

New projects made on the console go in `ClauDS Projects` in your home folder. Set `CLAUDS_PROJECTS` to put them somewhere else.

</details>

<details>
<summary><b>Bringing in chats from claude.ai</b></summary>

- **A few recent ones:** say yes to the desktop app connector when the bridge first starts, then quit and reopen Claude's desktop app. In any chat there, say **"Send my recent chats to ClauDS"**. Claude can often see only parts of older chats, and those are marked. Turn it off with `python3 bridge/clauds_bridge.py desktop off`.
- **Everything, word for word:** on claude.ai, open **Settings > Privacy > Export data** and save the download to your Downloads folder. Type `i` in the bridge window to bring it in. An export can be several files, so save them all. If you only get a small `manifest.json`, open the links inside it one at a time in the browser where you're signed in, within 24 hours. Later exports come in by themselves.
- **One chat, live:** in the desktop app, right-click it and choose **Move to Claude Code**, if you have that option yet. It becomes a session that ClauDS follows.

</details>

<details>
<summary><b>Playing away from home</b></summary>

Pair at home first. After that it works from any Wi-Fi, as long as your computer is on and reachable from the internet. [docs/ANYWHERE.md](docs/ANYWHERE.md) shows how.

</details>

## Which button does what?

| | Main list | In a chat | When Claude asks | Talk mode |
|---|---|---|---|---|
| **A** | Open | Write, or send | **Yes** | Start or finish talking |
| **B** | | Back | **No**, or skip | Back to typing |
| **X** | | Change mode | Next page or answer | |
| **Y** | Delete | Hold to dictate | Hold to say your answer | |
| **L** | | Talk mode | | |
| **R** | | Photo, or stop Claude | | |
| **SELECT** | **Pairing** | **Settings** | | |
| **START** | Quit | | | |
| **D-pad** | Move | Scroll. Left shows each step Claude took | Scroll or move | Scroll |

**How much Claude is left?** The top screen shows how much of your session and weekly limits you've used, plus any model with its own limit, like Fable. It keeps up while Claude works, and turns red at 75%.

Deleting a session never touches your project's files, and a copy of the conversation stays in `~/.clauds/deleted` on your computer. Chats from claude.ai are deleted from ClauDS for good, but stay on claude.ai.

## Mods

Ask for something like *"install the mod in this folder for my copy of Snake Quest"*. Your console shows the game's name and what's in the mod, and waits for your **A**.

- The game's old mods are kept, so *"put it back how it was"* works.
- If the Wi-Fi drops halfway, nothing changes. You never get half a mod.
- ClauDS only touches that one game's mod folder. The game, your saves and the system stay as they are.

**Make your own.** Try *"make the title screen of Snake Quest say my name"*. Claude looks through the game's files, asks to copy the ones it needs to your computer, changes them, and sends back a mod. Then you play it and say what to fix, because Claude can't see the game. Text, pictures, sounds and levels are fair game. Some games are much harder than others, and changing how a game's code works needs a `code.bin` you've dumped yourself with GodMode9. The files belong to the game's makers, so keep them to yourself and share only your changes.

Mods need [Luma3DS](https://github.com/LumaTeam/Luma3DS) with **Enable game patching** ticked: hold SELECT while you turn the console on. ClauDS tells you if it's off. Code mods and plugins run inside the game, so stick to ones from people you trust.

## Updates

When a new version is out and has passed its tests, ClauDS asks on your console and in the bridge window. Say yes on either. It installs over Wi-Fi, waits for Claude to finish, and keeps your pairing.

<details>
<summary><b>More about updating</b></summary>

- Say yes on the console to update both. Type `y` in the bridge window to update the bridge, and the console then offers its own.
- Type `u` to check right now. Turn checking off with `python3 bridge/clauds_bridge.py updates off`.
- In a git clone it only moves forward to the release, and leaves the folder alone if you have changes of your own.
- Your last bridge files are kept in `~/.clauds/previous-bridge` (not for git clones).
- To do it by hand, install the new `ClauDS.cia` over the old one, swap in the new bridge files and restart the bridge.

</details>

## Is it safe?

Here's the honest version.

**Your console and computer talk in private.** Everything between them is encrypted, with new throwaway keys for every connection. Claude Code on your computer reads your messages as plain text and sends them to Anthropic, the same as when you use it there.

**The key keeps changing.** Pairing makes a random 256-bit key, and it's replaced after pairing and after every update. Both sides work out the new one without ever sending it. Think someone saw yours? Press SELECT in the main list to open **Pairing**, then choose **Change the key**. If someone may already be using it, or you have a new computer, choose **Unpair** and scan a new code.

**Your console has the last word.** Nothing is written to, installed on or deleted from the SD card until you press A, and changed or deleted files are backed up in `/3ds/ClauDS/backup`. Firmware, system titles, Luma's own files and boot files are off limits. Internal storage can be read if you say yes, never written.

<details>
<summary><b>The small print</b></summary>

- Nobody independent has audited the encryption. How it works is in [docs/PROTOCOL.md](docs/PROTOCOL.md).
- The pairing QR code works once and expires after three minutes. Whoever scans it first gets in, so don't show it on a stream.
- The key is in `/3ds/ClauDS/config.txt` on the SD card and `~/.clauds/config.json` on your computer. Don't share either file. Lost your console? Run `python3 bridge/clauds_bridge.py devices`, then `forget <number>`.
- Random numbers come from the secure generators built into your computer and console, with camera noise and button timing mixed in.
- New sessions start in **Ask first**, and there's no "skip all permissions" mode. Anything you've already allowed in Claude Code's own settings stays allowed.
- Claude can list folders, installed apps and the files inside your games without asking. Copying a game's files asks first. Files that identify your console or accounts are never readable.
- Updates come from this repository's releases, are checked against GitHub's checksum and aren't signed separately. The console refuses to update to anything that isn't ClauDS.
- Everyone runs their own bridge with their own Claude sign-in. Don't host one for other people.

</details>

Found a hole? Please tell us [privately](SECURITY.md) instead of opening an issue.

## Something's not working

- **The QR code won't scan.** Make the bridge window bigger and hold the console about 30 cm away. X changes the zoom.
- **It can't connect.** Pairing needs both on the same Wi-Fi, and guest networks often keep devices apart. Your computer's firewall has to let Python accept connections.
- **No voice or pictures.** Those need `faster-whisper` and `pillow`. The Mac script tries to install both and says so if it can't.
- **Claude never answers.** Run `claude` on your computer and check you're signed in.
- **A game crashes with a mod.** Ask Claude to remove it. The console itself is fine.

Still stuck? [Open an issue](https://github.com/aaronyaml/ClauDS/issues), with the short code from the connect screen if there is one. Every update is tried on a real New 2DS XL. Other models should work, and we'd love to hear if yours does.

**Can't do:** claude.ai chats are copies, not live, and Claude's cloud sessions don't show up, because Anthropic doesn't offer other apps a way to read them. Session syncing reads Claude Code's own files, so a big Claude Code update could break it for a while.

## Build it, break it, improve it

```
make -C 3ds                    # the app (needs devkitPro with 3ds-dev)
make -C 3ds cia                # the HOME Menu version (needs makerom and bannertool too)
python3 tests/test_link.py     # the tests (needs gcc)
```

| Folder | What's inside |
|---|---|
| `3ds/` | The console app, in C |
| `bridge/` | The program on your computer, in plain Python |
| `host/` | Runs the same app on a desktop, for testing |
| `tests/` | Checks the link, keys, mods and SD card rules |
| `tools/` | Turns fonts, icons and the logo into C |
| `docs/` | How the link works, and playing away from home |

Ideas and fixes welcome: start with [CONTRIBUTING.md](CONTRIBUTING.md). What's new is in [CHANGELOG.md](CHANGELOG.md).

## Free. Not for sale.

Use ClauDS for anything, at home or at work, including in a business. Read it, change it, share it, build on it. **Just don't sell it**, or sell something that's mostly ClauDS underneath. We won't either.

The legal version is the [MIT licence with the Commons Clause](LICENSE). Because selling isn't allowed, it isn't "open source" by the strict definition, but all the code is here. Version 0.5.0 can be used under these terms too, and versions up to 0.4.0 keep the plain MIT licence they came with. Parts made by other people keep [their own licences](THIRD_PARTY.md).

---

<p align="center"><sub>Unofficial fan project. Not made, endorsed or supported by Anthropic or Nintendo. Claude is a trademark of Anthropic. Nintendo 3DS and 2DS are trademarks of Nintendo.<br>Like terminals? Try <a href="https://github.com/logancarrillo/ds-claude-terminal">ds-claude-terminal</a>, a different take on the same idea.</sub></p>
