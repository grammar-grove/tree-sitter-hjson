// Bare words: unquoted keys and the values written without quotes. A number or
// a literal ends at a comma, a closing bracket or a comment; any other text is
// a quoteless string that runs to the end of its line, so the choice needs more
// lookahead than the generated lexer has.
//
// A document that starts with a bare word is first classified by an empty
// token: a lone value, or an object without braces. As in the reference
// implementation it is an object when it reads as one, and otherwise a single
// value if nothing but comments follows its first line.
#include "tree_sitter/parser.h"

#include <string.h>

enum TokenType {
    UNQUOTED_KEY,
    NUMBER,
    TRUE_LITERAL,
    FALSE_LITERAL,
    NULL_LITERAL,
    QUOTELESS_STRING,
    ROOT_VALUE,
    ROOT_KEY,
    EMPTY_VALUE,
    ERROR_SENTINEL,
};

// Containers nested deeper than this while classifying a document are taken to
// be well formed.
#define MAX_DEPTH 1024

typedef enum {
    START,
    MINUS,
    ZERO,
    INTEGER,
    FRACTION,
    EXPONENT_MARK,
    EXPONENT_SIGN,
    EXPONENT,
    NOT_NUMBER,
} NumberState;

typedef struct {
    NumberState number;
    const char *literals[3];
    bool space_seen;
} Word;

static bool is_space(int32_t c) { return c >= 0 && c <= ' '; }

static bool is_line_end(int32_t c) { return c == '\n' || c == '\r'; }

static bool is_punctuator(int32_t c) { return c == '{' || c == '}' || c == '[' || c == ']' || c == ',' || c == ':'; }

static NumberState next_number_state(NumberState state, int32_t c) {
    bool digit = c >= '0' && c <= '9';
    bool exponent = c == 'e' || c == 'E';
    switch (state) {
        case START:
            if (c == '-') return MINUS;
            // fall through
        case MINUS:
            if (c == '0') return ZERO;
            return digit ? INTEGER : NOT_NUMBER;
        case INTEGER:
            if (digit) return INTEGER;
            // fall through
        case ZERO:
            if (c == '.') return FRACTION;
            return exponent ? EXPONENT_MARK : NOT_NUMBER;
        case FRACTION:
            if (digit) return FRACTION;
            return exponent ? EXPONENT_MARK : NOT_NUMBER;
        case EXPONENT_MARK:
            if (c == '+' || c == '-') return EXPONENT_SIGN;
            // fall through
        case EXPONENT_SIGN:
        case EXPONENT:
            return digit ? EXPONENT : NOT_NUMBER;
        default:
            return NOT_NUMBER;
    }
}

// The text can no longer be a number or a literal.
static void spoil(Word *word) {
    word->number = NOT_NUMBER;
    word->literals[0] = word->literals[1] = word->literals[2] = NULL;
}

static Word new_word(void) { return (Word){START, {"true", "false", "null"}, false}; }

// Adds one character to the text of a value.
static void feed(Word *word, int32_t c) {
    if (is_space(c)) {
        word->space_seen = true;
        return;
    }
    word->number = word->space_seen ? NOT_NUMBER : next_number_state(word->number, c);
    for (unsigned i = 0; i < 3; i++) {
        const char *rest = word->literals[i];
        if (rest) {
            word->literals[i] = !word->space_seen && *rest && c == *rest ? rest + 1 : NULL;
        }
    }
}

// The number or literal that the text read so far spells, else a string.
static enum TokenType classify(const Word *word) {
    NumberState n = word->number;
    if (n == ZERO || n == INTEGER || n == FRACTION || n == EXPONENT) return NUMBER;
    for (unsigned i = 0; i < 3; i++) {
        if (word->literals[i] && !*word->literals[i]) return (enum TokenType)(TRUE_LITERAL + i);
    }
    return QUOTELESS_STRING;
}

// How the lines after a document's first line read so far.
typedef enum { BLANK, SLASH, LINE_COMMENT, BLOCK_COMMENT, BLOCK_STAR, CONTENT } Tail;

// Lookahead over a whole document, which notes whether anything but blanks and
// comments follows its first line.
typedef struct {
    TSLexer *lexer;
    bool past_line;
    Tail tail;
    // A slash that was consumed to find out that it opens no comment.
    bool slash;
} Reader;

static Tail next_tail(Tail tail, int32_t c) {
    switch (tail) {
        case BLANK:
            if (is_space(c)) return BLANK;
            if (c == '#') return LINE_COMMENT;
            return c == '/' ? SLASH : CONTENT;
        case SLASH:
            if (c == '/') return LINE_COMMENT;
            return c == '*' ? BLOCK_COMMENT : CONTENT;
        case LINE_COMMENT:
            return c == '\n' ? BLANK : LINE_COMMENT;
        case BLOCK_COMMENT:
            return c == '*' ? BLOCK_STAR : BLOCK_COMMENT;
        case BLOCK_STAR:
            if (c == '/') return BLANK;
            return c == '*' ? BLOCK_STAR : BLOCK_COMMENT;
        default:
            return CONTENT;
    }
}

static void step(Reader *r) {
    int32_t c = r->lexer->lookahead;
    if (r->past_line) r->tail = next_tail(r->tail, c);
    r->past_line = r->past_line || is_line_end(c);
    r->lexer->advance(r->lexer, false);
}

static bool at_end(const Reader *r) { return r->lexer->eof(r->lexer); }

// Skips a comment from its "#", or from the second character of "//" or "/*".
static bool skip_comment(Reader *r) {
    bool block = r->lexer->lookahead == '*';
    step(r);
    bool star = false;
    while (!at_end(r) && (block || r->lexer->lookahead != '\n')) {
        int32_t c = r->lexer->lookahead;
        step(r);
        if (block && star && c == '/') return true;
        star = c == '*';
    }
    return !block;
}

// Skips blanks and comments. Returns the character that follows, 0 at the end
// or -1 after an unclosed comment.
static int32_t skip_blanks(Reader *r) {
    while (!r->slash && !at_end(r)) {
        int32_t c = r->lexer->lookahead;
        if (is_space(c)) {
            step(r);
        } else if (c == '#') {
            skip_comment(r);
        } else if (c == '/') {
            step(r);
            if (!at_end(r) && (r->lexer->lookahead == '/' || r->lexer->lookahead == '*')) {
                if (!skip_comment(r)) return -1;
            } else {
                r->slash = true;
            }
        } else {
            return c;
        }
    }
    return r->slash ? '/' : 0;
}

static bool read_string(Reader *r, int32_t quote, bool multiline) {
    step(r);
    if (r->lexer->lookahead == quote) {
        step(r);
        if (!multiline || quote != '\'' || r->lexer->lookahead != quote) return true;
        step(r);
        for (unsigned quotes = 0; !at_end(r);) {
            quotes = r->lexer->lookahead == '\'' ? quotes + 1 : 0;
            step(r);
            if (quotes == 3) return true;
        }
        return false;
    }
    while (!at_end(r) && !is_line_end(r->lexer->lookahead)) {
        int32_t c = r->lexer->lookahead;
        step(r);
        if (c == quote) return true;
        if (c != '\\') continue;
        int32_t escaped = r->lexer->lookahead;
        if (escaped == 0 || escaped > '~' || !strchr("\"'\\/bfnrtu", (char)escaped)) return false;
        step(r);
        for (unsigned i = 0; escaped == 'u' && i < 4; i++) {
            int32_t h = r->lexer->lookahead;
            if (h == 0 || h > '~' || !strchr("0123456789abcdefABCDEF", (char)h)) return false;
            step(r);
        }
    }
    return false;
}

// Reads a member's key and its colon.
static bool read_key(Reader *r, int32_t first) {
    if (first == '"' || first == '\'') {
        if (!read_string(r, first, false) || skip_blanks(r) != ':') return false;
    } else {
        if (first <= 0 || is_punctuator(first)) return false;
        r->slash = false;
        while (!at_end(r) && !is_space(r->lexer->lookahead) && !is_punctuator(r->lexer->lookahead)) {
            step(r);
        }
        while (!at_end(r) && is_space(r->lexer->lookahead)) {
            step(r);
        }
        if (r->lexer->lookahead != ':') return false;
    }
    step(r);
    return true;
}

// Reads a value that is not an object or an array.
static bool read_scalar(Reader *r, int32_t first) {
    if (first == '"' || first == '\'') return read_string(r, first, true);
    if (first == 0) return true;
    if (first < 0 || is_punctuator(first)) return false;
    Word word = new_word();
    if (r->slash) feed(&word, '/');
    r->slash = false;
    while (!at_end(r) && !is_line_end(r->lexer->lookahead)) {
        int32_t c = r->lexer->lookahead;
        if (classify(&word) != QUOTELESS_STRING) {
            if (c == ',' || c == '}' || c == ']' || c == '#') break;
            if (c == '/') {
                step(r);
                if (r->lexer->lookahead == '/' || r->lexer->lookahead == '*') {
                    skip_comment(r);
                    break;
                }
                spoil(&word);
                continue;
            }
        }
        feed(&word, c);
        step(r);
    }
    return true;
}

// Whether the text after the first key's colon completes an object without
// braces. Also true once the document can no longer be a lone value, and at an
// unclosed comment, which is an error either way.
static bool reads_as_object(Reader *r) {
    uint8_t arrays[MAX_DEPTH / 8] = {0};
    unsigned depth = 0;
    for (;;) {
        // A value comes next.
        int32_t c = skip_blanks(r);
        if (c < 0) return true;
        bool opened = c == '{' || c == '[';
        if (opened) {
            if (depth == MAX_DEPTH) return true;
            uint8_t bit = (uint8_t)(1u << (depth % 8));
            arrays[depth / 8] = c == '[' ? arrays[depth / 8] | bit : arrays[depth / 8] & (uint8_t)~bit;
            depth++;
            step(r);
        } else if (!read_scalar(r, c)) {
            return false;
        }
        // Then closing brackets, up to the next member or element.
        for (;;) {
            if (r->tail == CONTENT) return true;
            c = skip_blanks(r);
            if (!opened && c == ',') {
                step(r);
                c = skip_blanks(r);
            }
            if (c < 0) return true;
            if (depth == 0) {
                if (c == 0) return true;
                if (!read_key(r, c)) return false;
                break;
            }
            if (c == 0) return false;
            bool array = arrays[(depth - 1) / 8] & (1u << ((depth - 1) % 8));
            if (c != (array ? ']' : '}')) {
                if (!array && !read_key(r, c)) return false;
                break;
            }
            step(r);
            depth--;
            opened = false;
        }
    }
}

// Classifies a document by its first bare word and what follows it.
static enum TokenType read_document(TSLexer *lexer) {
    Reader r = {lexer, false, BLANK, false};
    while (!at_end(&r) && !is_space(lexer->lookahead) && !is_punctuator(lexer->lookahead)) {
        step(&r);
    }
    while (!at_end(&r) && is_space(lexer->lookahead)) {
        step(&r);
    }
    if (lexer->lookahead != ':') return ROOT_VALUE;
    if (r.past_line) return ROOT_KEY;
    step(&r);
    if (reads_as_object(&r)) return ROOT_KEY;
    // Not an object: a lone value if only comments follow the first line.
    while (!at_end(&r) && r.tail != CONTENT) {
        step(&r);
    }
    return r.tail == CONTENT || r.tail == SLASH ? ROOT_KEY : ROOT_VALUE;
}

// Whether a comment comes next, which may not separate an unquoted key from
// its colon.
static bool comment_follows(TSLexer *lexer) {
    while (!lexer->eof(lexer) && is_space(lexer->lookahead)) {
        lexer->advance(lexer, false);
    }
    if (lexer->lookahead == '#') return true;
    if (lexer->lookahead != '/') return false;
    lexer->advance(lexer, false);
    return lexer->lookahead == '/' || lexer->lookahead == '*';
}

// Consumes one character of a value. Trailing blanks are not part of the token.
static void consume(TSLexer *lexer, Word *word) {
    int32_t c = lexer->lookahead;
    lexer->advance(lexer, false);
    feed(word, c);
    if (!is_space(c)) lexer->mark_end(lexer);
}

// Whether a quoted string is never closed. The generated lexer alone would read
// three open quotes as two strings, and would let a comment on a later line
// carry an ordinary string over the line break.
static bool unclosed_string(TSLexer *lexer) {
    int32_t quote = lexer->lookahead;
    lexer->advance(lexer, false);
    if (lexer->lookahead == quote) {
        lexer->advance(lexer, false);
        if (quote != '\'' || lexer->lookahead != quote) return false;
        lexer->advance(lexer, false);
        lexer->mark_end(lexer);
        for (unsigned quotes = 0; !lexer->eof(lexer);) {
            quotes = lexer->lookahead == '\'' ? quotes + 1 : 0;
            lexer->advance(lexer, false);
            if (quotes == 3) return false;
        }
        return true;
    }
    lexer->mark_end(lexer);
    while (!lexer->eof(lexer) && !is_line_end(lexer->lookahead)) {
        int32_t c = lexer->lookahead;
        lexer->advance(lexer, false);
        if (c == quote) return false;
        if (c == '\\' && !is_line_end(lexer->lookahead)) lexer->advance(lexer, false);
    }
    return true;
}

static bool emit(TSLexer *lexer, const bool *valid_symbols, enum TokenType type) {
    lexer->result_symbol = type;
    return valid_symbols[type];
}

void *tree_sitter_hjson_external_scanner_create(void) { return NULL; }

void tree_sitter_hjson_external_scanner_destroy(void *payload) {}

unsigned tree_sitter_hjson_external_scanner_serialize(void *payload, char *buffer) { return 0; }

void tree_sitter_hjson_external_scanner_deserialize(void *payload, const char *buffer, unsigned length) {}

bool tree_sitter_hjson_external_scanner_scan(void *payload, TSLexer *lexer, const bool *valid_symbols) {
    if (valid_symbols[ERROR_SENTINEL]) return false;
    bool root = valid_symbols[ROOT_VALUE];
    bool key = valid_symbols[UNQUOTED_KEY];
    if (!key && !valid_symbols[QUOTELESS_STRING]) return false;

    while (!lexer->eof(lexer) && is_space(lexer->lookahead)) {
        lexer->advance(lexer, true);
    }
    // A member without a value at the end of an object without braces.
    if (valid_symbols[EMPTY_VALUE] && lexer->eof(lexer)) return emit(lexer, valid_symbols, EMPTY_VALUE);
    int32_t first = lexer->lookahead;
    if (first == '"' || first == '\'') {
        if (!unclosed_string(lexer)) return false;
        // No rule takes this token, so it is a parse error.
        lexer->result_symbol = ERROR_SENTINEL;
        return true;
    }
    if (lexer->eof(lexer) || is_punctuator(first) || first == '#') return false;

    lexer->mark_end(lexer);
    Word word = new_word();
    if (first == '/') {
        if (root) {
            lexer->advance(lexer, false);
        } else {
            consume(lexer, &word);
        }
        if (lexer->lookahead == '/' || lexer->lookahead == '*') return false;
    }
    if (root) return emit(lexer, valid_symbols, read_document(lexer));

    if (key) {
        while (!lexer->eof(lexer) && !is_space(lexer->lookahead) && !is_punctuator(lexer->lookahead)) {
            consume(lexer, &word);
        }
        return !comment_follows(lexer) && emit(lexer, valid_symbols, UNQUOTED_KEY);
    }

    while (!lexer->eof(lexer) && !is_line_end(lexer->lookahead)) {
        int32_t c = lexer->lookahead;
        enum TokenType type = classify(&word);
        if (type != QUOTELESS_STRING) {
            if (c == ',' || c == '}' || c == ']' || c == '#') return emit(lexer, valid_symbols, type);
            if (c == '/') {
                lexer->advance(lexer, false);
                if (lexer->lookahead == '/' || lexer->lookahead == '*') return emit(lexer, valid_symbols, type);
                lexer->mark_end(lexer);
                spoil(&word);
                continue;
            }
        }
        consume(lexer, &word);
    }
    return emit(lexer, valid_symbols, classify(&word));
}
