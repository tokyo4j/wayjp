# wayjp

A simple Japanese input method for Wayland, written in C.

It runs as a single process without an input method framework such as fcitx5 or
IBus. The conversion engine is its own, and uses the dictionary data of
[mozc](https://github.com/google/mozc), which is embedded in the executable.

## Features

- Romaji input with conversion by segments
- Suggestions while typing, from the dictionary and previously committed text
- Learning of the picked candidates
- Conversion of numbers, dates, symbols, emoji and postcodes
- Reconversion of the selected text
- User dictionary
- Tray icon that shows the input mode

See [progress.md](progress.md) for details and what is not planned.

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
the tray icon. The key bindings are a subset of those of MS-IME:

| Key | While typing | While converting |
| --- | --- | --- |
| Space | Convert | Next candidate |
| Enter | Commit | Commit |
| Escape | Cancel | Back to typing |
| Tab, Down | Select a suggestion | Next candidate |
| Shift+Enter | Commit the first suggestion | |
| 1-9 | | Pick from the shown candidates |
| Left, Right | Move the cursor | Move to another segment |
| Shift+Left, Shift+Right | Move the cursor | Resize the segment |
| F6, F7, F8 | To hiragana, katakana, halfwidth katakana | Same |
| F9, F10 | To fullwidth, halfwidth alphanumeric | Same |

When nothing is typed:

| Key | Action |
| --- | --- |
| Henkan | Reconvert the selected text |
| Muhenkan | Cycle through hiragana, katakana and halfwidth katakana |
| Eisu (Caps Lock), Shift+Muhenkan | Toggle the alphanumeric mode |

See `default_bindings` in [src/keymap.c](src/keymap.c) for all of them, and
[Key bindings](#key-bindings) to change them.

## Configuration

`~/.config/wayjp/config` is loaded at startup. It sets the font of the popup, the
user dictionary and key bindings. Start from
[data/config.example](data/config.example), which is also installed in
`/usr/share/doc/wayjp/` or `/usr/local/share/doc/wayjp/`:

```sh
mkdir -p ~/.config/wayjp
cp -i data/config.example ~/.config/wayjp/config
```

The history is saved in `~/.local/state/wayjp/` as plain text: `history.tsv` has
the picked candidates, and `commits.tsv` has the committed conversions. Nothing
is recorded in password fields or those marked as sensitive.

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

Commands are available only in some of the states:

| States | Commands |
| --- | --- |
| All | `none`, `ime-on`, `ime-off`, `mode-hiragana`, `mode-katakana`, `switch-kana-mode`, `toggle-alphanumeric` |
| `precomposition` | `insert-space`, `insert-half-space`, `reconvert` |
| `composition`, `suggestion` | `backspace`, `delete`, `move-left`, `move-right`, `move-beginning`, `move-end`, `convert`, `convert-or-space` |
| `suggestion` | `select-suggestion`, `commit-first-suggestion` |
| `composition`, `suggestion`, `conversion` | `commit`, `cancel`, `to-hiragana`, `to-katakana`, `to-halfwidth`, `to-full-alphanumeric`, `to-half-alphanumeric` |
| `conversion` | `convert-next`, `convert-prev`, `next-page`, `prev-page`, `focus-left`, `focus-right`, `focus-first`, `focus-last`, `shrink-segment`, `expand-segment`, `commit-first-segment`, `cancel-conversion` |

## Development

`build/convert` runs the engine without Wayland, and prints the suggestions and
candidates for each line of romaji:

```sh
echo watashihanihongowonyuuryokushimasu | build/convert
```

`tools/fetch-mozc-data.sh` updates the dictionary data in `data/mozc/`, and
`tools/fetch-postcodes.sh` updates the addresses in `data/postcode.tsv`.

## License

[MIT](LICENSE). The data in `data/mozc/` is under
[its own licenses](data/mozc/LICENSE). `data/postcode.tsv` is generated from the
[data of Japan Post](https://www.post.japanpost.jp/zipcode/download.html), on
which it does not claim copyright.
