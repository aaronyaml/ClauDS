<p align="center"><img src="docs/img/social.png" alt="ClauDS: an unofficial Claude Code client for the 3DS, showing the session list and a chat"></p>

<p align="center"><b>ClauDS</b> is pronounced <b>"Claudius"</b> (CLAW-dee-us)</p>

<p align="center"><a href="https://github.com/aaronyaml/ClauDS/releases/latest"><b>Download</b></a> · <a href="#set-up">Set up</a> · <a href="#controls">Controls</a> · <a href="#security">Security</a> · <a href="#if-something-goes-wrong">Help</a></p>

Chat, talk out loud, take photos, and run real coding sessions from a handheld. The top screen is for reading and the bottom one is for doing.

**Unofficial.** Not made, endorsed or supported by Anthropic or Nintendo. It uses your own Claude plan through Claude Code, so you don't need an API key.

**Tested on a real New 2DS XL.** Every update is tried on one. Other 3DS and 2DS models should work but haven't been tested, so please [report any problems](https://github.com/aaronyaml/ClauDS/issues).

How it fits together:

```
3DS or 2DS  <-- encrypted link -->  bridge on your computer  -->  Claude Code  -->  your project
```

## What it does

<p align="center"><img src="docs/img/screens.png" alt="The session list, a chat, a permission request, a question with buttons, and talk mode"></p>

- **Sessions:** Claude Code in your own project folders, found automatically. Start sessions, or pick up ones already on your computer and watch them update live.
- **New projects:** name one on the console. Your computer makes an empty folder in `ClauDS Projects` in your home folder, and Claude starts there. Set `CLAUDS_PROJECTS` to use another place.
- **Talk mode:** speak, pause, and hear the answer. Then it listens again.
- **Permissions on the console:** see exactly what will run or change, then A to allow or B to refuse.
- **Questions:** Claude's choices become buttons. You can also type or speak your own answer.
- **Photos and pictures:** send what the camera sees, and see images Claude shows you.
- **Close the lid:** Claude carries on. The answer is waiting when you're back.
- **Apps for the console:** Claude can write a homebrew app and install it on the SD card, once you approve it on the console.

## You need

- A 3DS or 2DS family console with custom firmware and the Homebrew Launcher. (Not the original DS or DSi.)
- A Mac, Linux computer or server with Python 3.9 or newer and [Claude Code](https://code.claude.com), signed in to your own Claude plan.

## Set up

Get `ClauDS.cia` from the [latest release](https://github.com/aaronyaml/ClauDS/releases/latest), and this repository with **Code > Download ZIP** or `git clone https://github.com/aaronyaml/ClauDS`.

1. **App:** copy `ClauDS.cia` to `/cias/` on the SD card, open FBI on the console, then go to SD > cias > ClauDS.cia > *Install and delete CIA*. ClauDS appears on the HOME Menu. (Prefer the Homebrew Launcher? Copy `ClauDS.3dsx` to `/3ds/ClauDS/` instead.)
2. **Bridge:** on a Mac, run `bash bridge/start-mac.command` in Terminal. It sets itself up the first time. Elsewhere, run `python3 bridge/clauds_bridge.py`, and `pip install pillow faster-whisper` first if you want pictures and voice input.
3. **Pair:** the bridge shows a QR code. Open ClauDS, press A, and point the camera at it. That's all.

No working camera? Put both on the same Wi-Fi and choose **Compare a code**: check that both show the same six digits and say yes on each. To pair another console later, type `p` in the bridge window.

**Updates:** while it runs, the bridge checks this repository's releases every minute. When there's a new version, and GitHub's build and tests passed for it, it asks in its window and on your console:

- **Update on the console:** the app installs over Wi-Fi, then the bridge updates and restarts itself.
- **Type `y` in the bridge window:** the bridge updates and restarts, then your console offers its own update.

It waits for Claude to finish before it restarts. Type `u` to check right away. In a git clone it only moves forward to the release, and leaves the folder alone if you have changes or commits of your own. The previous bridge files are kept in `~/.clauds/previous-bridge` (not for git clones). To stop checking, run `python3 bridge/clauds_bridge.py updates off`. The console part needs the HOME Menu version, 0.1.8 or later.

**Code projects and sessions:** the first time it starts, the bridge asks whether to show everything you've used Claude Code for on this computer. If you'd rather pick, say no and share folders one at a time with `python3 bridge/clauds_bridge.py add ~/code/my-project`.

**claude.ai chats:** when the bridge first starts, say yes to the desktop app connector, then quit and reopen Claude's desktop app. In any chat there, say **"Send my recent chats to ClauDS"**. Claude finds them and adds them to the list on your console while the bridge runs. Run it again whenever you want newer ones. Claude can often see only parts of older chats, and those are marked. Turn it off with `python3 bridge/clauds_bridge.py desktop off`.

**Everything, word for word (optional):** use a data export instead. On claude.ai, open **Settings > Privacy > Export data**. Save the download from the email to your Downloads folder. The bridge finds it: type `i` and press Enter in its window to bring it in. An export can come as several files, so save them all. If you only get a small `manifest.json`, open the links inside it one at a time in the browser where you're signed in to claude.ai. Links may work only once and expire after 24 hours. After that, later exports come in by themselves within a minute of landing in Downloads, with no copies.

**Carrying on one claude.ai chat live:** in the Claude desktop app, right-click the chat and choose **Move to Claude Code**, if your account has that option yet. It becomes a Code session on your computer, which ClauDS shows and follows live.

The Mac script asks these for you. Elsewhere, run `python3 bridge/clauds_bridge.py setup`. For everything else, use `--help`.

Away from home, or with your computer off? See [docs/ANYWHERE.md](docs/ANYWHERE.md).

To update by hand (needed once from 0.1.9 or older), install the new `ClauDS.cia` over the old one, get the new repository files and restart the bridge. Your pairing is kept.

## Controls

| | Chat | Permission | Question | Talk |
|---|---|---|---|---|
| **A** | Write, or send | **Allow** | Choose | Start or finish talking |
| **B** | Back | **Refuse** | Skip | Back to typing |
| **X** | Cycle mode | Next page | Next answer | |
| **Y** (hold) | Dictate | | Speak an answer | |
| **L** | Talk mode | | | |
| **R** | Photo, or stop Claude | | | |
| **SELECT** | Settings | | | |
| **D-pad, Circle Pad** | Scroll | Scroll | Move | Scroll |
| **D-pad left** | Open or fold tool steps | | | |

The main list has your Claude Code sessions, plus any chats sent from claude.ai. New sessions always run in a project folder. Y deletes the selected one (it asks first), and START quits. Deleting a session also removes it from Claude Code on your computer, but never touches your project's files, and a copy of the conversation is kept in `~/.clauds/deleted`. Move it back to the same folder in `~/.claude/projects` to restore it. Other chats are deleted for good.

Commands and file reads are summed up in one line, like "Read a file, ran 5 commands". D-pad left opens them. They start folded each time you open the app. The console's battery is shown at the top right.

## Security

- The pairing QR code works once and expires after three minutes. Anyone who scans it before you do gets in, so don't show it on a stream. The six-digit method uses X25519. Each console has its own key, and you can revoke it.
- Everything on the link is encrypted and authenticated. Details are in [docs/PROTOCOL.md](docs/PROTOCOL.md). It hasn't had an independent audit.
- New sessions always start in **Ask first**. There is no "skip all permissions" mode. Rules already in your Claude Code settings still apply, so anything you've pre-approved there won't ask.
- Updates come from this repository's GitHub releases over HTTPS, are checked against GitHub's checksum, and install only after you agree. They aren't signed separately, so they're as trustworthy as this repository. The console refuses to install anything that isn't ClauDS. Checking sends GitHub nothing about you beyond what any download does, such as your IP address.
- SD card changes are confirmed by the console itself, in every mode. Writes are limited to `/3ds`, `/Themes` and `/Splashes`, and replaced or deleted files are kept in `/3ds/ClauDS/backup`. Firmware, Luma and boot files can't be changed. Internal storage can be read, never written: each file read asks first, and the files that identify your console or accounts are off limits. Listing folders and installed apps doesn't ask.
- Losing the console or its SD card means losing its key. Run `devices`, then `forget <number>`.
- Everyone runs their own bridge with their own Claude sign-in. Don't host one for other people.

Found a security problem? Please follow [SECURITY.md](SECURITY.md) instead of opening an issue.

## If something goes wrong

- **The QR code won't scan:** make the Terminal window bigger and hold the console about 30 cm away. X switches the zoom. Or compare a six-digit code instead.
- **It can't connect:** pairing needs both on the same Wi-Fi, and guest networks often keep devices apart. Your computer's firewall has to let Python accept connections. The connect screen shows a short code when it fails, so include that in a report.
- **No voice input or pictures:** those need `faster-whisper` and `pillow`. The Mac script tries to install both, and says so if it can't.
- **Claude never answers:** run `claude` on the computer and check that you're signed in.

## Limits

- claude.ai chats and projects are a snapshot, not live, because Anthropic offers no way for other apps to read them, and using your claude.ai login to get round that would break its terms. Personal exports leave out the files you've put in a project, so only its instructions come over.
- Cloud sessions in the Claude app aren't shown, for the same reason.
- Session syncing reads Claude Code's own transcript files, whose format can change between versions.

## Build it

With [devkitPro](https://devkitpro.org/wiki/Getting_Started) and `3ds-dev` installed: `make -C 3ds`. GitHub Actions builds it on every push. For the HOME Menu version, also install [makerom](https://github.com/3DSGuy/Project_CTR) and [bannertool](https://github.com/carstene1ns/3ds-bannertool), then `make -C 3ds cia`. Tests: `python tests/test_link.py`.

| Folder | What's in it |
|---|---|
| `3ds/` | The console app, in C |
| `bridge/` | The program that runs on your computer |
| `host/` | Runs the same app on a desktop from a script, for testing |
| `tests/` | Checks the link, pairing and SD card rules |
| `tools/` | Turns fonts, icons and the logo into C data |
| `docs/` | The link protocol, and using it away from home |

`3ds/source/plat.h` is everything the app needs from the machine, and `host/plat_host.c` runs the same app on a desktop from a script.

Want to help? See [CONTRIBUTING.md](CONTRIBUTING.md). Changes are listed in [CHANGELOG.md](CHANGELOG.md).

## Licence

[MIT](LICENSE). Other people's work is credited in [THIRD_PARTY.md](THIRD_PARTY.md).

Claude is a trademark of Anthropic. Nintendo 3DS and Nintendo 2DS are trademarks of Nintendo. For a terminal-style take on the same idea, see [ds-claude-terminal](https://github.com/logancarrillo/ds-claude-terminal).
