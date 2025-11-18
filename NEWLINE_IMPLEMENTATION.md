# Newline Word Node Implementation

## Summary of Changes

### 1. Data Structure Updates (`common/common.h`)
- Added `is_newline` flag to `WordNode` structure to identify special newline nodes
- Newline nodes store literal `"\\n"` string but are marked with `is_newline = 1`

### 2. Core Functions Updated (`common/common_utils.c`)

#### `create_word_node()`
- Initializes `is_newline = 0` for regular word nodes

#### `create_newline_node()` (NEW)
- Creates a special newline word node with:
  - `word` = `"\\n"`
  - `is_newline = 1`
  - `trailing_spaces = 0` (by default)

#### `is_newline_node()` (NEW)
- Helper function to check if a node is a newline node
- Returns `node->is_newline`

#### `parse_string_to_file_content()`
- **MAJOR CHANGE**: Detects literal `\n` sequences (backslash followed by 'n') in input
- When `\n` is found:
  1. Saves any accumulated word with `trailing_spaces = 0`
  2. Creates a special newline node using `create_newline_node()`
  3. Manually adds newline node to sentence WITHOUT incrementing `word_count`
  4. Sets appropriate `trailing_spaces` based on context

#### `sentence_to_string()`
- **MAJOR CHANGE**: When reconstructing string from sentence:
  - Regular words: copied as-is
  - Newline nodes: converted to actual `'\n'` character (not literal `\n`)
  - Trailing spaces preserved for all nodes

#### `count_words_in_file_content()`
- **MAJOR CHANGE**: Iterates through all word nodes
- Excludes newline nodes from word count (`if (!current_word->is_newline)`)
- Only counts actual words

#### `get_word_at_index()`
- **MAJOR CHANGE**: When accessing word by index:
  - Skips newline nodes during counting
  - Index 0 refers to first non-newline word
  - Returns NULL if index out of range

#### `count_non_delimiter_words()`
- Updated to skip both delimiter nodes AND newline nodes
- Used for WRITE command validation

### 3. Storage Server Updates (`storage_server/ss_utils.c`)

#### `print_file_structure()`
- Added `(NEWLINE)` marker when printing newline nodes
- Helps with debugging to visualize file structure

## How It Works

### Example 1: `line1\nline2!`

**Input Processing:**
```
Input string: "line1\nline2!"
```

**Parsing Result:**
```
Sentence 0:
  - WordNode: word="line1", is_newline=0, trailing_spaces=0
  - WordNode: word="\\n", is_newline=1, trailing_spaces=0
  - WordNode: word="line2", is_newline=0, trailing_spaces=0
  - WordNode: word="!", is_newline=0, trailing_spaces=0 (delimiter)
```

**Output (READ):**
```
line1
line2!
```

**Linked List Structure:**
```
"line1" (trailing_spaces=0) -> "\\n" (NEWLINE, trailing_spaces=0) -> 
"line2" (trailing_spaces=0) -> "!" (DELIMITER)
```

### Example 2: `line1\n line2` (space after newline)

**Input Processing:**
```
Input string: "line1\n line2"
```

**Parsing Result:**
```
Sentence 0:
  - WordNode: word="line1", is_newline=0, trailing_spaces=0
  - WordNode: word="\\n", is_newline=1, trailing_spaces=1  // Space after \n
  - WordNode: word="line2", is_newline=0, trailing_spaces=0
```

**Output (READ):**
```
line1
 line2
```

## Trailing Spaces Logic

### Case 1: `word\nword`
- Previous word: `trailing_spaces = 0` (no space before \n)
- Newline node: `trailing_spaces = 0` (no space after \n)

### Case 2: `word\n word`
- Previous word: `trailing_spaces = 0` (no space before \n)
- Newline node: `trailing_spaces = 1` (space after \n)

### Case 3: `word \nword`
- Previous word: `trailing_spaces = 0` (overridden, no space before \n)
- Newline node: `trailing_spaces = 0` (no space after \n)

## Word Counting Behavior

- **Word Count**: Excludes newline nodes and delimiter nodes
- **Character Count**: Includes newline characters (1 byte each)
- **Sentence Count**: Unchanged (newlines don't create new sentences)

## WRITE Command Behavior

When user writes: `WRITE file.txt 0` then `0 line1\nline2!`

1. Input is parsed character-by-character
2. `\n` sequence detected → creates newline node
3. Newline node inserted into working sentence
4. Word count excludes newline node
5. Final sentence contains: `line1` + `\n` (newline) + `line2` + `!` (delimiter)
6. When saved to disk, newline converts to actual newline character

## Benefits

1. **Preserves Formatting**: Newlines are part of sentence structure
2. **Maintains Word Count**: Newlines don't artificially inflate word count
3. **Supports Multi-line Sentences**: A sentence can span multiple lines
4. **Clean Separation**: `is_newline` flag makes it easy to identify and handle special nodes
5. **Backward Compatible**: Existing delimiter logic unchanged

## Testing

### Test Case 1: Basic Newline
**Input:**
```
CREATE test1.txt
WRITE test1.txt 0
0 line1\nline2!
ETIRW
READ test1.txt
```

**Expected Output:**
```
line1
line2!
```

**Expected Structure:**
```
Sentence 0: "line1" (trailing_spaces=0) -> "\n" (NEWLINE, trailing_spaces=0) -> 
            "line2" (trailing_spaces=0) -> "!" (DELIMITER)
```

**Word Count:** 2 (line1, line2)

---

### Test Case 2: Newline with Space After
**Input:**
```
CREATE test2.txt
WRITE test2.txt 0
0 line1\n line2!
ETIRW
READ test2.txt
```

**Expected Output:**
```
line1
 line2!
```

**Expected Structure:**
```
Sentence 0: "line1" (trailing_spaces=0) -> "\n" (NEWLINE, trailing_spaces=1) -> 
            "line2" (trailing_spaces=0) -> "!" (DELIMITER)
```

**Word Count:** 2 (line1, line2)

---

### Test Case 3: Multiple Newlines
**Input:**
```
CREATE test3.txt
WRITE test3.txt 0
0 line1\nline2\nline3.
ETIRW
READ test3.txt
```

**Expected Output:**
```
line1
line2
line3.
```

**Expected Structure:**
```
Sentence 0: "line1" (trailing_spaces=0) -> "\n" (NEWLINE, trailing_spaces=0) -> 
            "line2" (trailing_spaces=0) -> "\n" (NEWLINE, trailing_spaces=0) ->
            "line3" (trailing_spaces=0) -> "." (DELIMITER)
```

**Word Count:** 3 (line1, line2, line3)

---

### Test Case 4: Newline in Middle of Sentence
**Input:**
```
CREATE test4.txt
WRITE test4.txt 0
0 Hello\nWorld how are\nyou?
ETIRW
READ test4.txt
```

**Expected Output:**
```
Hello
World how are
you?
```

**Expected Structure:**
```
Sentence 0: "Hello" (trailing_spaces=0) -> "\n" (NEWLINE, trailing_spaces=0) -> 
            "World" (trailing_spaces=1) -> "how" (trailing_spaces=1) -> 
            "are" (trailing_spaces=0) -> "\n" (NEWLINE, trailing_spaces=0) ->
            "you" (trailing_spaces=0) -> "?" (DELIMITER)
```

**Word Count:** 5 (Hello, World, how, are, you)

---

### Test Case 5: Word Update with Newline
**Input:**
```
CREATE test5.txt
WRITE test5.txt 0
0 Hello World!
ETIRW
READ test5.txt
# Now update word at index 1
WRITE test5.txt 0
1 Beautiful\nNew\nWorld
ETIRW
READ test5.txt
```

**Expected After First Write:**
```
Hello World!
```

**Expected After Second Write:**
```
Hello Beautiful
New
World!
```

**Expected Structure After Second Write:**
```
Sentence 0: "Hello" (trailing_spaces=1) -> "Beautiful" (trailing_spaces=0) -> 
            "\n" (NEWLINE, trailing_spaces=0) -> "New" (trailing_spaces=0) ->
            "\n" (NEWLINE, trailing_spaces=0) -> "World" (trailing_spaces=0) ->
            "!" (DELIMITER)
```

**Word Count:** 4 (Hello, Beautiful, New, World)

---

### Test Case 6: Empty Lines (Multiple Consecutive Newlines)
**Input:**
```
CREATE test6.txt
WRITE test6.txt 0
0 line1\n\nline2!
ETIRW
READ test6.txt
```

**Expected Output:**
```
line1

line2!
```

**Expected Structure:**
```
Sentence 0: "line1" (trailing_spaces=0) -> "\n" (NEWLINE, trailing_spaces=0) ->
            "\n" (NEWLINE, trailing_spaces=0) -> "line2" (trailing_spaces=0) ->
            "!" (DELIMITER)
```

**Word Count:** 2 (line1, line2)

---

### Test Case 7: Newline at Start
**Input:**
```
CREATE test7.txt
WRITE test7.txt 0
0 \nHello World!
ETIRW
READ test7.txt
```

**Expected Output:**
```

Hello World!
```

**Expected Structure:**
```
Sentence 0: "\n" (NEWLINE, trailing_spaces=0) -> "Hello" (trailing_spaces=1) ->
            "World" (trailing_spaces=0) -> "!" (DELIMITER)
```

**Word Count:** 2 (Hello, World)

---

### Test Case 8: Newline at End
**Input:**
```
CREATE test8.txt
WRITE test8.txt 0
0 Hello World!\n
ETIRW
READ test8.txt
```

**Expected Output:**
```
Hello World!

```

**Expected Structure:**
```
Sentence 0: "Hello" (trailing_spaces=1) -> "World" (trailing_spaces=0) ->
            "!" (DELIMITER) -> "\n" (NEWLINE, trailing_spaces=0)
```

**Word Count:** 2 (Hello, World)

---

### Test Case 9: Mixed Delimiters and Newlines
**Input:**
```
CREATE test9.txt
WRITE test9.txt 0
0 First sentence.\nSecond sentence!\nThird?
ETIRW
READ test9.txt
```

**Expected Output:**
```
First sentence.
Second sentence!
Third?
```

**Expected Structure:**
```
Sentence 0: "First" (trailing_spaces=1) -> "sentence" (trailing_spaces=0) ->
            "." (DELIMITER)
Sentence 1: "\n" (NEWLINE, trailing_spaces=0) -> "Second" (trailing_spaces=1) ->
            "sentence" (trailing_spaces=0) -> "!" (DELIMITER)
Sentence 2: "\n" (NEWLINE, trailing_spaces=0) -> "Third" (trailing_spaces=0) ->
            "?" (DELIMITER)
```

**Word Count:** 6 (First, sentence, Second, sentence, Third)

---

### Test Case 10: INFO Command (Word Count Verification)
**Input:**
```
CREATE test10.txt
WRITE test10.txt 0
0 one\ntwo\nthree four\nfive.
ETIRW
INFO test10.txt
```

**Expected INFO Output:**
```
Word count: 5
...
```

**Verification:** Word count should be 5 (one, two, three, four, five) - newlines NOT counted

---

## How to Test

1. **Compile the system:**
   ```bash
   make clean
   make
   ```

2. **Start Name Server:**
   ```bash
   ./name_server/name_server
   ```

3. **Start Storage Server:**
   ```bash
   ./storage_server/storage_server
   ```

4. **Start Client and Run Tests:**
   ```bash
   ./client/client
   ```

5. **Check Debug Output:**
   - Look for `(NEWLINE)` markers in debug prints
   - Verify `trailing_spaces` values
   - Confirm word counts exclude newlines

## Expected Behavior Summary

| Aspect | Behavior |
|--------|----------|
| **Parsing** | `\n` → creates separate newline word node |
| **Storage** | Newline node stores `"\\n"` with `is_newline=1` |
| **Rendering** | Newline node → actual `\n` character in output |
| **Word Count** | Excludes newline nodes |
| **Word Index** | Skips newline nodes (user references real words only) |
| **Trailing Spaces** | Newline nodes can have `trailing_spaces` (0 or more) |
| **Sentence Splitting** | Newlines do NOT split sentences (only delimiters do) |

