#include "lexer.h"



#include <ctype.h>

#include <stdio.h>

#include <stdlib.h>
#include <stdint.h>

#include <string.h>



typedef struct {

    const char *source;

    size_t position;

    size_t line;

    size_t column;



    size_t *indent_stack;

    size_t indent_count;

    size_t indent_capacity;



    Token *tokens;

    size_t token_count;

    size_t token_capacity;



    int at_line_start;

} Lexer;



static char current_char(const Lexer *lexer)

{

    return lexer->source[lexer->position];

}



static char peek_char(const Lexer *lexer, size_t offset)

{

    return lexer->source[lexer->position + offset];

}



static void advance(Lexer *lexer)

{

    if (current_char(lexer) == '\n') {

        lexer->line++;

        lexer->column = 1;

    } else {

        lexer->column++;

    }

    lexer->position++;

}



static int emit_token(Lexer *lexer, TokenType type,

                      const char *start, size_t length,

                      size_t line, size_t column)

{

    if (lexer->token_count == lexer->token_capacity) {

        if (lexer->token_capacity > SIZE_MAX / 2)
            return 0;

        size_t new_capacity = lexer->token_capacity ? lexer->token_capacity * 2 : 16;
        if (new_capacity > SIZE_MAX / sizeof(*lexer->tokens))
            return 0;

        Token *new_tokens = realloc(lexer->tokens, new_capacity * sizeof(*new_tokens));

        if (!new_tokens)

            return 0;

        lexer->tokens = new_tokens;

        lexer->token_capacity = new_capacity;

    }



    lexer->tokens[lexer->token_count++] = (Token) {

        .type = type,

        .start = start,

        .length = length,

        .line = line,

        .column = column

    };

    return 1;

}



static int is_keyword(const char *start, size_t length)

{

    static const char *const keywords[] = {

        "int", "char", "float", "double", "void", "bool", "string",

        "short", "long", "signed", "unsigned", "const", "volatile",

        "static", "extern", "struct", "union", "enum", "typedef",

        "return", "if", "elif", "else", "while", "for", "in",

        "range", "switch", "case", "default", "break", "continue",

        "fallthrough", "do", "try", "catch", "goto", "true", "false", "NULL"

    };



    for (size_t i = 0; i < sizeof(keywords) / sizeof(keywords[0]); i++) {

        if (strlen(keywords[i]) == length &&

strncmp(start, keywords[i], length) == 0)

            return 1;

    }

    return 0;

}



static int scan_identifier(Lexer *lexer)

{

    const char *start = lexer->source + lexer->position;

    size_t line = lexer->line;

    size_t column = lexer->column;



    while (isalnum((unsigned char)current_char(lexer)) || current_char(lexer) == '_')

advance(lexer);



    size_t length = (size_t)((lexer->source + lexer->position) - start);

    TokenType type = is_keyword(start, length) ? TOKEN_KEYWORD : TOKEN_IDENTIFIER;

    return emit_token(lexer, type, start, length, line, column);

}



static int scan_number(Lexer *lexer)

{

    const char *start = lexer->source + lexer->position;

    size_t line = lexer->line;

    size_t column = lexer->column;



    while (isdigit((unsigned char)current_char(lexer)))

advance(lexer);



    if (current_char(lexer) == '.' && isdigit((unsigned char)peek_char(lexer, 1))) {

advance(lexer);

        while (isdigit((unsigned char)current_char(lexer)))

advance(lexer);

    }



    if (current_char(lexer) == 'e' || current_char(lexer) == 'E') {

advance(lexer);

        if (current_char(lexer) == '+' || current_char(lexer) == '-')

advance(lexer);

        if (!isdigit((unsigned char)current_char(lexer))) {

fprintf(stderr, "Lexer error at %zu:%zu: invalid exponent\n", line, column);

            return 0;

        }

        while (isdigit((unsigned char)current_char(lexer)))

advance(lexer);

    }



    if (isalpha((unsigned char)current_char(lexer)) || current_char(lexer) == '_') {

fprintf(stderr, "Lexer error at %zu:%zu: invalid numeric literal\n", line, column);

        return 0;

    }



    return emit_token(lexer, TOKEN_NUMBER, start,

                      (size_t)((lexer->source + lexer->position) - start), line, column);

}



static int scan_quoted(Lexer *lexer, char quote, TokenType type)

{

    size_t line = lexer->line;

    size_t column = lexer->column;

advance(lexer); /* opening quote */

    const char *start = lexer->source + lexer->position;



    while (current_char(lexer) != quote && current_char(lexer) != '\0' &&

current_char(lexer) != '\n') {

        if (current_char(lexer) == '\\') {

advance(lexer);

            if (current_char(lexer) == '\0' || current_char(lexer) == '\n')

                break;

        }

advance(lexer);

    }



    if (current_char(lexer) != quote) {

fprintf(stderr, "Lexer error at %zu:%zu: unterminated literal\n", line, column);

        return 0;

    }



    size_t length = (size_t)((lexer->source + lexer->position) - start);

    if (type == TOKEN_CHARACTER && length == 0) {

fprintf(stderr, "Lexer error at %zu:%zu: empty character literal\n", line, column);

        return 0;

    }



advance(lexer); /* closing quote */

    return emit_token(lexer, type, start, length, line, column);

}



static int scan_operator(Lexer *lexer)

{

    const char *start = lexer->source + lexer->position;

    size_t line = lexer->line;

    size_t column = lexer->column;

    char c = current_char(lexer);

    char n = peek_char(lexer, 1);

    TokenType type;

    size_t length = 1;



#define MATCH2(a, b, tok) if (c == (a) && n == (b)) { type = (tok); length = 2; goto done; }



MATCH2('+', '+', TOKEN_INCREMENT)

MATCH2('-', '-', TOKEN_DECREMENT)

MATCH2('-', '>', TOKEN_ARROW)

MATCH2('+', '=', TOKEN_PLUS_ASSIGN)

MATCH2('-', '=', TOKEN_MINUS_ASSIGN)

MATCH2('*', '=', TOKEN_MULTIPLY_ASSIGN)

MATCH2('/', '=', TOKEN_DIVIDE_ASSIGN)

MATCH2('=', '=', TOKEN_EQUAL)

MATCH2('!', '=', TOKEN_NOT_EQUAL)

MATCH2('<', '=', TOKEN_LESS_EQUAL)

MATCH2('>', '=', TOKEN_GREATER_EQUAL)

MATCH2('&', '&', TOKEN_LOGICAL_AND)

MATCH2('|', '|', TOKEN_LOGICAL_OR)

MATCH2('<', '<', TOKEN_SHIFT_LEFT)

MATCH2('>', '>', TOKEN_SHIFT_RIGHT)



    switch (c) {

        case '+': type = TOKEN_PLUS; break;

        case '-': type = TOKEN_MINUS; break;

        case '*': type = TOKEN_MULTIPLY; break;

        case '/': type = TOKEN_DIVIDE; break;

        case '%': type = TOKEN_MODULO; break;

        case '=': type = TOKEN_ASSIGN; break;

        case '<': type = TOKEN_LESS; break;

        case '>': type = TOKEN_GREATER; break;

        case '!': type = TOKEN_LOGICAL_NOT; break;

        case '&': type = TOKEN_BITWISE_AND; break;

        case '|': type = TOKEN_BITWISE_OR; break;

        case '^': type = TOKEN_BITWISE_XOR; break;

        case '~': type = TOKEN_BITWISE_NOT; break;

        case ':': type = TOKEN_COLON; break;

        case ',': type = TOKEN_COMMA; break;

        case '.': type = TOKEN_DOT; break;

        case '(': type = TOKEN_LEFT_PAREN; break;

        case ')': type = TOKEN_RIGHT_PAREN; break;

        case '[': type = TOKEN_LEFT_BRACKET; break;

        case ']': type = TOKEN_RIGHT_BRACKET; break;

        case '{': type = TOKEN_LEFT_BRACE; break;

        case '}': type = TOKEN_RIGHT_BRACE; break;

        case '#': type = TOKEN_HASH; break;

        default:

fprintf(stderr, "Lexer error at %zu:%zu: unexpected character '%c'\n",

                    line, column, c);

            return 0;

    }



done:

    for (size_t i = 0; i < length; i++)

advance(lexer);

    return emit_token(lexer, type, start, length, line, column);

#undef MATCH2

}



static int emit_indentation(Lexer *lexer)

{

    size_t indentation = 0;

    size_t line = lexer->line;

    size_t column = lexer->column;



    while (current_char(lexer) == ' ' || current_char(lexer) == '\t') {

        indentation += current_char(lexer) == '\t' ? 4 : 1;

advance(lexer);

    }



    /* Blank lines and comment-only lines do not affect indentation. */

    if (current_char(lexer) == '\n' || current_char(lexer) == '\0' ||

        (current_char(lexer) == '/' && peek_char(lexer, 1) == '/'))

        return 1;



    size_t current = lexer->indent_stack[lexer->indent_count - 1];

    if (indentation > current) {

        if (lexer->indent_count == lexer->indent_capacity) {

            if (lexer->indent_capacity > SIZE_MAX / 2)
                return 0;

            size_t new_capacity = lexer->indent_capacity * 2;
            if (new_capacity > SIZE_MAX / sizeof(*lexer->indent_stack))
                return 0;

            size_t *new_stack = realloc(lexer->indent_stack,
                                        new_capacity * sizeof(*new_stack));

            if (!new_stack)

                return 0;

            lexer->indent_stack = new_stack;

            lexer->indent_capacity = new_capacity;

        }

        lexer->indent_stack[lexer->indent_count++] = indentation;

        return emit_token(lexer, TOKEN_INDENT, NULL, 0, line, column);

    }



    while (indentation < current) {
        if (lexer->indent_count <= 1) {
            fprintf(stderr,
                    "Lexer error at %zu:%zu: invalid indentation stack\n",
                    line, column);
            return 0;
        }

        lexer->indent_count--;
        current = lexer->indent_stack[lexer->indent_count - 1];

        if (!emit_token(lexer, TOKEN_DEDENT, NULL, 0, line, column))
            return 0;
    }



    if (indentation != current) {

fprintf(stderr, "Lexer error at %zu:%zu: inconsistent indentation\n", line, column);

        return 0;

    }

    return 1;

}



Token *lexer_tokenize(const char *source, size_t *token_count)

{

    if (!source || !token_count)

        return NULL;



    Lexer lexer = {0};

    lexer.source = source;

    lexer.line = 1;

    lexer.column = 1;

    lexer.at_line_start = 1;

    lexer.indent_capacity = 8;

    lexer.indent_stack = malloc(lexer.indent_capacity * sizeof(*lexer.indent_stack));

    if (!lexer.indent_stack)

        return NULL;

    lexer.indent_stack[0] = 0;

    lexer.indent_count = 1;



    int success = 1;

    while (current_char(&lexer) != '\0') {

        if (lexer.at_line_start) {

            if (!emit_indentation(&lexer)) { success = 0; break; }

            lexer.at_line_start = 0;



            if (current_char(&lexer) == '\n') {

                const char *start = lexer.source + lexer.position;

                size_t line = lexer.line, column = lexer.column;

advance(&lexer);

                if (!emit_token(&lexer, TOKEN_NEWLINE, start, 1, line, column)) {

                    success = 0; break;

                }

                lexer.at_line_start = 1;

                continue;

            }

            if (current_char(&lexer) == '\0')

                break;

        }



        char c = current_char(&lexer);

        if (c == ' ' || c == '\t') {

advance(&lexer);

            continue;

        }

        if (c == '/' && peek_char(&lexer, 1) == '/') {

            while (current_char(&lexer) != '\0' && current_char(&lexer) != '\n')

advance(&lexer);

            continue;

        }

        if (c == '\n') {

            const char *start = lexer.source + lexer.position;

            size_t line = lexer.line, column = lexer.column;

advance(&lexer);

            if (!emit_token(&lexer, TOKEN_NEWLINE, start, 1, line, column)) {

                success = 0; break;

            }

            lexer.at_line_start = 1;

            continue;

        }

        if (isalpha((unsigned char)c) || c == '_')

            success = scan_identifier(&lexer);

        else if (isdigit((unsigned char)c))

            success = scan_number(&lexer);

        else if (c == '"')

            success = scan_quoted(&lexer, '"', TOKEN_STRING);

        else if (c == '\'')

            success = scan_quoted(&lexer, '\'', TOKEN_CHARACTER);

        else

            success = scan_operator(&lexer);



        if (!success)

            break;

    }



    while (success && lexer.indent_count > 1) {

        lexer.indent_count--;

        success = emit_token(&lexer, TOKEN_DEDENT, NULL, 0, lexer.line, lexer.column);

    }

    if (success)

        success = emit_token(&lexer, TOKEN_EOF, NULL, 0, lexer.line, lexer.column);



free(lexer.indent_stack);

    if (!success) {

free(lexer.tokens);

        return NULL;

    }



    *token_count = lexer.token_count;

    return lexer.tokens;

}
