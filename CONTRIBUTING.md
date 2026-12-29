# Contributing

Bug reports from real consoles are the most useful thing right now, because most testing so far has been in an emulator. Say which console you have.

For code:

1. Open an issue first if it's a big change.
2. Run `python tests/test_link.py`. It needs `gcc`.
3. Build with `make -C 3ds`. GitHub also does this for every pull request.
4. If you changed a screen, add a picture of it.

Some things stay as they are:

- **The console always asks** before anything is written to, installed on or deleted from the SD card. Claude's side must never be able to skip that.
- **Only the SD card is ever written.** No firmware or Luma files. Internal storage is read-only.
- **No mode that skips every permission.**
- **Everyone uses their own Claude sign-in.** No sharing one plan between people.
- **Keep it light.** The app has little memory to work with, and the bridge should run on plain Python.

By contributing, you agree that your work is released under the [MIT licence](LICENSE).
