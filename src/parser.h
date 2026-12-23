#ifndef H_PARSER_H
#define H_PARSER_H

#include <stddef.h>
#include "lexer.h"

/* Non-owning view into the original source buffer. Keep that buffer alive
 * until the AST has been freed. */
typedef struct {
    const char *start;
    size_t length;
} SourceSlice;

typedef enum {
    AST_PROGRAM,
    AST_FUNCTION,
    AST_PARAMETER,
    AST_BLOCK,
    AST_VARIABLE_DECLARATION,
    AST_ASSIGNMENT,
    AST_RETURN,
    AST_IF,
    AST_WHILE,
    AST_FOR,
    AST_DO_WHILE,
    AST_BREAK,
    AST_CONTINUE,
    AST_GOTO,
    AST_LABEL,
    AST_STRUCT_DECLARATION,
    AST_STRUCT_FIELD,
    AST_TYPEDEF,
    AST_PREPROCESSOR,
    AST_SWITCH,
    AST_FALLTHROUGH,
    AST_CASE,
    AST_TRY,
    AST_EXPRESSION_STATEMENT,
    AST_BINARY_EXPR,
    AST_UNARY_EXPR,
    AST_CALL_EXPR,
    AST_INDEX_EXPR,
    AST_MEMBER_EXPR,
    AST_IDENTIFIER,
    AST_NUMBER,
    AST_STRING,
    AST_CHARACTER,
    AST_LIST,
    AST_ARRAY_INITIALIZER
} ASTNodeType;

typedef struct ASTNode ASTNode;

typedef struct {
    ASTNode **items;
    size_t count;
    size_t capacity;
} ASTNodeList;

struct ASTNode {
    ASTNodeType type;
    union {
        struct { ASTNodeList statements; } program;
        struct {
            SourceSlice return_type;
            SourceSlice name;
            ASTNodeList parameters;
            ASTNode *body;
        } function;
        struct { SourceSlice declared_type; SourceSlice name; } parameter;
        struct { ASTNodeList statements; } block;
        struct {
            SourceSlice name;
            SourceSlice declared_type;
            ASTNode *array_size;
            ASTNode *value;
        } variable_declaration;
        struct { ASTNode *target; TokenType op; ASTNode *value; } assignment;
        struct { ASTNode *value; } return_statement;
        struct { ASTNode *condition; ASTNode *body; ASTNode *else_branch; } if_statement;
        struct { ASTNode *condition; ASTNode *body; } while_statement;
        struct { SourceSlice variable; ASTNode *iterable; ASTNode *body; } for_statement;
        struct { ASTNode *body; ASTNode *condition; } do_while_statement;
        struct { SourceSlice name; } jump;
        struct { SourceSlice name; ASTNode *statement; } label;
        struct { SourceSlice name; ASTNodeList fields; int is_typedef; } struct_declaration;
        struct { SourceSlice name; SourceSlice declared_type; ASTNode *array_size; } struct_field;
        struct { SourceSlice alias; SourceSlice original_type; } typedef_declaration;
        struct { SourceSlice source; } preprocessor;
        struct { ASTNode *expression; ASTNodeList cases; } switch_statement;
        struct { ASTNode *value; ASTNode *body; } case_statement;
        struct { ASTNode *body; SourceSlice error_name; ASTNode *handler; } try_statement;
        struct { ASTNode *expression; } expression_statement;
        struct { TokenType op; ASTNode *left; ASTNode *right; } binary_expr;
        struct { TokenType op; ASTNode *operand; int is_postfix; } unary_expr;
        struct { ASTNode *callee; ASTNodeList arguments; } call_expr;
        struct { ASTNode *object; ASTNode *index; } index_expr;
        struct { ASTNode *object; SourceSlice member; TokenType op; } member_expr;
        struct { SourceSlice name; } identifier;
        struct { SourceSlice value; } literal;
        struct { ASTNodeList elements; } list;
    } as;
};

/* Returns NULL on syntax errors or allocation failure. The token array and
 * source buffer remain caller-owned. AST slices borrow the source buffer. */
ASTNode *parser_parse(const Token *tokens, size_t token_count);
void ast_free(ASTNode *node);

#endif
