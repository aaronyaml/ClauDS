# Contributing

Updates are tested on a New 2DS XL, so bug reports from other 3DS and 2DS models are the most useful thing right now. Say which console you have.

For code:

1. Open an issue first if it's a big change.
2. Run `python tests/test_link.py`. It needs `gcc`.
3. Build with `make -C 3ds`. GitHub also does this for every pull request.
4. If you changed a screen, add a picture of it.

Some things stay as they are:

- **The console always asks** before anything is written to, installed on or deleted from the SD card. Claude's side must never be able to skip that.
- **Only the SD card is ever written.** No firmware, system titles or boot files. In `/luma`, only one ordinary game's own mod files. Internal storage is read-only.
- **No mode that skips every permission.**
- **Everyone uses their own Claude sign-in.** No sharing one plan between people.
- **Keep it light.** The app has little memory to work with, and the bridge should run on plain Python.

Making a release (running bridges offer it to people within a few minutes):

1. Raise `VERSION` in `bridge/clauds_bridge.py` and `3ds/source/app.c`, and raise both `BUILD` in `app.c` and `RemasterVersion` in `3ds/app.rsf` by one. 63 is the most `RemasterVersion` can hold.
2. Build `ClauDS.cia` and `ClauDS.3dsx`, put the `.cia` in `bridge/`, and run the tests.
3. Pack the bridge: `cd bridge && zip ../build/ClauDS-bridge.zip clauds_bridge.py qrcodegen.py start-mac.command ClauDS.cia`
4. Push, then make a **draft** release tagged `v` plus the version, with those three files. Publish it once all of them are uploaded. Bridges hold it back until the `app` and `tests` jobs have passed for that commit, and never offer it if they fail. If you rename those jobs, bridges already out there stop updating.

By contributing, you agree that your work is released under the same [licence](LICENSE) as the rest of ClauDS: MIT with the Commons Clause, so anyone can use it, at work too, and nobody can sell it.
