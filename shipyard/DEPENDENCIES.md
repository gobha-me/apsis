# Dependencies

- **nlohmann/json 3.11.3**, MIT: the vendored single header and license come
  from the [official project](https://github.com/nlohmann/json/tree/v3.11.3).
  `vendor/nlohmann/json.hpp` SHA-256:
  `9bea4c8066ef4a1c206b2be5a36302f8926f7fdc6087af5d20b417d0cf103ea6`.
  It supplies JSON parsing and serialization; duplicate keys, nesting limits,
  and nonfinite values are checked by the shipyard loader.
- **OpenSSL 3.x libcrypto**, Apache-2.0: a system build dependency used only
  for SHA-256 of the exact installed rules bytes. Locally built with 3.0.13.
  See the [official license](https://www.openssl.org/source/license.html).

There is no external schema runtime dependency. The core implements the bounded
JSON Schema vocabulary used by the bundled Draft 2020-12 schemas, with no remote
reference retrieval; the supported vocabulary is documented in `CONTRACT.md`.
Python `jsonschema` 4.25.1 was used in disposable session scratch to check schema
structure and data shapes; it is not a library or build dependency.

- **miniz 3.0.2**, MIT: pinned native RGBA PNG encoder and ZIP writer, from
  [the official 3.0.2 source](https://github.com/richgel999/miniz/tree/3.0.2),
  commit `293d4db1b7d0ffee9756d035b9ac6f7431ef8492`. About 385 KiB of upstream
  source plus license. Stdio and clocks are disabled; all writes are bounded
  memory callbacks. [The vendoring record](vendor/miniz/README.md) lists source
  hashes, the static export header, and the two fixed-DOS-date initializers.
  No other upstream logic is modified. OpenSSL SHA-256 also hashes render
  artifacts and the normalized rendered definition.
- **Apsis bitmap font 1**, BSD-3-Clause: the original 5-by-7 glyph table in
  `src/render_font.hpp` uses the repository license. It is compiled into the
  renderer and hashed in every manifest; no external font/assets are loaded.

- **utf8proc 2.12.0**, project MIT license plus Unicode-derived-data license:
  unchanged source from [the official release commit](https://github.com/JuliaStrings/utf8proc/tree/79cdd5ab40c79afa559f689ffc13b76812dee1ac),
  Unicode 18.0.0. The private static C library supplies extended UAX #29 grapheme
  boundaries for blueprint and default ship/station names only. It performs no
  normalization; generic JSON Schema, deck and note lengths remain scalar-based.
  The full upstream `vendor/utf8proc/LICENSE.md` preserves both licenses.
  SHA-256 of the vendored bytes:

  - `utf8proc.c`: `f38438eb986ba7eedad0f2e820a70fae1aaf05197364ba0381a5e84775099ef8`.
  - `utf8proc.h`: `08da85e820efaa3613500946c26b2dc427a07f76001ed7c16bc90f298b814c35`.
  - `utf8proc_data.c`: `b4911d4162d216afa612317a9b981851e15d672f4d93b25f3a1eb986f8c0aedb`.
  - `LICENSE.md`: `3b510150d34f248a221bb88e1d811238d6c6c18b51231822c42974c39bb07256`.

- **cpp-httplib 0.70.0**, MIT: header-only HTTP/1.1 transport for the standalone
  Linux adapter. The core library does not link it. Uses the built-in HTTP
  parser and bounded connection pool with no optional compression or TLS
  backends enabled. The [upstream release](https://github.com/yhirose/cpp-httplib/releases/tag/v0.70.0)
  pins commit `1f59c57662156cc07bd7638b68534d90b430dff1`.
  SHA-256 of the vendored files. The license omits the upstream trailing blank line.

  - `httplib.h`: `afeedaf2711c84793bfd09c9a20abf1b67747163f9b0be72f860e93de8ddba55`.
  - `LICENSE`: `f8c53951438545b8ed61176d9071bd1039e81502f9ec9590b85ccd5c71a08473`.
