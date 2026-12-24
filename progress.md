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
  - Load `reading → surface` lines from `~/.config/wayjp/dictionary.tsv` at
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

- [ ] Date and time candidates, e.g. for `kyou` and `ima`
- [ ] Persistent katakana and alphanumeric modes
- [ ] Collocation rules for ranking
- [ ] N-best paths for candidates. Currently they only replace the first word
      of a segment or the whole segment.
- [ ] Reconversion of the selected text, using `handle_surrounding_text()`
- [ ] Use the text before the cursor as context for conversion

UI:

- [ ] HiDPI scaling of the popup
- [ ] Mouse selection of candidates
- [ ] Tray icon

Configuration (keep it minimal):

- [ ] Keymap
- [ ] Romaji table
- [ ] Kana input
- [ ] Font
- [ ] Punctuation style

## Not planned

- Calculator
- Postcodes
- Word usage notes
- Settings GUI
- input-method-unstable-v2
