# Reading text formats: `std::text::scan`

Programs keep data in small text files a person can edit: settings, descriptions of things, files of tools. `std::text::scan` has what a reader of such a format needs, in three layers that can be used alone.

| Layer | Use | For |
|---|---|---|
| The scanner | `std::text::scanner` | Any format: it walks a text token by token |
| Values | `std::text::value` | What files write after a `=`: a number, a tuple, a word, a quoted text |
| Blocks | `std::text::read_blocks`, `write_blocks` | The format `word "label" { key = value; }`, read whole |

`import std;` is enough; the module loads when a file names one of its types or functions.

## Rules

### Problems: `std::text::problem`
Every reader fails with a `std::text::problem`: the `line` (from 1; 0 when it is about the whole text) and a `message`. It prints as `line 12: expected ';'`. `std::text::problem::at(line, message)` makes one.

### The scanner: `std::text::scanner`
```edax
mut std::text::scanner s = std::text::scanner::over(text);
std::str kind = s.expect_word("a kind")?;
s.expect('{', "'{'")?;
while (!s.take('}')) {
    std::str key = s.expect_word("a setting's name")?;
    s.expect('=', "'='")?;
    std::text::value v = s.value()?;
    s.expect(';', "';'")?;
}
```
- **A view over the text:** the scanner holds the text (`text`), the byte it is at (`at`) and the line (`line`). A reader may move them itself.
- **Blanks and comments are skipped** before everything a method looks for: spaces, line ends, `//` to the line's end, `/*` to `*/`. The line is counted on the way.
- **`peek()`** is the next byte, `at_end()` whether only blanks are left.
- **`take(c)`** takes the character `c` when it is next; **`expect(c, what)`** takes it or fails with `expected <what>`.
- **`word()`** is a name (a letter or `_`, then letters, digits and `_`), none when something else is next; **`expect_word(what)`** fails then.
- **`number()`** reads digits with an optional sign, fraction and exponent as an `f64`.
- **`quoted()`** reads a quoted text on one line and resolves the escapes `\"`, `\\` and `\n`.
- **`value()`** reads a `std::text::value`: `number(f64)`, `tuple(darray<f64>)` for `(1, 2, 3)`, `word(string)` or `text(string)`.
- **`rest_of_block(open, close)`** returns everything up to the `close` that ends a block whose `open` was already taken, as written: nested pairs are counted, quoted texts and comments are passed over. For formats that hold code or another format inside a block.
- **`problem_here(message)`** is a problem at the scanner's line.

### Blocks
```
// Steer and drive the boat
input_action "Drive" {
    value = axis2;
    scale = (1, 0.5);
    description = "Steer and drive";
}
```
- **`read_blocks(text)`** returns the blocks in order. A `block` has its `word`, its `label` (quoted, a bare name, or empty), its `line` and its `entries`.
- **An `entry`** is a `key`, the `value` as written (trimmed, quotes kept) and the key's `line`. A value runs to the `;` outside quotes and parentheses, so it may span lines. `unquoted` or a scanner over the value reads it.
- **`block.find(key)`** is the value as written; **`block.text_of(key, fallback)`** the value without quotes.
- **`write_blocks(blocks)`** writes what `read_blocks` reads: a label that isn't a name is quoted, the entries stand one per line.

### Lines
For formats that go line by line:

| Function | Result |
|---|---|
| `uncommented(line)` | The line without a `//` comment at its end (a `//` inside quotes stays) |
| `quoted(text)` | The text in quotes, with `\"`, `\\` and `\n` escaped |
| `unquoted(text)` | What a quoted text says; a text without quotes as it is, trimmed |
| `words(line)` | The words of a line: a parenthesis and a quoted text are one word each |
| `is_word_start(b)`, `is_word_byte(b)`, `is_number_start(b)` | What a name or a number is made of |

## Rationale
- **A scanner, not a grammar:** the formats differ in what a block means, not in how a word, a number or a comment looks. Sharing the tokens removes the copies; each reader keeps the few lines that are its own.
- **Lines in every problem:** a person edits these files. "Line 12" is what lets them fix a file without the program.
- **Values as written in blocks:** an entry's meaning depends on its key, which only the reader knows. It reads the value with `unquoted`, `parse` or a scanner of its own.
