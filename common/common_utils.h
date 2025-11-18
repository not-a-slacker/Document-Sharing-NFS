// File: docs++/common/common_utils.h
//############## LLM Generated Code #######
#ifndef COMMON_UTILS_H
#define COMMON_UTILS_H

#include "common.h" // Include common definitions

// --- Word Node Functions ---
WordNode* create_word_node(const char* word);
WordNode* create_newline_node(); // Create a special newline word node
void free_word_list(WordNode* head);

// --- Sentence Node Functions ---
SentenceNode* create_sentence_node();
void add_word_to_sentence(SentenceNode* sentence, const char* word);
void free_sentence_list(SentenceNode* head);
WordNode* get_word_at_index(SentenceNode* sentence, int index);
void insert_word_into_sentence(SentenceNode* sentence, int index, const char* word);
void delete_word_from_sentence(SentenceNode* sentence, int index);
void replace_word_in_sentence(SentenceNode* sentence, int index, const char* new_word);
char* sentence_to_string(SentenceNode* sentence); // Converts sentence to a single string

// --- File Content Functions ---
FileContent* create_file_content();
void add_sentence_to_file(FileContent* file_content, SentenceNode* sentence);
void free_file_content(FileContent* file_content);
SentenceNode* get_sentence_at_index(FileContent* file_content, int index);
void insert_sentence_into_file(FileContent* file_content, int index, SentenceNode* new_sentence);
void delete_sentence_from_file(FileContent* file_content, int index);
// NEW function that removes a node from the list without freeing it.
SentenceNode* unlink_sentence_from_file(FileContent* file_content, int index);
char* file_content_to_string(FileContent* file_content); // Converts entire file content to a single string
FileContent* clone_file_content(FileContent* source); // <-- ADD THIS
int count_words_in_file_content(FileContent* file_content);
int count_chars_in_file_content(FileContent* file_content);

// --- Sentence Segmentation (NEW) ---
// This function will take a raw string and parse it into a linked list of sentences
FileContent* parse_string_to_file_content(const char* raw_content);

// Helper to check if a character is a sentence delimiter (ADD THIS LINE)
int is_sentence_delimiter(char c);

// Helper to count non-delimiter words in a sentence (for WRITE validation)
int count_non_delimiter_words(SentenceNode* sentence);

// Helper to check if a word node is a newline node
int is_newline_node(WordNode* node);

// --- Path Manipulation Utilities (for folder hierarchy) ---
// Normalizes a path (removes redundant slashes, handles relative paths)
void normalize_path(const char* path, char* normalized);
// Gets the parent directory of a path ("folder/subfolder/file" -> "folder/subfolder")
void get_parent_path(const char* path, char* parent);
// Gets the basename of a path ("folder/subfolder/file" -> "file")
void get_basename(const char* path, char* basename);
// Checks if a path is valid (no . or .. or invalid characters)
int is_valid_path(const char* path);
// Joins two paths ("folder", "file" -> "folder/file")
void join_paths(const char* base, const char* name, char* result);

// --- Error Handling Utility ---
const char* get_error_message(ErrorCode code);

#endif // COMMON_UTILS_H
//############## LLM Generated Code #######