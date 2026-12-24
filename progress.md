# Progress

Planned features, in order. See `refs/mozc` for how mozc implements them.

- [x] **1. Uppercase Latin input and number conversion**
  - Typing an uppercase letter switches to temporary alphanumeric input.
  - Convert numbers as a whole: `nijuusan` should offer `二十三` and `23`.
  - Take the number into account when converting counters: `123en` should
    become `１２３円`.
- [x] **2. Password field handling**
  - Pass keys through in password fields, and do not record history in fields
    with sensitive data.
- [x] **3. History**
  - Save `reading → surface` choices in `~/.local/state/wayjp/history.tsv`, and
    move previous picks to the top of the candidates.
  - Choices are per segment including particles, so picking `橋を` does not
    affect `はしが`.
- [x] **4. User dictionary**
  - Load `word <reading> <surface>` lines from `~/.config/wayjp/config` at
    startup, and add them to the lattice in `viterbi()` as nouns.
- [x] **5. Symbols, emoji and single kanji**
  - Compile mozc's tables into the dictionary with `mkdict`, so that e.g.
    `yajirusi` offers `→`.
- [x] **6. Suggestions**
  - Show candidates while typing, using prefix search over the dictionary and
    history, and the conversion of what is typed so far.
  - Suggest all conversions committed before, including whole phrases. They are
    saved in `commits.tsv`, apart from `history.tsv`, so that they do not
    reorder candidates.
  - Tab or Down selects from them, and Shift+Enter commits the first one.

## Later

Other gaps compared to fcitx5/mozc, in no particular order.

Conversion:

- [x] Date and time candidates, e.g. for `kyou` and `ima`
- [x] Persistent katakana and alphanumeric modes
  - Hiragana/Katakana key: hiragana, or katakana with Shift.
  - Muhenkan before typing: cycles through hiragana, katakana and halfwidth
    katakana.
  - Eisu (Caps Lock), or Shift+Muhenkan before typing: toggles the alphanumeric
    mode, where Space inserts a space and Henkan converts.
- [x] Addresses for postcodes, e.g. `100-0001`
- [x] Collocation rules for ranking. mozc's public data only has 40 phrases,
      so they rarely apply.
- [x] N-best paths for candidates
- [x] Reconversion of the selected text, using `handle_surrounding_text()`
  - Henkan before typing converts the selection, and canceling restores it.
- [x] Use the text before the cursor as context for conversion

UI:

- [x] HiDPI scaling of the popup
- [x] Font of the popup, set by e.g. `font Sans 12` in `~/.config/wayjp/config`
- [x] Key bindings, set by e.g. `bind conversion Ctrl+j convert-next` in
      `~/.config/wayjp/config`
- [x] Tray icon
  - Shows the input mode, and clicking it turns the IME on or off.

## Not planned

- Calculator
- Word usage notes
- Settings GUI
- input-method-unstable-v2
- Mouse selection of candidates
