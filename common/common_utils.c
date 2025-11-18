// File: docs++/common/common_utils.c
//############## LLM Generated Code #######
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h> // For isspace
#include "common_utils.h"

// --- Word Node Functions ---

WordNode* create_word_node(const char* word) {
    WordNode* newNode = (WordNode*)malloc(sizeof(WordNode));
    if (!newNode) {
        perror("Failed to allocate WordNode");
        return NULL;
    }
    strncpy(newNode->word, word, MAX_WORD_LEN - 1);
    newNode->word[MAX_WORD_LEN - 1] = '\0';
    
    // Check if this is a delimiter - delimiters should have trailing_spaces = 0 by default
    if (strlen(word) == 1 && is_sentence_delimiter(word[0])) {
        newNode->trailing_spaces = 0; // Delimiters have no trailing space by default
    } else {
        newNode->trailing_spaces = 1; // Regular words have single space after word
    }
    printf("[TS DEBUG] %s:%s initialized trailing_spaces of word '%s' to %d\n", __FILE__, __func__, newNode->word, newNode->trailing_spaces);
    newNode->is_newline = 0; // Default: not a newline node
    newNode->next = NULL;
    return newNode;
}

// Create a special newline word node
WordNode* create_newline_node() {
    WordNode* newNode = (WordNode*)malloc(sizeof(WordNode));
    if (!newNode) {
        perror("Failed to allocate newline WordNode");
        return NULL;
    }
    strcpy(newNode->word, "\\n"); // Store literal "\n" string
    newNode->trailing_spaces = 0; // Newlines have no trailing spaces by default
    printf("[TS DEBUG] %s:%s initialized trailing_spaces of newline node '%s' to %d\n", __FILE__, __func__, newNode->word, newNode->trailing_spaces);
    newNode->is_newline = 1; // Mark as newline node
    newNode->next = NULL;
    return newNode;
}   


void free_word_list(WordNode* head) {
    WordNode* current = head;
    while (current) {
        WordNode* next = current->next;
        free(current);
        current = next;
    }
}

// --- Sentence Node Functions ---

SentenceNode* create_sentence_node() {
    SentenceNode* newNode = (SentenceNode*)malloc(sizeof(SentenceNode));
    if (!newNode) {
        perror("Failed to allocate SentenceNode");
        return NULL;
    }
    newNode->head_word = NULL;
    newNode->tail_word = NULL;
    newNode->word_count = 0;
    pthread_mutex_init(&newNode->lock, NULL);
    newNode->next = NULL;
    return newNode;
}

void add_word_to_sentence(SentenceNode* sentence, const char* word) {
    if (!sentence || !word) return;

    WordNode* newNode = create_word_node(word);
    if (!newNode) return;

    if (sentence->head_word == NULL) {
        sentence->head_word = newNode;
        sentence->tail_word = newNode;
    } else {
        sentence->tail_word->next = newNode;
        sentence->tail_word = newNode;
    }
    sentence->word_count++;
}

void free_sentence_list(SentenceNode* head) {
    SentenceNode* current = head;
    while (current) {
        SentenceNode* next = current->next;
        pthread_mutex_destroy(&current->lock);
        free_word_list(current->head_word);
        free(current);
        current = next;
    }
}

WordNode* get_word_at_index(SentenceNode* sentence, int index) {
    if (!sentence || index < 0) {
        return NULL;
    }
    WordNode* current = sentence->head_word;
    int count = 0;
    while (current) {
        // Skip newline nodes - they don't count towards word indices
        if (!current->is_newline) {
            if (count == index) {
                return current;
            }
            count++;
        }
        current = current->next;
    }
    return NULL; // Index out of range
}

void insert_word_into_sentence(SentenceNode* sentence, int index, const char* word) {
    if (!sentence || !word || index < 0 || index > sentence->word_count) {
        return; // Invalid index or null pointers
    }

    WordNode* newNode = create_word_node(word);
    if (!newNode) return;

    if (index == 0) { // Insert at head
        newNode->next = sentence->head_word;
        sentence->head_word = newNode;
        if (sentence->tail_word == NULL) { // Sentence was empty
            sentence->tail_word = newNode;
        }
        // Check if the word after the new head is a delimiter
        if (newNode->next && strlen(newNode->next->word) == 1 && 
            is_sentence_delimiter(newNode->next->word[0])) {
            // New head should have trailing_spaces = 0 (no space before delimiter)
            int _old_ts = newNode->trailing_spaces;
            newNode->trailing_spaces = 0;
            printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, newNode->word, _old_ts, newNode->trailing_spaces);
        }
    } else { // Insert at middle or tail
        WordNode* current = sentence->head_word;
        // Traverse to the node *before* the insertion point
        for (int i = 0; i < index - 1; i++) {
            current = current->next;
        }
        
        // FIX: Handle trailing spaces to prevent word concatenation
        // Check if the word being inserted is a delimiter
        int is_delimiter = (strlen(word) == 1 && is_sentence_delimiter(word[0]));
        
        // If the previous word has trailing_spaces = 0, we need to:
        // 1. If inserting a delimiter: keep trailing_spaces = 0 (no space before delimiter)
        // 2. If inserting a regular word: Set trailing_spaces to 1 and transfer 0 to new word
        int transferred_spaces = 0;
        if (current->trailing_spaces == 0 && !is_delimiter) {
            // Only force a space if NOT inserting a delimiter
            transferred_spaces = 0;
            {
                int _old_ts = current->trailing_spaces;
                current->trailing_spaces = 1; // Ensure at least one space before new word
                printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, current->word, _old_ts, current->trailing_spaces);
            }
        }
        
        newNode->next = current->next;
        current->next = newNode;
        
        // Check if the word AFTER the newly inserted word is a delimiter
        int next_is_delimiter = (newNode->next && strlen(newNode->next->word) == 1 && 
                                 is_sentence_delimiter(newNode->next->word[0]));
        
        // Apply spacing logic for the newly inserted word:
        if (is_delimiter) {
            // Inserted word is a delimiter - keep default trailing_spaces (will be set by caller)
        } else if (next_is_delimiter) {
            // Next word is a delimiter - new word should have trailing_spaces = 0
            {
                int _old_ts = newNode->trailing_spaces;
                newNode->trailing_spaces = 0;
                printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, newNode->word, _old_ts, newNode->trailing_spaces);
            }
        } else if (transferred_spaces == 0 && newNode->trailing_spaces == 1) {
            // Transfer trailing_spaces = 0 from previous word if applicable
            {
                int _old_ts = newNode->trailing_spaces;
                newNode->trailing_spaces = transferred_spaces;
                printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, newNode->word, _old_ts, newNode->trailing_spaces);
            }
        }
        
        if (newNode->next == NULL) { // We inserted at the tail
            sentence->tail_word = newNode;
        }
    }
    sentence->word_count++;
}

void delete_word_from_sentence(SentenceNode* sentence, int index) {
    if (!sentence || index < 0 || index >= sentence->word_count) {
        return; // Invalid index or null sentence
    }

    WordNode* temp = NULL;
    if (index == 0) { // Delete head
        temp = sentence->head_word;
        sentence->head_word = sentence->head_word->next;
        if (sentence->head_word == NULL) { // Sentence became empty
            sentence->tail_word = NULL;
        }
    } else {
        WordNode* current = sentence->head_word;
        for (int i = 0; i < index - 1; i++) {
            current = current->next;
        }
        temp = current->next;
        current->next = temp->next;
        if (temp == sentence->tail_word) { // Deleted tail
            sentence->tail_word = current;
        }
    }
    free(temp);
    sentence->word_count--;
}

void replace_word_in_sentence(SentenceNode* sentence, int index, const char* new_word) {
    if (!sentence || !new_word || index < 0 || index >= sentence->word_count) {
        return; // Invalid index or null pointers
    }
    WordNode* target_word = get_word_at_index(sentence, index);
    if (target_word) {
        strncpy(target_word->word, new_word, MAX_WORD_LEN - 1);
        target_word->word[MAX_WORD_LEN - 1] = '\0';
    }
}

char* sentence_to_string(SentenceNode* sentence) {
    if (!sentence) return strdup(""); // Return empty string if sentence is null

    // Estimate initial buffer size (sum of word lengths + spaces + newlines)
    size_t buffer_size = 0;
    WordNode* current_word = sentence->head_word;
    while (current_word) {
        if (current_word->is_newline) {
            buffer_size += 1; // Newline becomes actual '\n' character (1 byte)
        } else {
            buffer_size += strlen(current_word->word);
        }
        buffer_size += current_word->trailing_spaces; // Add trailing spaces
        current_word = current_word->next;
    }

    char* result = (char*)malloc(buffer_size + 1); // +1 for null terminator
    if (!result) {
        perror("Failed to allocate sentence string");
        return strdup("");
    }
    result[0] = '\0';
    size_t result_pos = 0;

    current_word = sentence->head_word;
    while (current_word) {
        if (current_word->is_newline) {
            // This is a newline node - output actual newline character
            result[result_pos++] = '\n';
        } else {
            // Regular word - copy it as-is
            const char* word_ptr = current_word->word;
            while (*word_ptr) {
                result[result_pos++] = *word_ptr++;
            }
        }
        
        // Add trailing spaces (if any)
        for (int i = 0; i < current_word->trailing_spaces; i++) {
            result[result_pos++] = ' ';
        }
        
        current_word = current_word->next;
    }
    result[result_pos] = '\0';
    return result;
}


// --- File Content Functions ---

FileContent* create_file_content() {
    FileContent* newContent = (FileContent*)malloc(sizeof(FileContent));
    if (!newContent) {
        perror("Failed to allocate FileContent");
        return NULL;
    }
    newContent->head_sentence = NULL;
    newContent->tail_sentence = NULL;
    newContent->sentence_count = 0;
    newContent->word_count = 0; // Initialize
    newContent->size = 0;     // Initialize
    pthread_mutex_init(&newContent->content_lock, NULL);
    return newContent;
}

void add_sentence_to_file(FileContent* file_content, SentenceNode* sentence) {
    if (!file_content || !sentence) return;

    if (file_content->head_sentence == NULL) {
        file_content->head_sentence = sentence;
        file_content->tail_sentence = sentence;
    } else {
        file_content->tail_sentence->next = sentence;
        file_content->tail_sentence = sentence;
    }
    file_content->sentence_count++;
    file_content->word_count += sentence->word_count;
    // Update total characters (size) - this will be more accurate after sentence_to_string
    // For now, let's just add word lengths, spaces will be handled by string conversion
    WordNode* current_word = sentence->head_word;
    while(current_word) {
        file_content->size += strlen(current_word->word);
        current_word = current_word->next;
    }
    if (sentence->word_count > 0) {
        file_content->size += (sentence->word_count - 1); // Add spaces between words
    }
    // Add 1 for the sentence delimiter if it's not already counted in a word
    // This is tricky. Let's assume the delimiter is part of the last word for now,
    // and recalculate total size precisely when needed.
    // The current `sentence_to_string` does not add delimiters explicitly.
    // The problem states: "Words within a sentence are separated by spaces. This segmentation needs to be handled by the system, the user should be able to access the file as a whole."
    // And "A sentence is defined as a sequence of words ending with a period (.), exclamation mark (!), or question mark (?)".
    // This implies the delimiter is part of the last word.
    // So, `strlen(word)` should include it.
}


void free_file_content(FileContent* file_content) {
    if (!file_content) return;
    pthread_mutex_destroy(&file_content->content_lock);
    free_sentence_list(file_content->head_sentence);
    free(file_content);
}

SentenceNode* get_sentence_at_index(FileContent* file_content, int index) {
    if (!file_content || index < 0 || index >= file_content->sentence_count) {
        return NULL;
    }
    SentenceNode* current = file_content->head_sentence;
    for (int i = 0; i < index; i++) {
        current = current->next;
    }
    return current;
}

void insert_sentence_into_file(FileContent* file_content, int index, SentenceNode* new_sentence) {
    if (!file_content || !new_sentence || index < 0 || index > file_content->sentence_count) {
        return; // Invalid index or null pointers
    }

    if (index == 0) { // Insert at head
        new_sentence->next = file_content->head_sentence;
        file_content->head_sentence = new_sentence;
        if (file_content->tail_sentence == NULL) { // File was empty
            file_content->tail_sentence = new_sentence;
        }
    } else if (index == file_content->sentence_count) { // Insert at tail (append)
        if (file_content->tail_sentence) {
            file_content->tail_sentence->next = new_sentence;
        }
        file_content->tail_sentence = new_sentence;
        if (file_content->head_sentence == NULL) { // File was empty
            file_content->head_sentence = new_sentence;
        }
    } else { // Insert in middle
        SentenceNode* current = file_content->head_sentence;
        for (int i = 0; i < index - 1; i++) {
            current = current->next;
        }
        new_sentence->next = current->next;
        current->next = new_sentence;
    }
    file_content->sentence_count++;
    file_content->word_count += new_sentence->word_count;
    // Recalculate size accurately later or update in add_sentence_to_file
}

void delete_sentence_from_file(FileContent* file_content, int index) {
    if (!file_content || index < 0 || index >= file_content->sentence_count) {
        return; // Invalid index or null file content
    }

    SentenceNode* temp = NULL;
    if (index == 0) { // Delete head
        temp = file_content->head_sentence;
        file_content->head_sentence = file_content->head_sentence->next;
        if (file_content->head_sentence == NULL) { // File became empty
            file_content->tail_sentence = NULL;
        }
    } else {
        SentenceNode* current = file_content->head_sentence;
        for (int i = 0; i < index - 1; i++) {
            current = current->next;
        }
        temp = current->next;
        current->next = temp->next;
        if (temp == file_content->tail_sentence) { // Deleted tail
            file_content->tail_sentence = current;
        }
    }
    file_content->sentence_count--;
    file_content->word_count -= temp->word_count;
    
    // Free the sentence node and its words
    pthread_mutex_destroy(&temp->lock);
    free_word_list(temp->head_word);
    free(temp);
}


char* file_content_to_string(FileContent* file_content) {
    if (!file_content || file_content->head_sentence == NULL) {
        return strdup("");
    }

    // First pass to calculate total length
    // Use generous estimate since \n sequences expand
    size_t total_len = 0;
    SentenceNode* current_sentence = file_content->head_sentence;
    while (current_sentence) {
        WordNode* current_word = current_sentence->head_word;
        while (current_word) {
            total_len += strlen(current_word->word) * 2; // Generous for \n expansion
            if (current_word->next) {
                total_len += current_word->trailing_spaces;
            }
            current_word = current_word->next;
        }
        if (current_sentence->next) {
            total_len++; // Space between sentences
        }
        current_sentence = current_sentence->next;
    }

    char* result = (char*)malloc(total_len + 1); // +1 for null terminator
    if (!result) {
        perror("Failed to allocate file content string");
        return strdup("");
    }
    result[0] = '\0';

    current_sentence = file_content->head_sentence;
    while (current_sentence) {
        char* sentence_str = sentence_to_string(current_sentence);
        strcat(result, sentence_str);
        free(sentence_str);

        // Don't add automatic space - rely on trailing_spaces in delimiter nodes
        current_sentence = current_sentence->next;
    }
    return result;
}

FileContent* clone_file_content(FileContent* source) {
    if (!source) {
        return create_file_content(); // Return empty content if source is null
    }

    // The most robust way to create a deep copy is to use our existing
    // serialization and parsing functions.
    char* content_str = file_content_to_string(source);
    if (!content_str) {
        return NULL; // Failed to serialize
    }

    FileContent* new_content = parse_string_to_file_content(content_str);
    free(content_str);

    return new_content;
}

int count_words_in_file_content(FileContent* file_content) {
    if (!file_content) return 0;
    int count = 0;
    SentenceNode* current_sentence = file_content->head_sentence;
    while (current_sentence) {
        // Count only real words, excluding newline nodes
        WordNode* current_word = current_sentence->head_word;
        while (current_word) {
            if (!current_word->is_newline) {
                count++;
            }
            current_word = current_word->next;
        }
        current_sentence = current_sentence->next;
    }
    return count;
}

int count_chars_in_file_content(FileContent* file_content) {
    if (!file_content) return 0;
    int count = 0;
    SentenceNode* current_sentence = file_content->head_sentence;
    while (current_sentence) {
        WordNode* current_word = current_sentence->head_word;
        while (current_word) {
            count += strlen(current_word->word);
            current_word = current_word->next;
        }
        if (current_sentence->word_count > 0) {
            count += (current_sentence->word_count - 1); // For spaces between words
        }
        // No explicit newline character count here, as file_content_to_string adds them.
        // This count should reflect the raw characters in words + spaces.
        current_sentence = current_sentence->next;
    }
    // If you want to count newlines between sentences as well, add file_content->sentence_count - 1 here
    // But typically size is characters in content, not formatting.
    return count;
}

SentenceNode* unlink_sentence_from_file(FileContent* file_content, int index) {
if (!file_content || index < 0 || index >= file_content->sentence_count) {
return NULL; // Invalid index or null file content
}
SentenceNode* temp = NULL;
if (index == 0) { // Unlink head
    temp = file_content->head_sentence;
    file_content->head_sentence = file_content->head_sentence->next;
    if (file_content->head_sentence == NULL) { // File became empty
        file_content->tail_sentence = NULL;
    }
} else {
    SentenceNode* current = file_content->head_sentence;
    for (int i = 0; i < index - 1; i++) {
        current = current->next;
    }
    temp = current->next;
    current->next = temp->next;
    if (temp == file_content->tail_sentence) { // Unlinked tail
        file_content->tail_sentence = current;
    }
}
file_content->sentence_count--;
file_content->word_count -= temp->word_count;

// IMPORTANT: We do NOT free the node, we return it.
temp->next = NULL; // Detach the unlinked node completely
return temp;
}



// --- Sentence Segmentation (NEW) ---

// Helper to check if a character is a sentence delimiter
int is_sentence_delimiter(char c) {
    return (c == '.' || c == '!' || c == '?');
}

// Helper to count non-delimiter words in a sentence (for WRITE validation)
// Excludes word nodes that contain only a single delimiter character
// Helper to count non-delimiter words in a sentence (for WRITE validation)
// Excludes word nodes that contain only a single delimiter character
int count_non_delimiter_words(SentenceNode* sentence) {
    if (!sentence) return 0;
    
    int count = 0;
    WordNode* curr = sentence->head_word;
    
    while (curr) {
        // Skip delimiter-only nodes and newline nodes
        if (strlen(curr->word) == 1 && is_sentence_delimiter(curr->word[0])) {
            curr = curr->next;
            continue;
        }
        if (curr->is_newline) {
            curr = curr->next;
            continue;
        }
        count++;
        curr = curr->next;
    }
    
    return count;
}

// Helper to check if a word node is a newline node
int is_newline_node(WordNode* node) {
    return node && node->is_newline;
}

FileContent* parse_string_to_file_content(const char* raw_content) {
    FileContent* file_content = create_file_content();
    if (!file_content) return NULL;

    if (!raw_content || strlen(raw_content) == 0) {
        return file_content; // Return empty content
    }

    SentenceNode* current_sentence = create_sentence_node();
    if (!current_sentence) {
        free_file_content(file_content);
        return NULL;
    }

    const char* ptr = raw_content;
    char word_buffer[MAX_WORD_LEN];
    int word_idx = 0;
    int space_count = 0;
    int last_was_delimiter = 0; // Track if last action was adding a delimiter
    last_was_delimiter = last_was_delimiter;
    
    while (*ptr != '\0') {
        // Check for literal "\n" sequence in the input (backslash followed by 'n')
        if (*ptr == '\\' && *(ptr + 1) == 'n') {
            // Found literal \n in input - treat as newline word node
            if (word_idx > 0) {
                // Save current word first
                word_buffer[word_idx] = '\0';
                
                // Check if word ends with delimiter - if so, split it
                int word_len = strlen(word_buffer);
                if (word_len > 0 && is_sentence_delimiter(word_buffer[word_len - 1])) {
                    // Split: word without delimiter + delimiter as separate node
                        if (word_len > 1) {
                        char word_part[MAX_WORD_LEN];
                        strncpy(word_part, word_buffer, word_len - 1);
                        word_part[word_len - 1] = '\0';
                        add_word_to_sentence(current_sentence, word_part);
                            if (current_sentence->tail_word) {
                                int _old = current_sentence->tail_word->trailing_spaces;
                                current_sentence->tail_word->trailing_spaces = 0; // No space before delimiter
                                printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, current_sentence->tail_word->word, _old, current_sentence->tail_word->trailing_spaces);
                            }
                    }
                    // Add delimiter as separate node
                    char delim[2] = {word_buffer[word_len - 1], '\0'};
                    add_word_to_sentence(current_sentence, delim);
                    
                    // End current sentence and start new one
                    add_sentence_to_file(file_content, current_sentence);
                    current_sentence = create_sentence_node();
                    if (!current_sentence) {
                        free_file_content(file_content);
                        return NULL;
                    }
                    last_was_delimiter = 1; // Mark that we just ended with delimiter
                } else {
                    // Regular word - set trailing_spaces to 0 before newline
                    add_word_to_sentence(current_sentence, word_buffer);
                    if (current_sentence->tail_word) {
                        int _old = current_sentence->tail_word->trailing_spaces;
                        current_sentence->tail_word->trailing_spaces = 0; // No space before \n
                        printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d (before \n)\n", __FILE__, __func__, current_sentence->tail_word->word, _old, current_sentence->tail_word->trailing_spaces);
                    }
                    last_was_delimiter = 0; // Reset flag
                }
                word_idx = 0;
            } else if (current_sentence->tail_word) {
                // No current word being built, but set previous word's trailing_spaces
                // based on space_count before the \n
                if (space_count > 0) {
                    int _old = current_sentence->tail_word->trailing_spaces;
                    current_sentence->tail_word->trailing_spaces = space_count;
                    printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d (space_count before \n)\n", __FILE__, __func__, current_sentence->tail_word->word, _old, current_sentence->tail_word->trailing_spaces);
                }
            }
            
            // Create and add special newline node
            WordNode* newline_node = create_newline_node();
            if (newline_node) {
                // Set trailing spaces based on what comes after \n
                newline_node->trailing_spaces = space_count > 0 ? space_count : 0;
                printf("[TS DEBUG] %s:%s initialized trailing_spaces of newline node '%s' to %d\n", __FILE__, __func__, newline_node->word, newline_node->trailing_spaces);
                
                // Manually add to sentence (to avoid incrementing word_count)
                if (current_sentence->head_word == NULL) {
                    current_sentence->head_word = newline_node;
                    current_sentence->tail_word = newline_node;
                } else {
                    current_sentence->tail_word->next = newline_node;
                    current_sentence->tail_word = newline_node;
                }
                // Do NOT increment word_count for newline nodes
            }
            
            space_count = 0;
            ptr += 2; // Skip both '\' and 'n'
        } else if (*ptr == ' ' || *ptr == '\t') {
            // Space or tab character
            if (word_idx > 0) {
                // We have a word to save
                word_buffer[word_idx] = '\0';
                
                // Check if word ends with delimiter - if so, split it
                int word_len = strlen(word_buffer);
                if (word_len > 0 && is_sentence_delimiter(word_buffer[word_len - 1])) {
                    // Split: word without delimiter + delimiter as separate node
                        if (word_len > 1) {
                        char word_part[MAX_WORD_LEN];
                        strncpy(word_part, word_buffer, word_len - 1);
                        word_part[word_len - 1] = '\0';
                        add_word_to_sentence(current_sentence, word_part);
                            if (current_sentence->tail_word) {
                                int _old = current_sentence->tail_word->trailing_spaces;
                                current_sentence->tail_word->trailing_spaces = 0; // No space before delimiter
                                printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, current_sentence->tail_word->word, _old, current_sentence->tail_word->trailing_spaces);
                            }
                    }
                    // Add delimiter as separate node
                    char delim[2] = {word_buffer[word_len - 1], '\0'};
                    add_word_to_sentence(current_sentence, delim);
                    
                    // End current sentence and start new one
                    add_sentence_to_file(file_content, current_sentence);
                    current_sentence = create_sentence_node();
                    if (!current_sentence) {
                        free_file_content(file_content);
                        return NULL;
                    }
                    last_was_delimiter = 1; // Mark that we just ended with delimiter
                } else {
                    // Regular word
                    add_word_to_sentence(current_sentence, word_buffer);
                    last_was_delimiter = 0; // Reset flag
                }
                
                word_idx = 0;
                space_count = 1; // Count this space
            } else if (current_sentence->tail_word) {
                // Additional space after previous word
                space_count++;
            }
            ptr++;
        } else {
            // Non-whitespace character
            if (word_idx == 0 && current_sentence->tail_word && space_count > 0) {
                // Set trailing spaces for previous word
                current_sentence->tail_word->trailing_spaces = space_count;
                space_count = 0;
            }
            
            // Check if this is a standalone delimiter
            if (is_sentence_delimiter(*ptr)) {
                // Save current word if any
                if (word_idx > 0) {
                    word_buffer[word_idx] = '\0';
                    add_word_to_sentence(current_sentence, word_buffer);
                    if (current_sentence->tail_word) {
                        current_sentence->tail_word->trailing_spaces = 0; // No space before delimiter
                    }
                    word_idx = 0;
                }
                
                // Add delimiter as separate node
                char delim[2] = {*ptr, '\0'};
                add_word_to_sentence(current_sentence, delim);
                
                // End current sentence
                add_sentence_to_file(file_content, current_sentence);
                current_sentence = create_sentence_node();
                if (!current_sentence) {
                    free_file_content(file_content);
                    return NULL;
                }
                last_was_delimiter = 1; // Mark that we just ended with delimiter
                ptr++;
            } else {
                // Regular character - add to word buffer
                if (word_idx < MAX_WORD_LEN - 1) {
                    word_buffer[word_idx++] = *ptr;
                }
                last_was_delimiter = 0; // Reset flag when starting new word
                ptr++;
            }
        }
    }
    
    // Handle final word
    if (word_idx > 0) {
        word_buffer[word_idx] = '\0';
        
        // Check if word ends with delimiter
        int word_len = strlen(word_buffer);
                if (word_len > 0 && is_sentence_delimiter(word_buffer[word_len - 1])) {
            if (word_len > 1) {
                char word_part[MAX_WORD_LEN];
                strncpy(word_part, word_buffer, word_len - 1);
                word_part[word_len - 1] = '\0';
                add_word_to_sentence(current_sentence, word_part);
                if (current_sentence->tail_word) {
                    int _old = current_sentence->tail_word->trailing_spaces;
                    current_sentence->tail_word->trailing_spaces = 0; // No space before delimiter
                    printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, current_sentence->tail_word->word, _old, current_sentence->tail_word->trailing_spaces);
                }
            }
            char delim[2] = {word_buffer[word_len - 1], '\0'};
            add_word_to_sentence(current_sentence, delim);
            add_sentence_to_file(file_content, current_sentence);
            current_sentence = create_sentence_node();
            last_was_delimiter = 1; // Mark that we ended with delimiter
        } else {
            add_word_to_sentence(current_sentence, word_buffer);
        }
    }
    
    // Add final sentence only if it has actual content (head_word != NULL)
    // Do NOT add empty sentences that were created after a delimiter
    if (current_sentence && current_sentence->head_word != NULL) {
        add_sentence_to_file(file_content, current_sentence);
    } else if (current_sentence) {
        // Free the empty sentence node to avoid memory leak
        pthread_mutex_destroy(&current_sentence->lock);
        free(current_sentence);
    }

    return file_content;
}


// --- Path Manipulation Utilities ---

// Normalizes a path by removing redundant slashes and trailing slashes
void normalize_path(const char* path, char* normalized) {
    if (!path || !normalized) return;
    
    int i = 0, j = 0;
    int len = strlen(path);
    int last_was_slash = 0;
    
    for (i = 0; i < len; i++) {
        if (path[i] == '/') {
            if (!last_was_slash && j > 0) {  // Don't add leading slash, avoid double slashes
                normalized[j++] = '/';
            }
            last_was_slash = 1;
        } else {
            normalized[j++] = path[i];
            last_was_slash = 0;
        }
    }
    
    // Remove trailing slash if present (except for root)
    if (j > 1 && normalized[j-1] == '/') {
        j--;
    }
    
    normalized[j] = '\0';
    
    // If result is empty, set to current directory marker (optional)
    if (j == 0) {
        normalized[0] = '\0';  // Empty path represents root/current
    }
}

// Gets the parent directory of a path
void get_parent_path(const char* path, char* parent) {
    if (!path || !parent) return;
    
    char normalized[MAX_PATH_LEN];
    normalize_path(path, normalized);
    
    // Find last slash
    char* last_slash = strrchr(normalized, '/');
    if (last_slash) {
        int parent_len = last_slash - normalized;
        strncpy(parent, normalized, parent_len);
        parent[parent_len] = '\0';
    } else {
        parent[0] = '\0';  // No parent (root level)
    }
}

// Gets the basename (filename or last component) of a path
void get_basename(const char* path, char* basename) {
    if (!path || !basename) return;
    
    char normalized[MAX_PATH_LEN];
    normalize_path(path, normalized);
    
    // Find last slash
    char* last_slash = strrchr(normalized, '/');
    if (last_slash) {
        strcpy(basename, last_slash + 1);
    } else {
        strcpy(basename, normalized);
    }
}

// Checks if a path is valid (no .. or . components, no invalid characters)
int is_valid_path(const char* path) {
    if (!path || strlen(path) == 0) return 0;
    if (strlen(path) >= MAX_PATH_LEN) return 0;
    
    // Check for invalid patterns
    if (strstr(path, "..") != NULL) return 0;  // No parent directory references
    if (strstr(path, "//") != NULL) return 0;  // No double slashes
    if (path[0] == '/') return 0;  // No absolute paths (must be relative)
    if (path[strlen(path)-1] == '/') return 0;  // No trailing slashes
    
    // Check for invalid characters (only alphanumeric, underscore, dash, dot, slash)
    for (int i = 0; i < strlen(path); i++) {
        char c = path[i];
        if (!isalnum(c) && c != '_' && c != '-' && c != '.' && c != '/') {
            return 0;
        }
    }
    
    return 1;
}

// Joins two paths
void join_paths(const char* base, const char* name, char* result) {
    if (!base || !name || !result) return;
    
    if (strlen(base) == 0) {
        strcpy(result, name);
    } else if (strlen(name) == 0) {
        strcpy(result, base);
    } else {
        snprintf(result, MAX_PATH_LEN, "%s/%s", base, name);
    }
    
    // Normalize the result
    char temp[MAX_PATH_LEN];
    strcpy(temp, result);
    normalize_path(temp, result);
}


// --- Error Handling Utility ---

const char* get_error_message(ErrorCode code) {
    switch (code) {
        case ERR_NONE: return "No error.";
        case ERR_FILE_NOT_FOUND: return "File not found.";
        case ERR_ACCESS_DENIED: return "Access denied.";
        case ERR_FILE_EXISTS: return "File already exists.";
        case ERR_SS_UNAVAILABLE: return "Storage server unavailable.";
        case ERR_INVALID_COMMAND: return "Invalid command.";
        case ERR_INVALID_ARGS: return "Invalid arguments provided.";
        case ERR_SENTENCE_LOCKED: return "Sentence is currently locked for editing.";
        case ERR_SENTENCE_INDEX_OUT_OF_RANGE: return "Sentence index out of range.";
        case ERR_WORD_INDEX_OUT_OF_RANGE: return "Word index out of range.";
        case ERR_INTERNAL_SERVER_ERROR: return "Internal server error.";
        case ERR_ACL_FULL: return "Access control list is full.";
        case ERR_USER_NOT_FOUND: return "Target user does not exist.";
        case ERR_FOLDER_NOT_FOUND: return "Folder not found.";
        case ERR_FOLDER_EXISTS: return "Folder already exists.";
        case ERR_INVALID_PATH: return "Invalid path.";
        default: return "Unknown error.";
    }
}
//############## LLM Generated Code #######