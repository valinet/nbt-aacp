# Localization

The plug-in's iDrive texts follow the language chosen in iDrive. How that works, and how to add a language.

## How the menus follow iDrive's language

The menu, settings and status texts are in a **TextDB**, as BMW's own apps have them. Each text has a number;
`src/idrive/make_aa_entry_resources.py` writes `NbtAndroidAuto_ALL_Texts.zip`, a `.txt` per language whose first line,
`100000=<tag>`, names it. HmiMain3D loads the file of the language chosen in iDrive (`TextDBFile` in
`NbtAndroidAuto.manifest`), so the menus change language with no code in the plug-in.

- Texts the plug-in switches (status lines, the rows that show a choice, page titles) have fixed ids, in `ENGLISH` and
  `GERMAN`, used by `textIdModel`s in `NbtAndroidAuto.xml` and by `aa_entry_plugin.cpp`.
- Checkboxes and selection options have their text only in the XML (`text=`; their model is the tick). The builder gives
  each such text an id at build time (`ENGLISH`'s if it has the same text, else from `STATIC_FIRST` = 1000) and its row a
  `textModel`. The source XML stays as it is; the web page reads its `text=` as before.

Any id a language lacks is English.

## Adding a language to the menus

In `make_aa_entry_resources.py`, as `PORTUGUESE`:

1. A dictionary from the English text to yours, for `ENGLISH`'s texts and the XML's rows alike (as the web page's
   `src/remote/lang/<tag>/*.json`). A text left out, or changed in English later, stays English.
2. From it the ids (`PORTUGUESE_IDS`), and your language in the loops that build the forwarded buttons', DPI and gain rows
   and the padded lines.
3. Its HMI tag in `languages`, e.g. `'fr-FR': FRENCH_IDS`.

Rows are at most 45 characters, the status lines (ids 2..9) 25. Accents work (UTF-8, seen in the car with `pt`).

## The iDrive language for the rest of the plug-in

Other parts (the web page) need the language too. The plug-in subscribes to the CDS property **`vehicle.language`**
(id 83) and writes `/fs/ram3/nbt-aa-language` as `<tag> <number>`, again at every change in iDrive. The number to tag map
is `src/idrive/lang_map.hpp` (BimmerGestalt's AAIdrive values): European Portuguese 17 is `pt-PT`, Brazilian 24 `pt-BR`.
Without a `language` number in the value (some CDS properties answer `{"error":400}` on some units) nothing is written
and the readers keep their default; the menus follow iDrive anyway.

## Tests

- `g++ -Wall -Wextra -Isrc/idrive src/idrive/test_lang_map_host.cpp -o /tmp/tlm && /tmp/tlm`: the number to tag map.
- `python3 -I src/idrive/test_aa_texts_host.py`: every language has every id, the XML rows' ids, Portuguese complete and
  short.
