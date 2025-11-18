# Bug Fix: Newline Nodes Not Skipped During WRITE Index Mapping

## Problem Description

When writing to a file containing newlines, the word index mapping was incorrect, causing insertions to happen at the wrong position.

### Example Bug Behavior:

**Initial File Content:**
```
line1
line2!
```

**Internal Structure:**
```
[0] word="line1" (real word)
[1] word="\n" (newline node - NOT a real word)
[2] word="line2" (real word)
[3] word="!" (delimiter - NOT a real word)
```

**User Command:**
```
WRITE a.txt 0
2 line21
ETIRW
```

**Expected Result:**
```
line1
line2 line21!
```
(Insert "line21" after word index 2, which should be after "line2")

**Actual Buggy Result:**
```
line1
 line21 line2!
```
(Inserted "line21" at node position 2, which is right after the newline node)

---

## Root Cause

In `storage_server/ss_utils.c`, function `handle_client_write()` at lines 340-352, the code was mapping user's word index to actual node index by skipping **only delimiter nodes**, but **NOT newline nodes**.

### Buggy Code:
```c
// Map word_index to actual node index (skip delimiter nodes only when counting)
int actual_index = 0;
int non_delim_count = 0;
WordNode* current = working_sentence->head_word;

while (current && non_delim_count < word_index) {
    if (strlen(current->word) == 1 && is_sentence_delimiter(current->word[0])) {
        actual_index++; // Skip delimiter node in counting
    } else {
        non_delim_count++;  // ❌ BUG: This counts newline nodes!
        actual_index++;
    }
    current = current->next;
}
```

### What Happened with word_index=2:
1. Node [0] "line1" → non_delim_count=1, actual_index=1
2. Node [1] "\n" → non_delim_count=2 ❌, actual_index=2 (WRONG: newline counted as word!)
3. Loop exits because non_delim_count=2
4. Insertion happens at actual_index=2, which is right after the newline

---

## Solution

Added explicit check to skip newline nodes in addition to delimiter nodes.

### Fixed Code:
```c
// Map word_index to actual node index (skip delimiter nodes AND newline nodes when counting)
int actual_index = 0;
int non_delim_count = 0;
WordNode* current = working_sentence->head_word;

while (current && non_delim_count < word_index) {
    // Skip delimiter nodes and newline nodes when counting
    if (strlen(current->word) == 1 && is_sentence_delimiter(current->word[0])) {
        actual_index++; // Skip delimiter node in counting
    } else if (is_newline_node(current)) {  // ✅ NEW: Skip newline nodes
        actual_index++; // Skip newline node in counting
    } else {
        non_delim_count++;
        actual_index++;
    }
    current = current->next;
}
```

### What Happens Now with word_index=2:
1. Node [0] "line1" → non_delim_count=1, actual_index=1 ✓
2. Node [1] "\n" (newline) → actual_index=2, non_delim_count stays 1 ✓ (skipped!)
3. Node [2] "line2" → non_delim_count=2, actual_index=3 ✓
4. Loop exits because non_delim_count=2
5. Insertion happens at actual_index=3, which is correctly after "line2" ✓

---

## Files Modified

### `storage_server/ss_utils.c` (lines 330-355)
**Change:** Added `else if (is_newline_node(current))` condition to skip newline nodes during index mapping

**Before:**
```c
while (current && non_delim_count < word_index) {
    if (strlen(current->word) == 1 && is_sentence_delimiter(current->word[0])) {
        actual_index++;
    } else {
        non_delim_count++;
        actual_index++;
    }
    current = current->next;
}
```

**After:**
```c
while (current && non_delim_count < word_index) {
    if (strlen(current->word) == 1 && is_sentence_delimiter(current->word[0])) {
        actual_index++;
    } else if (is_newline_node(current)) {  // ← NEW
        actual_index++;
    } else {
        non_delim_count++;
        actual_index++;
    }
    current = current->next;
}
```

---

## Verification

### Test Case:
```bash
CREATE a.txt
WRITE a.txt 0
0 line1\nline2!
ETIRW
READ a.txt
# Should show:
# line1
# line2!

WRITE a.txt 0
2 line21
ETIRW
READ a.txt
# Should show:
# line1
# line2 line21!
```

### Debug Output (After Fix):
```
=== [DEBUG WRITE] File Structure for 'a.txt' ===
Total sentences: 1
Sentence 0 (word_count=3):
  [0] word="line1" trailing_spaces=0
  [1] word="\n" trailing_spaces=0 (NEWLINE)
  [2] word="line2" trailing_spaces=1
  [3] word="line21" trailing_spaces=0
  [4] word="!" trailing_spaces=1 (DELIMITER)
  Rendered: "line1
line2 line21! "
```

**Word count:** 3 (line1, line2, line21) - newline and delimiter NOT counted ✓

---

## Summary

**The Fix:** Added newline node skipping logic to the word index mapping in `handle_client_write()`, ensuring that user-specified word indices correctly refer to actual words only, excluding both delimiter nodes and newline nodes.

**Impact:** 
- ✅ WRITE operations with word indices now work correctly with newline-containing files
- ✅ Newline nodes remain transparent to users (they only reference real words)
- ✅ Word counting remains consistent across all operations
- ✅ No breaking changes to existing functionality
