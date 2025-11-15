// File: docs++/common/common_utils.c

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
    if (!sentence || index < 0 || index >= sentence->word_count) {
        return NULL;
    }
    WordNode* current = sentence->head_word;
    for (int i = 0; i < index; i++) {
        current = current->next;
    }
    return current;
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
    } else { // Insert at middle or tail
        WordNode* current = sentence->head_word;
        // Traverse to the node *before* the insertion point
        for (int i = 0; i < index - 1; i++) {
            current = current->next;
        }
        newNode->next = current->next;
        current->next = newNode;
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

    // Estimate initial buffer size (sum of word lengths + spaces + delimiter)
    size_t buffer_size = 0;
    WordNode* current_word = sentence->head_word;
    while (current_word) {
        buffer_size += strlen(current_word->word) + 1; // +1 for space
        current_word = current_word->next;
    }
    if (buffer_size > 0) buffer_size--; // Remove last extra space

    char* result = (char*)malloc(buffer_size + 2); // +1 for delimiter, +1 for null terminator
    if (!result) {
        perror("Failed to allocate sentence string");
        return strdup("");
    }
    result[0] = '\0';

    current_word = sentence->head_word;
    while (current_word) {
        strcat(result, current_word->word);
        if (current_word->next) {
            strcat(result, " ");
        }
        current_word = current_word->next;
    }
    // Add a period if the sentence doesn't end with one (for consistency when reconstructing)
    // This logic might need refinement based on exact "sentence" definition.
    // For now, let's assume the parsing logic ensures delimiters are part of words.
    // The problem states: "A sentence is defined as a sequence of words ending with a period (.), exclamation mark (!), or question mark (?)".
    // This means the delimiter is the *last character* of the *last word*.
    // So, we don't need to add one here if the parsing is correct.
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
    size_t total_len = 0;
    SentenceNode* current_sentence = file_content->head_sentence;
    while (current_sentence) {
        WordNode* current_word = current_sentence->head_word;
        while (current_word) {
            total_len += strlen(current_word->word);
            if (current_word->next) { // Space between words
                total_len++;
            }
            current_word = current_word->next;
        }
        if (current_sentence->next) { // Newline between sentences
            total_len++;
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
        free(sentence_str); // Free the temporary string

        if (current_sentence->next) {
        strcat(result, " "); // Add a space between sentences
}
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
        count += current_sentence->word_count;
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

FileContent* parse_string_to_file_content(const char* raw_content) {
    FileContent* file_content = create_file_content();
    if (!file_content) return NULL;

    if (!raw_content || strlen(raw_content) == 0) {
        return file_content; // Return empty content
    }

    char* content_copy = strdup(raw_content);
    if (!content_copy) {
        perror("Failed to duplicate content for parsing");
        free_file_content(file_content);
        return NULL;
    }

    SentenceNode* current_sentence = create_sentence_node();
    if (!current_sentence) {
        free(content_copy);
        free_file_content(file_content);
        return NULL;
    }

    char* word_saveptr;
    char* word_token = strtok_r(content_copy, " \n\t", &word_saveptr);
    int last_token_ended_sentence = 0; // <-- NEW FLAG

    while (word_token != NULL) {
        last_token_ended_sentence = 0; // Reset flag for each new token
        if (strlen(word_token) > 0) {
            add_word_to_sentence(current_sentence, word_token);

            char last_char = word_token[strlen(word_token) - 1];
            if (is_sentence_delimiter(last_char)) {
                add_sentence_to_file(file_content, current_sentence);
                current_sentence = create_sentence_node();
                if (!current_sentence) {
                    free(content_copy);
                    free_file_content(file_content);
                    return NULL;
                }
                last_token_ended_sentence = 1; // <-- SET FLAG
            }
        }
        word_token = strtok_r(NULL, " \n\t", &word_saveptr);
    }

    // --- NEW, CORRECTED FINAL LOGIC ---
    // If the last token we saw ended a sentence, then the current_sentence is a valid,
    // new (but empty) sentence that we must keep.
    // Also, keep the current_sentence if it has content (for files that don't end with a delimiter).
    if (last_token_ended_sentence || current_sentence->head_word != NULL) {
        add_sentence_to_file(file_content, current_sentence);
    } else {
        // Otherwise, the original string was empty or only whitespace. Free the unused node.
        pthread_mutex_destroy(&current_sentence->lock);
        free(current_sentence);
    }
    // --- END OF NEW LOGIC ---

    free(content_copy);
    return file_content;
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
        default: return "Unknown error.";
    }
}