# wayjp

A small Japanese input method for Wayland, written in C.

wayjp is mostly a reimplementation of [mozc](https://github.com/google/mozc) and
the parts of [fcitx5](https://github.com/fcitx/fcitx5) needed to use it on
Wayland, in a single process and several thousand lines of code:

- From mozc: the conversion algorithm, the dictionary data, the romaji table and
  the key bindings, which are a subset of its MS-IME ones.
- From fcitx5: the role of the input method framework, i.e. talking to the
  compositor, showing the candidates and the tray icon.

It aims to be simple rather than complete. If you need other languages, X11, a
settings GUI or the rest of mozc's features, use fcitx5 with mozc instead.

## Features

- Romaji input with conversion by segments
- Suggestions while typing, from the dictionary and previously committed text
- Learning of the picked candidates
- Reconversion of the selected text
- Hiragana, katakana, halfwidth katakana and alphanumeric modes
- User dictionary and configurable key bindings
- Tray icon that shows the input mode, and turns the IME on or off when clicked
- Conversion of numbers, dates, symbols, emoji, emoticons and postcodes

For example:

| Typed | Candidates include |
| --- | --- |
| `nijuusan` | 二十三, 23 |
| `123en` | １２３円 |
| `3.14` | ３．１４ |
| `3` | ３, 三, Ⅲ, ③ |
| `12345` | １２３４５, 12,345, 1万2345, 0x3039 |
| `kyou` | 今日, and today's date in several formats |
| `1225` | １２２５, and 12/25, 12:25, 12月25日 |
| `shouwa50nen` | 昭和５０年, 1975年 |
| `1989nen` | １９８９年, 平成元年, 昭和64年 |
| `yajirusi` | 矢印, →, ← |
| `nikoniko` | ニコニコ, 😊, ＼(^o^)／ |
| `arigatou` | ありがとう, 🙏 |
| `100-0001` | 東京都千代田区千代田 |

## Requirements

The compositor must support `input-method-unstable-v1`, `viewporter` and
`fractional-scale-v1`. KWin (KDE Plasma) is the main target. Compositors with
only `input-method-unstable-v2` are not supported.

## Installation

On Arch Linux, the package is built from the committed `HEAD`:

```sh
cd archlinux
makepkg -si
```

Otherwise, install meson, wayland-protocols, and the development files of
wayland, libxkbcommon, cairo, pango and libsystemd, and run:

```sh
meson setup build
meson compile -C build
sudo meson install -C build
```

Then on KDE Plasma, select wayjp in the Virtual Keyboard page of System
Settings. KWin starts it automatically.

## Usage

The IME is off at first. Turn it on with Zenkaku/Hankaku, Alt+\` or a click on
the tray icon. The main keys are:

| Key | While typing | While converting |
| --- | --- | --- |
| Space | Convert | Next candidate |
| Enter | Commit | Commit |
| Escape | Cancel | Back to typing |
| Tab | Select a suggestion, or convert if none | Next candidate |
| Down | Select a suggestion | Next candidate |
| Ctrl+Space, Ctrl+Shift+Space | Insert a halfwidth, fullwidth space | Commit and insert it |
| Shift+Enter | Commit the first suggestion | |
| Page Down, Page Up | | Next or previous column of candidates |
| 1-9 | | Pick from the numbered candidates |
| Left, Right | Move the cursor | Move to another segment, or another column if multiple ones are shown |
| Ctrl+Left, Ctrl+Right | Move to the beginning or end | Move to another segment |
| Shift+Left, Shift+Right | Move the cursor | Resize the segment |
| Muhenkan | To katakana | Cycle through hiragana, katakana and halfwidth katakana |
| F6, F7, F8 | To hiragana, katakana, halfwidth katakana | Same |
| F9, F10 | To fullwidth, halfwidth alphanumeric | Same |

The popup shows a single column of candidates at first, and is enlarged to multiple
columns when the selection goes beyond it.

When nothing is typed:

| Key | Action |
| --- | --- |
| Space | Insert a space as wide as the characters of the mode |
| Shift+Space | Insert a space of the other width |
| Ctrl+Shift+Space | Insert a fullwidth space |
| Henkan | Reconvert the selected text |
| Muhenkan | Cycle through the hiragana, katakana and halfwidth katakana modes |
| Eisu (Caps Lock), Shift+Muhenkan | Toggle the alphanumeric mode |

See `default_bindings` in [src/keymap.c](src/keymap.c) for all of them, and
[Key bindings](#key-bindings) to change them.

## Configuration

`~/.config/wayjp/config` sets the font of the popup, the user dictionary, formats
of dates and key bindings. It is loaded at startup, so restart wayjp to apply changes. Start from
[data/config.example](data/config.example), which is also installed in
`/usr/share/doc/wayjp/` or `/usr/local/share/doc/wayjp/`:

```sh
mkdir -p ~/.config/wayjp
cp -i data/config.example ~/.config/wayjp/config
```

### History

The history is saved in `~/.local/state/wayjp/` as plain text: `history.tsv` has
the picked candidates, and `commits.tsv` has the committed conversions. Nothing
is recorded in password fields or those marked as sensitive. To forget
everything, stop wayjp and delete the files.

### Key bindings

`bind <states> <key> <command>` lines are added to the default bindings, and
later ones take precedence. The command `none` removes a binding.

A key is an XKB keysym name, as shown by `xkbcli interactive-wayland`, optionally
after `Shift+`, `Ctrl+` and `Alt+`. Keys other than letters and Tab have to be written
as the symbol typed with Shift, e.g. `Shift+exclam`. Modifiers cannot be bound by
themselves.

The states are separated by commas:

| State | |
| --- | --- |
| `off` | The IME is off |
| `precomposition` | Nothing is typed |
| `composition` | While typing |
| `suggestion` | While typing with suggestions shown. Keys not bound here work as in `composition` |
| `conversion` | While converting |
| `multi-column` | While converting with multiple columns of candidates shown. Keys not bound here work as in `conversion` |

Commands are available only in some of the states:

| States | Commands |
| --- | --- |
| All | `none`, `ime-on`, `ime-off`, `mode-hiragana`, `mode-katakana`, `switch-kana-mode`, `toggle-alphanumeric` |
| All but `off` | `insert-space`, `insert-alternate-space`, `insert-full-space`, `insert-half-space` |
| `precomposition` | `reconvert` |
| `composition`, `suggestion` | `backspace`, `delete`, `move-left`, `move-right`, `move-beginning`, `move-end`, `convert`, `convert-or-space` |
| `suggestion` | `select-suggestion`, `commit-first-suggestion` |
| `composition`, `suggestion`, `conversion`, `multi-column` | `commit`, `cancel`, `switch-kana-type`, `to-hiragana`, `to-katakana`, `to-halfwidth`, `to-full-alphanumeric`, `to-half-alphanumeric` |
| `conversion`, `multi-column` | `convert-next`, `convert-prev`, `next-column`, `prev-column`, `focus-left`, `focus-right`, `focus-first`, `focus-last`, `shrink-segment`, `expand-segment`, `commit-first-segment`, `cancel-conversion` |

## Development

`build/convert` runs the engine without Wayland, and prints the suggestions and
candidates for each line of romaji:

```sh
echo watashihanihongowonyuuryokushimasu | build/convert
```

`tools/fetch-mozc-data.sh` updates the dictionary data in `data/mozc/`, and
`tools/fetch-postcodes.sh` updates the addresses in `data/postcode.tsv`.

## License

[MIT](LICENSE), except for what comes from mozc: the data in `data/mozc/`, and the
tables in `src/` marked as such. They are under
[their own licenses](data/mozc/LICENSE).

`data/postcode.tsv` is generated from the [data of Japan Post](https://www.post.japanpost.jp/zipcode/download.html),
on which it does not claim copyright.
