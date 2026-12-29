# Changelog

## 0.8.0

- See how much of your Claude plan you've used: the session, the week, and any model with its own weekly limit, such as Fable. All of them show at once, on the start screen and under every chat, and keep up while Claude works.
- Fixed: looking inside a game failed with `D9004676`. The console's file service never gives one app another's files, whatever its permissions, so ClauDS now reads them through Luma3DS. Still only ever reading.

## 0.7.0

- Make your own mods: Claude can look through the files of a game you have and, once you approve the list, copy the ones it needs to your computer to work on. Games are only ever read.

## 0.6.0

- Mods for your games: Claude can install, remove and restore them over Wi-Fi, once you approve on the console. Old mods are kept, and a dropped connection never leaves half a mod.
- It can also add cheats, a language setting or a plugin for one game. System titles, Luma's own files and firmware stay off limits.
- New licence: MIT with the Commons Clause. Use at work and in a business is fine, selling ClauDS isn't. 0.5.0 can be used under these terms too.
- A new README, with a tour of the app.
- Coming from 0.1.9 or older? Update by hand once: install the new `ClauDS.cia` over the old one, swap in the new bridge files and restart the bridge.

## 0.5.0

- Every connection now uses fresh one-time keys, so recorded traffic stays unreadable even if a console's key is stolen later.
- The pairing key is replaced after pairing and after every update. Both sides work out the new one, so it's never sent, and the old one stops working.
- Fixed: if the console's secure random generator wasn't available, pairing by six-digit code could have used guessable numbers. It's now refused.
- Press SELECT in the main list to change the key or unpair.
- New licence: free for everyone, never to be sold. Versions up to 0.4.0 stay under MIT.
- Camera noise and button timing are mixed into the console's random numbers.

## 0.4.0

- Start a new project from the console: pick **New session**, then **New project**, and type a name.

## 0.3.0

- One list instead of Home and Code. Everything you start is a Claude Code session. Chats you already had, or sent from claude.ai, are in the same list.
- Delete any of them with Y. Deleting a Code session keeps your project's files, and a copy of the conversation in `~/.clauds/deleted`.
- Updates show up by themselves within about a minute, without reopening the app.
- An update is only offered once GitHub's build and tests have passed for it.

## 0.2.0

- Updates come from GitHub. The bridge notices a new release while it's running, and asks in its window and on the console. Updating from the console updates both. Updating from the window updates the bridge, then the console offers its own.
- Type `u` in the bridge window to check for an update right away.

## 0.1.9

- Claude's desktop app can send your claude.ai chats to the Home tab: tell it "Send my recent chats to ClauDS".

## 0.1.8

- The console updates over Wi-Fi: when the bridge comes with a newer version, ClauDS offers it, installs it and starts again. No SD card needed.
- Installed apps show their names, not only their codes.
- An empty Home tab says what goes in it.

## 0.1.7

- Installing an app or saving a file shows how far it is, instead of looking frozen.
- Claude can see which apps are installed, so it won't suggest one you already have.
- Claude can read the console's internal storage, but never write to it. Each file read asks first.
- The bridge notices a claude.ai export while it's running: type `i` to bring it in. It also handles exports that come as several files, and says what to do if only a `manifest.json` arrived.

## 0.1.6

- Claude's voice is much louder. It was playing at half volume by mistake.
- After the first import, new claude.ai exports come in by themselves.

## 0.1.5

- All your Claude Code projects show up in the Code tab, not only ones you added by hand.
- claude.ai projects can be imported as well as chats, and new Home chats can go in one.
- The bridge finds a claude.ai export in Downloads and offers to bring it in.
- The lists hold up to 200 Home chats and 100 other Code sessions.
- Importing again doesn't bring back chats you deleted.

## 0.1.4

- Delete chats in the Home tab: select one and press Y.
- The HOME Menu name is now just ClauDS.

## 0.1.3

- Commands and file reads are summed up in one line. D-pad left opens them.
- The console's battery is shown at the top right.
- The working screen shows a summary and the current step.

## 0.1.2

- Fixed a pairing code that was too small for the console's camera to read.
- The scanner can zoom, and says when it can see a code.

## 0.1.1

- Fixed dropped connections and camera glitches on real consoles.
- ClauDS is now a HOME Menu app. The Homebrew Launcher version still works.
- The Mac script copes with broken Python installs.
- The pairing code stays in Terminal and no longer opens a browser page.

## 0.1.0

- First version.
