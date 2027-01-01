# Localization

The texts of the game are the business of one module, `src/xrLocalization`: it finds the languages, reads their texts, answers a
name with a text and knows what differs between languages. No other code, script or tool names a language
(`tools/check/texts.py` holds that).

## A language is a folder

`configs\text\<folder>\` with any number of `*.xml` files is a language. `<folder>` is its identifier (`rus`, `eng`, `pol`): the value
of `g_language`, and the name a module uses for its own texts in the same language. Its description is `language.ltx` in that
folder:

```ini
[language]
name       = Русский
code       = ru
code_page  = 1251
base       = eng
```

| Key | Meaning | Without the key, or without the file |
|---|---|---|
| `name` | how the options call it, in the language itself | the string `ui_mm_localization_<folder>`, else the folder |
| `code` | the code of the language (BCP 47): the narrator, the news of an update | known for the folders the translations of the series have used, else `en` |
| `code_page` | what its texts are in the game: `1250`, `1251`, `1252` or `utf-8` | known for the same folders, else what its files say they are in, else `1251` |
| `base` | the language whose text stands where this one has none | known for the same folders, else `eng` |
| `font_prefix` | the suffix of the font textures of old mods | by the code page |
| `font` | with `utf-8` only: `gamedata\fonts\<font>.ttf` for the letters the game's faces lack ([`FONTS.md`](FONTS.md)) | the face of `[any_letter]` |
| `keyboard` | the letters of the keyboard on the screen, small ones: up to 4 rows of up to 12, with spaces between the rows | that of its base |

The file is text in UTF-8. What is wrong in it is said in the log and the rest of it counts. Every `*.xml` says its own encoding
in its first line, UTF-8 included, and is converted to the code page of the language as it is read, so a translator writes in the
editor at hand. A character the page lacks becomes the nearest sign or `?`, and the log names it with its string.

**To add a language**: copy `text\eng` under a new name, translate the texts, write the lines above. Nothing else names a
language: not the program, not the options, not a script. A half of the texts is enough to begin with: what is missing is shown in
the base language, and the console command `text_missing` writes the list of it to the log, by the files of the other languages.
`1250`, `1251` and `1252` are drawn with the game's own faces; any other alphabet takes `code_page = utf-8`. It is written from left
to right, letter by letter: scripts that join their letters or run the other way are not shaped.

A module adds a language the same way, in its own `gamedata\configs\text\<folder>`, and several modules may each bring a part of it.

**A missing text** is that of the base, then of the base's own base, then of the two languages of the game itself, then of any other
language that has it. A text the page has no letters for is passed over: a Polish player is shown the name rather than question
marks.

**The options offer** a language with a description, and a folder without one that holds at least half as many files as the fullest:
a few strings of a mod are no translation of the game. Their row shows and changes `g_language`, which owns the choice;
`localization.ltx` is written after it for whoever reads that. `g_language` takes every folder. `text\map_desc` is none, nor is a folder with
nothing but the engine's own `grizzly.xml`.

## What was there before works

`localization.ltx [string_table] language` and `font_prefix`, a folder without `language.ltx`, the order in which the texts of the
game, of mods and of modules override each other, `game.translate_string`, `$$ACTION_<name>$$` in a text: all of it is as it was.
`font_prefix` of `localization.ltx` is stronger than the description of the language it stands beside, and `_cent` and `_west` in it
name the code page too.

## For scripts

| Function | Answer |
|---|---|
| `game.language_order()` | the folders of the languages in the order a text is asked for, the one in use first |
| `game.languages()` | what the options offer: a list of `{ id = folder, title = name }` |
| `game.text_from_utf8(text)` | the text as the game writes it, in the code page of the language; one that is no UTF-8 stays |
| `game.text_to_utf8(text)` | the same back |

A text by languages in an asset, `{ rus = "...", eng = "..." }`, is taken by `game.language_order()` everywhere. One string in place
of the table is a text in every language.

## In the program

`StringTable()` answers as before. What a language is - its folder, name, code, code page and base - is `Localization::current()`,
and of any other language `Localization::language(folder)`; `Localization::languages()` lists them, `Localization::order()` is the order
of asking. `TextPage()` of `xrCore/Text/CodePage.h` is the code page of the texts now: who cuts, counts or changes letters goes by its
functions of characters, because a character of a language in UTF-8 is several bytes. The folders the game knows without a
description stand in `configs\engine\languages.ltx`; the two keyboards of its own languages are in `Languages.cpp`.

| Part | Duty |
|---|---|
| `Languages` | the folders, their descriptions, the one in use |
| `TextFiles` | the files of a folder, their order and encodings |
| `TextMarks`, `TextSigns.h` | the keys a text names; the engine gives the ids of the actions |
| `TableCache` | the merged table in `appdata\string-table-<folder>.cache` |
| `StringTable` | the table itself |
