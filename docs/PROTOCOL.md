# ClauDS link protocol

One TCP connection, port 4747 by default. Integers are big-endian. `||` joins bytes. `H` is SHA-256 and `M(k, x)` is HMAC-SHA256.

## Pairing by QR code

While pairing is open, the bridge shows `CLAUDS:<S>:<host>:<port>`, where `S` is 16 random bytes in upper-case hex. The console's permanent key is `H("qr" || S)`, taking `S` as text. The console then opens an ordinary session with it. The first session to succeed registers the key and closes pairing. The code travels by light, not over the network, so there's nothing for the person to compare.

## Pairing by comparing a code

The bridge accepts this only while pairing is open (3 minutes after you type `p`), one attempt at a time.

1. Console → bridge: `"CDP1" || H("commit" || Pc || Nc)`, where `Pc` is a fresh X25519 public key and `Nc` is 16 random bytes.
2. Bridge → console: `Pb || Nb`.
3. Console → bridge: `Pc || Nc`. The bridge checks it against the commitment.
4. Both show the first four bytes of `H("code" || T)` modulo 1,000,000, with `T = Pc || Nc || Pb || Nb`. The person checks that they match and says so on both sides.
5. With `Z = M(X25519 shared secret, "pair" || T)`, the console sends `M(Z, "console ok")` and the bridge answers `M(Z, "bridge ok")`.
6. The console's permanent key is `M(Z, "device key")`.

The commitment is what makes six digits enough: someone in the middle has to choose their keys before seeing the other side's, so they get one guess in a million per attempt.

## Session

`K` is the pairing key. `Ec` and `Eb` are X25519 public keys made for this connection and thrown away after it. Nonces are 16 bytes.

1. Console → bridge: `"CDS2" || Nc || Ec || H("id" || K)[0:8]`
2. Bridge → console: `Nb || Eb || M(S, "srv" || Nc || Nb)`
3. Console → bridge: `M(S, "cli" || Nc || Nb)`

`S = M(K, "v2" || X25519 shared secret || Nc || Ec || H("id" || K)[0:8] || Nb || Eb)`. An all-zero shared secret is refused.

Keys are `M(S, "c2s" || Nc || Nb)` and `M(S, "s2c" || Nc || Nb)`. Each splits into an encryption key `M(k, "enc")` and a tag key `M(k, "mac")`.

A frame is `length(4) || ciphertext || tag(16)`. The keystream is `M(enc, seq(8) || block(4))` for each 32-byte block, and the tag is the first 16 bytes of `M(mac, seq(8) || length(4) || ciphertext)`. `seq` counts frames from 0 in each direction, so a frame that is replayed, dropped or changed ends the connection. The plaintext is one type byte and then NUL-separated UTF-8 fields.

This gives forward secrecy: someone who records traffic and later steals `K` still can't read the recording.

**Before 0.5.0** the exchange was `"CDS1"`, without `Ec` and `Eb` and with `K` in place of `S`. The bridge still accepts it, so older apps can connect and update. A console tries it only if the bridge doesn't answer the new one, and never again once the new one has worked with that bridge.

## Changing the pairing key

`K` is replaced after pairing, and whenever the bridge or the app has been updated. The next key is `M(S, "next key")`. Both sides already have it, so it's never sent.

1. The bridge saves the next key beside the current one, accepts either, and sends an empty `R` frame.
2. The console writes the next key to its SD card, reads it back, and hangs up.
3. The console connects with the next key. Only then does the bridge delete the old one.

If anything stops partway, the key the console still has keeps working and the change is tried again at the next connection. A console that can't save answers `R` with `0` and carries on. A key set with `CLAUDS_KEY` is fixed and isn't changed.

The person can also ask for a change: the console sends `R` with `1`, and the steps above follow. To unpair, it sends `Z`. The bridge deletes the key, answers `Z` and hangs up, and the console deletes its copy.

This ends the use of an old key that leaked. It can't help if someone is using a stolen current key at the time: forget the console and pair it again.

## Random numbers

The bridge uses the operating system's secure generator. The console uses its own (`PS_GenerateRandomBytes`), XORed with a hash of camera noise from scanning and of button presses and their timing. That can only add to it. If the console's generator isn't available, pairing by comparing a code is refused, because that key would be guessable. None of this depends on the method being secret.

**Not provided:** protection from someone who controls your computer or has your SD card. The connection is protected between the console and your computer. From there, Claude Code talks to Anthropic over its own encrypted connection.

## Usage

The bridge sends `U` with a name, a percentage and a note for each limit on the person's Claude plan, up to four, such as `Session`, `34`, `Resets 22:50`. An empty frame clears them. It asks Claude Code (`get_usage` on its stream-json input), so ClauDS never handles the login and no model runs.

## Discovery

While no console is connected, the bridge broadcasts `"CDSB" || port(2) || pairing(1) || computer name` to UDP 4748 every two seconds. It's only a hint about where to connect, and proves nothing.

## Mods

Requests to change the SD card go bridge → console as `f` (ID, operation, path, reason, data), answered with `F` (ID, `1` or `0`, message or data). For mods the path is a 16-digit title ID, and the console refuses anything but an ordinary game or app.

1. `mods` carries the full list of files: size, tab, path within the game's folder, newline. The console checks every path, shows the game's name and the list, and asks.
2. `moddata` carries the files' contents, joined in that order, in pieces. The console collects them in its own folder and refuses anything beyond the list.
3. When the last byte arrives, the game's old folder moves to the backup folder and the new one takes its place. If the link drops, 30 seconds pass without data, or the person presses B, the collected files are deleted and the game's folder is untouched.

`modoff` moves a game's mods to the backup folder. `modback` swaps the newest backup in. Both ask first. `patching` reports whether Luma's game patching is on.

To make a mod, Claude needs the game's own files. `list` and `read` accept `game:/<title ID>/path`, or `update:/` for the game's update. `modtake` asks to copy several: its path is `game:/<title ID>` and its data has one file path on each line. Once approved, it answers with each file's size, then every `takedata` returns the next piece of their contents, joined in that order.

The console's file service refuses one app another's RomFS (`0xD9004676`), whatever permissions it has. ClauDS uses Luma3DS's `svcControlService` to share that service's connection to the security processor (`PxiFS0`). That connection could do much more, so `main.c` opens only a title's contents and the RomFS inside, both with the read flag alone, and has no call that writes over it.
