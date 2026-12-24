// Bare words: unquoted keys and the values written without quotes. A number or
// a literal ends at a comma, a closing bracket or a comment; any other text is
// a quoteless string that runs to the end of its line, so the choice needs more
// lookahead than the generated lexer has.
#include "tree_sitter/parser.h"

enum TokenType { UNQUOTED_KEY, NUMBER, TRUE_LITERAL, FALSE_LITERAL, NULL_LITERAL, QUOTELESS_STRING, ERROR_SENTINEL };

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

// Consumes one character of a value. Trailing blanks are not part of the token.
static void consume(TSLexer *lexer, Word *word) {
    int32_t c = lexer->lookahead;
    lexer->advance(lexer, false);
    if (is_space(c)) {
        word->space_seen = true;
        return;
    }
    lexer->mark_end(lexer);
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
    bool key = valid_symbols[UNQUOTED_KEY];
    bool value = valid_symbols[QUOTELESS_STRING];
    if (!key && !value) return false;

    while (!lexer->eof(lexer) && is_space(lexer->lookahead)) {
        lexer->advance(lexer, true);
    }
    int32_t first = lexer->lookahead;
    if (lexer->eof(lexer) || is_punctuator(first) || first == '"' || first == '\'' || first == '#') return false;

    Word word = {START, {"true", "false", "null"}, false};
    if (first == '/') {
        consume(lexer, &word);
        if (lexer->lookahead == '/' || lexer->lookahead == '*') return false;
    }

    if (key) {
        // At the start of a document the text may also be a lone value. A number
        // or literal directly before a comment keeps its end at the comment,
        // unless a colon shows that the whole text is a key.
        enum TokenType literal = QUOTELESS_STRING;
        while (!lexer->eof(lexer) && !is_space(lexer->lookahead) && !is_punctuator(lexer->lookahead)) {
            if (value && literal == QUOTELESS_STRING && classify(&word) != QUOTELESS_STRING) {
                int32_t c = lexer->lookahead;
                if (c == '#') {
                    literal = classify(&word);
                } else if (c == '/') {
                    lexer->advance(lexer, false);
                    if (lexer->lookahead == '/' || lexer->lookahead == '*') {
                        literal = classify(&word);
                    } else {
                        lexer->mark_end(lexer);
                        spoil(&word);
                    }
                    continue;
                }
            }
            if (literal == QUOTELESS_STRING) {
                consume(lexer, &word);
            } else {
                lexer->advance(lexer, false);
            }
        }
        if (literal != QUOTELESS_STRING) {
            if (lexer->lookahead != ':') return emit(lexer, valid_symbols, literal);
            lexer->mark_end(lexer);
            return emit(lexer, valid_symbols, UNQUOTED_KEY);
        }
        if (!value) return !comment_follows(lexer) && emit(lexer, valid_symbols, UNQUOTED_KEY);
        bool line_ended = false;
        while (!lexer->eof(lexer) && is_space(lexer->lookahead)) {
            line_ended = line_ended || lexer->lookahead == '\n';
            consume(lexer, &word);
        }
        if (lexer->lookahead == ':') return emit(lexer, valid_symbols, UNQUOTED_KEY);
        if (line_ended) return emit(lexer, valid_symbols, classify(&word));
    }

    while (!lexer->eof(lexer) && lexer->lookahead != '\n') {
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
