<p align="center"><img src="assets/icon-512.png" width="112" alt="ClauDS logo"></p>
<h1 align="center">ClauDS</h1>
<p align="center">Say it "Claudius". A pocket client for Claude Code on the Nintendo 3DS and 2DS family.</p>

<p align="center"><img src="docs/img/screens.png" alt="Four ClauDS screens from an example session: a reply, a permission request, a question with answers, and talk mode"></p>

<p align="center"><a href="https://github.com/aaronyaml/clauds/releases/latest"><b>Download</b></a> · <a href="#set-up">Set up</a> · <a href="#controls">Controls</a> · <a href="#security">Security</a> · <a href="#if-something-goes-wrong">Help</a></p>

Chat, talk out loud, take photos, and run real coding sessions from a handheld. The top screen is for reading and the bottom one is for doing.

**Unofficial.** Not made, endorsed or supported by Anthropic or Nintendo. It uses your own Claude plan through Claude Code, so you don't need an API key.

**Early days.** It installs and connects on a New 2DS XL, but most testing so far has been in an emulator. Expect rough edges, and please [report them](https://github.com/aaronyaml/clauds/issues).

How it fits together:

```
3DS or 2DS  <-- encrypted link -->  bridge on your computer  -->  Claude Code  -->  your project
```

## What it does

- **Home:** chat with web search.
- **Code:** Claude Code in your own project folders. Start sessions, or pick up ones already on your computer and watch them update live.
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

Get `ClauDS.cia` from the [latest release](https://github.com/aaronyaml/clauds/releases/latest), and this repository with **Code > Download ZIP** or `git clone https://github.com/aaronyaml/clauds`.

1. **App:** copy `ClauDS.cia` to `/cias/` on the SD card, open FBI on the console, then go to SD > cias > ClauDS.cia > *Install and delete CIA*. ClauDS appears on the HOME Menu. (Prefer the Homebrew Launcher? Copy `ClauDS.3dsx` to `/3ds/ClauDS/` instead.)
2. **Bridge:** on a Mac, run `bash bridge/start-mac.command` in Terminal. It sets itself up the first time. Elsewhere, run `python3 bridge/clauds_bridge.py`, and `pip install pillow faster-whisper` first if you want pictures and voice input.
3. **Pair:** the bridge shows a QR code. Open ClauDS, press A, and point the camera at it. That's all.

No working camera? Put both on the same Wi-Fi and choose **Compare a code**: check that both show the same six digits and say yes on each. To pair another console later, type `p` in the bridge window.

Share a project with `python3 bridge/clauds_bridge.py add ~/code/my-project`. Run it with `--help` for the rest: showing other sessions, importing claude.ai chats, unpairing.

Away from home, or with your computer off? See [docs/ANYWHERE.md](docs/ANYWHERE.md).

To update, install the new `ClauDS.cia` over the old one, get the new repository files and restart the bridge. Your pairing is kept.

## Controls

| | Chat | Permission | Question | Talk |
|---|---|---|---|---|
| **A** | Write, or send | **Allow** | Choose | Start or finish talking |
| **B** | Back | **Refuse** | Skip | Back to typing |
| **X** | Cycle mode (Code) or model (Home) | Next page | Next answer | |
| **Y** (hold) | Dictate | | Speak an answer | |
| **L** | Talk mode | | | |
| **R** | Photo, or stop Claude | | | |
| **SELECT** | Settings | | | |
| **D-pad, Circle Pad** | Scroll | Scroll | Move | Scroll |
| **D-pad left** | Open or fold tool steps | | | |

START quits from the main list.

Commands and file reads are summed up in one line, like "Read a file, ran 5 commands". D-pad left opens them. They start folded each time you open the app. The console's battery is shown at the top right.

## Security

- The pairing QR code works once and expires after three minutes. Anyone who scans it before you do gets in, so don't show it on a stream. The six-digit method uses X25519. Each console has its own key, and you can revoke it.
- Everything on the link is encrypted and authenticated. Details are in [docs/PROTOCOL.md](docs/PROTOCOL.md). It hasn't had an independent audit.
- New sessions always start in **Ask first**. There is no "skip all permissions" mode. Rules already in your Claude Code settings still apply, so anything you've pre-approved there won't ask.
- SD card changes are confirmed by the console itself, in every mode. Writes are limited to `/3ds`, `/Themes` and `/Splashes`, and replaced or deleted files are kept in `/3ds/ClauDS/backup`. Firmware, Luma and boot files are out of reach, and the HOME Menu version has no permission to touch internal memory at all (see `3ds/app.rsf`).
- Losing the console or its SD card means losing its key. Run `devices`, then `forget <number>`.
- Everyone runs their own bridge with their own Claude sign-in. Don't host one for other people.

Found a security problem? Please follow [SECURITY.md](SECURITY.md) instead of opening an issue.

## If something goes wrong

- **The QR code won't scan:** make the Terminal window bigger and hold the console about 30 cm away. X switches the zoom. Or compare a six-digit code instead.
- **It can't connect:** pairing needs both on the same Wi-Fi, and guest networks often keep devices apart. Your computer's firewall has to let Python accept connections. The connect screen shows a short code when it fails, so include that in a report.
- **No voice input or pictures:** those need `faster-whisper` and `pillow`. The Mac script tries to install both, and says so if it can't.
- **Claude never answers:** run `claude` on the computer and check that you're signed in.

## Limits

- Live claude.ai chats can't be shown, because there's no official way to read them. `import` brings in a snapshot from claude.ai's data export.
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
