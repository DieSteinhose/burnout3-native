# Third-party source

| Folder | What | Licence | Used by |
|---|---|---|---|
| `monocypher-4.0.3/` | Monocypher 4.0.3 (Loup Vaillant and contributors), from the official tarball `monocypher-4.0.3.tar.gz` (monocypher.org), unmodified: `src/monocypher.c` / `.h` and `src/optional/monocypher-ed25519.c` / `.h` (here side by side, so the `.c` files find their headers without an include path), `LICENCE.md`, `AUTHORS.md`, `README.md` | CC0 or BSD 2-clause, either: `monocypher-4.0.3/LICENCE.md` | `src/b3launcher/sign.cpp` (compiled in that unit as C++): online play's ChaCha20-Poly1305, BLAKE2b, X25519 and Ed25519 (src/native/link_key.h, online_auth, game_seal, the player key) and the one-click update's signature check |
| `lua-5.4.9/` | Lua 5.4.9, from the official source tarball `lua-5.4.9.tar.gz` (Lua.org, PUC-Rio), unmodified: `src/`, `README`, `doc/readme.html` (the manual and the man pages are left out) | MIT: `lua-5.4.9/LICENSE.txt` (the notice at the end of `src/lua.h`) | native_play's script mods (`src/native/script_mods.h`, [docs/modding/lua-reference.md](../../docs/modding/lua-reference.md)), compiled as C++ in one unit (`src/native/script_lua.cpp`) |

`lua-5.4.9.tar.gz.sha256` holds the SHA-256 of the tarball the source was taken from, as Lua's download page publishes
it (read 2026-11-12 from the PUC-Rio host of the Lua site, `www.tecgraf.puc-rio.br/lua/ftp/`, the same page as
`www.lua.org/ftp/`; Debian's `lua5.4_5.4.9-2.dsc` gives the same value for its `lua5.4_5.4.9.orig.tar.gz`). To check
the folder against a fresh download:

`monocypher-4.0.3.tar.gz.sha512` holds the SHA-512 of the Monocypher tarball as monocypher.org/download publishes it
(read 2026-12-13; its BLAKE2b sum was checked too, and the GitHub release's asset of the same name is byte-identical).
Monocypher's own test suite (`tests/test.c`) passed on the tarball before it was taken.

```sh
sha512sum -c monocypher-4.0.3.tar.gz.sha512 # beside the downloaded monocypher-4.0.3.tar.gz
tar -xzf monocypher-4.0.3.tar.gz && for f in src/monocypher.c src/monocypher.h src/optional/monocypher-ed25519.c src/optional/monocypher-ed25519.h; do
    cmp monocypher-4.0.3/$f <this repo>/src/third_party/monocypher-4.0.3/$(basename $f); done
sha256sum -c lua-5.4.9.tar.gz.sha256        # beside the downloaded lua-5.4.9.tar.gz
tar -xzf lua-5.4.9.tar.gz && diff -r lua-5.4.9/src <this repo>/src/third_party/lua-5.4.9/src
```
