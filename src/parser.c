#include "parser.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {
    const Token *tokens;
    size_t token_count;
    size_t position;
    size_t errors;
    int fatal;
    int depth;
} Parser;

static ASTNode *parse_expression(Parser *parser, int min_precedence);

static ASTNode *parse_statement(Parser *parser);

static ASTNode *parse_block(Parser *parser);

static const Token *current_token(const Parser *parser)
{
    if (parser->position >= parser->token_count)
        return NULL;
    return &parser->tokens[parser->position];
}

static const Token *peek_token(const Parser *parser, size_t offset)
{
    if (offset > parser->token_count - (parser->position < parser->token_count ? parser->position : parser->token_count))
        return NULL;
    size_t index = parser->position + offset;
    return index < parser->token_count ? &parser->tokens[index] : NULL;
}

static const Token *advance(Parser *parser)
{
    const Token *token = current_token(parser);
    if (token && token->type != TOKEN_EOF)
        parser->position++;
    return token;
}

static int match(Parser *parser, TokenType type)
{
    const Token *token = current_token(parser);
    if (!token || token->type != type)
        return 0;
    advance(parser);
    return 1;
}

static int token_is(const Token *token, const char *text)
{
    return token && token->length == strlen(text) && memcmp(token->start, text, token->length) == 0;
}

static void parser_error(Parser *parser, const Token *token, const char *message)
{
    parser->errors++;
    if (token)
        fprintf(stderr, "Parser error at %zu:%zu: %s\n", token->line, token->column, message);
    else
        fprintf(stderr, "Parser error: %s\n", message);
}

static ASTNode *ast_new(Parser *parser, ASTNodeType type)
{
    ASTNode *node = calloc(1, sizeof(*node));
    if (!node) {
        parser->fatal = 1;
        parser_error(parser, current_token(parser), "out of memory");
        return NULL;
    }
    node->type = type;
    return node;
}

static int list_push(Parser *parser, ASTNodeList *list, ASTNode *node)
{
    if (list->count == list->capacity) {
        size_t capacity = list->capacity ? list->capacity * 2 : 8;
        if (capacity < list->capacity || capacity > SIZE_MAX / sizeof(*list->items)) {
            parser->fatal = 1;
            parser_error(parser, current_token(parser), "AST list is too large");
            return 0;
        }
        ASTNode **items = realloc(list->items, capacity * sizeof(*items));
        if (!items) {
            parser->fatal = 1;
            parser_error(parser, current_token(parser), "out of memory");
            return 0;
        }
        list->items = items;
        list->capacity = capacity;
    }
    list->items[list->count++] = node;
    return 1;
}

static SourceSlice token_slice(const Token *token)
{
    SourceSlice slice = {0};
    if (token) {
        slice.start = token->start;
        slice.length = token->length;
    }
    return slice;
}

void ast_free(ASTNode *node)
{
    if (!node)
        return;
    switch (node->type) {
    case AST_PROGRAM:
        for (size_t i = 0; i < node->as.program.statements.count; i++) ast_free(node->as.program.statements.items[i]);
        free(node->as.program.statements.items);
        break;
    case AST_FUNCTION:
        for (size_t i = 0; i < node->as.function.parameters.count; i++) ast_free(node->as.function.parameters.items[i]);
        free(node->as.function.parameters.items);
        ast_free(node->as.function.body);
        break;
    case AST_BLOCK:
        for (size_t i = 0; i < node->as.block.statements.count; i++) ast_free(node->as.block.statements.items[i]);
        free(node->as.block.statements.items);
        break;
    case AST_VARIABLE_DECLARATION:
        ast_free(node->as.variable_declaration.array_size);
        ast_free(node->as.variable_declaration.value);
        break;
    case AST_ASSIGNMENT:
        ast_free(node->as.assignment.target);
        ast_free(node->as.assignment.value);
        break;
    case AST_RETURN: ast_free(node->as.return_statement.value); break;
    case AST_IF:
        ast_free(node->as.if_statement.condition);
        ast_free(node->as.if_statement.body);
        ast_free(node->as.if_statement.else_branch);
        break;
    case AST_WHILE:
        ast_free(node->as.while_statement.condition);
        ast_free(node->as.while_statement.body);
        break;
    case AST_FOR:
        ast_free(node->as.for_statement.iterable);
        ast_free(node->as.for_statement.body);
        break;
    case AST_DO_WHILE:
        ast_free(node->as.do_while_statement.body);
        ast_free(node->as.do_while_statement.condition);
        break;
    case AST_LABEL: ast_free(node->as.label.statement); break;
    case AST_STRUCT_DECLARATION:
        for (size_t i = 0; i < node->as.struct_declaration.fields.count; i++) ast_free(node->as.struct_declaration.fields.items[i]);
        free(node->as.struct_declaration.fields.items);
        break;
    case AST_PREPROCESSOR:
    case AST_FALLTHROUGH:
        break;
    case AST_SWITCH:
        ast_free(node->as.switch_statement.expression);
        for (size_t i = 0; i < node->as.switch_statement.cases.count; i++) ast_free(node->as.switch_statement.cases.items[i]);
        free(node->as.switch_statement.cases.items);
        break;
    case AST_CASE:
        ast_free(node->as.case_statement.value);
        ast_free(node->as.case_statement.body);
        break;
    case AST_TRY:
        ast_free(node->as.try_statement.body);
        ast_free(node->as.try_statement.handler);
        break;
    case AST_EXPRESSION_STATEMENT: ast_free(node->as.expression_statement.expression); break;
    case AST_BINARY_EXPR:
        ast_free(node->as.binary_expr.left);
        ast_free(node->as.binary_expr.right);
        break;
    case AST_UNARY_EXPR: ast_free(node->as.unary_expr.operand); break;
    case AST_CALL_EXPR:
        ast_free(node->as.call_expr.callee);
        for (size_t i = 0; i < node->as.call_expr.arguments.count; i++) ast_free(node->as.call_expr.arguments.items[i]);
        free(node->as.call_expr.arguments.items);
        break;
    case AST_INDEX_EXPR:
        ast_free(node->as.index_expr.object);
        ast_free(node->as.index_expr.index);
        break;
    case AST_MEMBER_EXPR: ast_free(node->as.member_expr.object); break;
    case AST_LIST:
    case AST_ARRAY_INITIALIZER:
        for (size_t i = 0; i < node->as.list.elements.count; i++) ast_free(node->as.list.elements.items[i]);
        free(node->as.list.elements.items);
        break;
    case AST_STRUCT_FIELD:
        ast_free(node->as.struct_field.array_size);
        break;
    case AST_PARAMETER:
    case AST_TYPEDEF:
    case AST_BREAK:
    case AST_CONTINUE:
    case AST_GOTO:
    case AST_IDENTIFIER:
    case AST_NUMBER:
    case AST_STRING:
    case AST_CHARACTER:
        break;
    }
    free(node);
}

static int token_in(const Token *token, const char *const *words, size_t count)
{
    if (!token) return 0;
    for (size_t i = 0; i < count; i++)
        if (token_is(token, words[i])) return 1;
    return 0;
}

static int is_type_modifier(const Token *token)
{
    static const char *const words[] = {
        "const", "volatile", "static", "extern", "signed", "unsigned",
        "short", "long"
    };
    return token && token->type == TOKEN_KEYWORD &&
    token_in(token, words, sizeof(words) / sizeof(words[0]));
}

static int is_builtin_type_word(const Token *token)
{
    static const char *const words[] = {
        "void", "char", "int", "float", "double", "bool", "string",
        "size_t", "uint8_t", "uint16_t", "uint32_t", "uint64_t",
        "int8_t", "int16_t", "int32_t", "int64_t"
    };
    return token && token_in(token, words, sizeof(words) / sizeof(words[0]));
}

static int is_type_start(const Token *token)
{
    return is_builtin_type_word(token) || is_type_modifier(token) ||
    (token && token->type == TOKEN_KEYWORD &&
    (token_is(token, "struct") || token_is(token, "union") || token_is(token, "enum"))) ||
    (token && token->type == TOKEN_IDENTIFIER);
}

static size_t scan_type_end(const Parser *parser, size_t start)
{
    if (start >= parser->token_count) return start;
    const Token *first = &parser->tokens[start];
    if (first->type == TOKEN_IDENTIFIER) {
        size_t i = start + 1;
        while (i < parser->token_count &&
            (token_is(&parser->tokens[i], "const") ||
        token_is(&parser->tokens[i], "volatile"))) i++;
        while (i < parser->token_count && parser->tokens[i].type == TOKEN_MULTIPLY) {
            i++;
            while (i < parser->token_count &&
                (token_is(&parser->tokens[i], "const") ||
            token_is(&parser->tokens[i], "volatile"))) i++;
        }
        return i;
    }
    if (first->type != TOKEN_KEYWORD) return start;
    size_t i = start;
    int saw_modifier = 0;
    int custom_type_after_qualifier = 1;
    while (i < parser->token_count && is_type_modifier(&parser->tokens[i])) {
        saw_modifier = 1;
        if (!token_is(&parser->tokens[i], "const") &&
            !token_is(&parser->tokens[i], "volatile"))
            custom_type_after_qualifier = 0;
        i++;
    }
    if (i < parser->token_count &&
        (token_is(&parser->tokens[i], "struct") ||
    token_is(&parser->tokens[i], "union") ||
    token_is(&parser->tokens[i], "enum"))) {
        i++;
        if (i >= parser->token_count || parser->tokens[i].type != TOKEN_IDENTIFIER)
            return start;
        i++;
    } else if (i < parser->token_count && is_builtin_type_word(&parser->tokens[i])) {
        i++;
        while (i < parser->token_count && token_is(&parser->tokens[i], "long")) i++;
    } else if (saw_modifier && custom_type_after_qualifier &&
    i < parser->token_count && parser->tokens[i].type == TOKEN_IDENTIFIER) {
        i++;
    } else if (!saw_modifier) {
        return start;
    }
    while (i < parser->token_count &&
        (token_is(&parser->tokens[i], "const") ||
    token_is(&parser->tokens[i], "volatile"))) i++;
    while (i < parser->token_count && parser->tokens[i].type == TOKEN_MULTIPLY) {
        i++;
        while (i < parser->token_count &&
            (token_is(&parser->tokens[i], "const") ||
        token_is(&parser->tokens[i], "volatile"))) i++;
    }
    return i;
}

static int parse_type_specifier(Parser *parser, SourceSlice *slice)
{
    size_t start = parser->position;
    size_t end = scan_type_end(parser, start);
    if (end == start) {
        parser_error(parser, current_token(parser), "expected a type specifier");
        return 0;
    }
    const Token *first = &parser->tokens[start];
    const Token *last = &parser->tokens[end - 1];
    slice->start = first->start;
    slice->length = (size_t)((last->start + last->length) - first->start);
    parser->position = end;
    return 1;
}

static int looks_like_declaration(const Parser *parser, int *is_function)
{
    size_t end = scan_type_end(parser, parser->position);
    if (end == parser->position || end >= parser->token_count) return 0;
    const Token *name = &parser->tokens[end];
    if (name->type != TOKEN_IDENTIFIER) return 0;
    const Token *after = end + 1 < parser->token_count ? &parser->tokens[end + 1] : NULL;
    if (is_function) *is_function = after && after->type == TOKEN_LEFT_PAREN;
    return after && (after->type == TOKEN_LEFT_PAREN ||
    after->type == TOKEN_ASSIGN ||
    after->type == TOKEN_LEFT_BRACKET ||
    after->type == TOKEN_NEWLINE ||
    after->type == TOKEN_EOF ||
    after->type == TOKEN_DEDENT);
}

static int get_precedence(TokenType type)
{
    switch (type) {
    case TOKEN_LOGICAL_OR: return 1;
    case TOKEN_LOGICAL_AND: return 2;
    case TOKEN_BITWISE_OR: return 3;
    case TOKEN_BITWISE_XOR: return 4;
    case TOKEN_BITWISE_AND: return 5;
    case TOKEN_EQUAL: case TOKEN_NOT_EQUAL: return 6;
    case TOKEN_LESS: case TOKEN_GREATER: case TOKEN_LESS_EQUAL: case TOKEN_GREATER_EQUAL: return 7;
    case TOKEN_SHIFT_LEFT: case TOKEN_SHIFT_RIGHT: return 8;
    case TOKEN_PLUS: case TOKEN_MINUS: return 9;
    case TOKEN_MULTIPLY: case TOKEN_DIVIDE: case TOKEN_MODULO: return 10;
    default: return 0;
    }
}

static ASTNode *parse_primary(Parser *parser)
{
    const Token *token = current_token(parser);
    if (!token || token->type == TOKEN_EOF) {
        parser_error(parser, token, "expected an expression");
        return NULL;
    }
    if (token->type == TOKEN_NUMBER || token->type == TOKEN_STRING || token->type == TOKEN_CHARACTER) {
        ASTNodeType type = token->type == TOKEN_NUMBER ? AST_NUMBER : token->type == TOKEN_STRING ? AST_STRING : AST_CHARACTER;
        ASTNode *node = ast_new(parser, type);
        if (!node) return NULL;
        node->as.literal.value = token_slice(token);
        advance(parser);
        return node;
    }
    if (token->type == TOKEN_IDENTIFIER || (token->type == TOKEN_KEYWORD && (token_is(token, "true") || token_is(token, "false") || token_is(token, "NULL") || token_is(token, "range")))) {
        ASTNode *node = ast_new(parser, AST_IDENTIFIER);
        if (!node) return NULL;
        node->as.identifier.name = token_slice(token);
        advance(parser);
        return node;
    }
    if (match(parser, TOKEN_LEFT_PAREN)) {
        ASTNode *expression = parse_expression(parser, 1);
        if (!expression) return NULL;
        if (!match(parser, TOKEN_RIGHT_PAREN)) {
            parser_error(parser, current_token(parser), "expected ')' after expression");
            ast_free(expression);
            return NULL;
        }
        return expression;
    }
    if (match(parser, TOKEN_LEFT_BRACKET) || match(parser, TOKEN_LEFT_BRACE)) {
        TokenType closing = parser->tokens[parser->position - 1].type == TOKEN_LEFT_BRACKET ? TOKEN_RIGHT_BRACKET : TOKEN_RIGHT_BRACE;
        ASTNode *list = ast_new(parser, closing == TOKEN_RIGHT_BRACKET ? AST_LIST : AST_ARRAY_INITIALIZER);
        if (!list) return NULL;
        if (match(parser, closing)) return list;
        for (;;) {
            ASTNode *element = parse_expression(parser, 1);
            if (!element || !list_push(parser, &list->as.list.elements, element)) {
                ast_free(element); ast_free(list); return NULL;
            }
            if (match(parser, closing)) return list;
            if (!match(parser, TOKEN_COMMA)) {
                parser_error(parser, current_token(parser), "expected ',' or closing delimiter in initializer");
                ast_free(list);
                return NULL;
            }
            if (match(parser, closing)) return list;
        }
    }
    parser_error(parser, token, "expected a literal, identifier, unary expression or parenthesised expression");
    return NULL;
}

static ASTNode *parse_postfix(Parser *parser)
{
    ASTNode *expression = parse_primary(parser);
    if (!expression) return NULL;
    for (;;) {
        if (match(parser, TOKEN_LEFT_PAREN)) {
            ASTNode *call = ast_new(parser, AST_CALL_EXPR);
            if (!call) { ast_free(expression); return NULL; }
            call->as.call_expr.callee = expression;
            if (match(parser, TOKEN_RIGHT_PAREN)) { expression = call; continue; }
            for (;;) {
                ASTNode *argument = parse_expression(parser, 1);
                if (!argument || !list_push(parser, &call->as.call_expr.arguments, argument)) {
                    ast_free(argument); ast_free(call); return NULL;
                }
                if (match(parser, TOKEN_RIGHT_PAREN)) break;
                if (!match(parser, TOKEN_COMMA)) {
                    parser_error(parser, current_token(parser), "expected ',' or ')' in function call");
                    ast_free(call); return NULL;
                }
            }
            expression = call;
            continue;
        }
        if (match(parser, TOKEN_LEFT_BRACKET)) {
            ASTNode *index = parse_expression(parser, 1);
            if (!index || !match(parser, TOKEN_RIGHT_BRACKET)) {
                parser_error(parser, current_token(parser), "expected ']' after index");
                ast_free(index); ast_free(expression); return NULL;
            }
            ASTNode *node = ast_new(parser, AST_INDEX_EXPR);
            if (!node) { ast_free(index); ast_free(expression); return NULL; }
            node->as.index_expr.object = expression;
            node->as.index_expr.index = index;
            expression = node;
            continue;
        }
        if (current_token(parser) && (current_token(parser)->type == TOKEN_DOT || current_token(parser)->type == TOKEN_ARROW)) {
            TokenType member_op = current_token(parser)->type;
            advance(parser);
            const Token *member = current_token(parser);
            if (!member || member->type != TOKEN_IDENTIFIER) {
                parser_error(parser, member, "expected member name after member operator");
                ast_free(expression); return NULL;
            }
            ASTNode *node = ast_new(parser, AST_MEMBER_EXPR);
            if (!node) { ast_free(expression); return NULL; }
            node->as.member_expr.object = expression;
            node->as.member_expr.member = token_slice(member);
            node->as.member_expr.op = member_op;
            advance(parser);
            expression = node;
            continue;
        }
        if (match(parser, TOKEN_INCREMENT) || match(parser, TOKEN_DECREMENT)) {
            TokenType op = parser->tokens[parser->position - 1].type;
            ASTNode *node = ast_new(parser, AST_UNARY_EXPR);
            if (!node) { ast_free(expression); return NULL; }
            node->as.unary_expr.op = op;
            node->as.unary_expr.operand = expression;
            node->as.unary_expr.is_postfix = 1;
            expression = node;
            continue;
        }
        break;
    }
    return expression;
}

static ASTNode *parse_unary_inner(Parser *parser);

static ASTNode *parse_unary(Parser *parser)
{
    if (parser->depth >= 2000) {
        if (!parser->fatal)
            fputs("Parser error: expression is nested too deeply.\n", stderr);
        parser->fatal = 1;
        parser->errors++;
        return NULL;
    }
    parser->depth++;
    ASTNode *node = parse_unary_inner(parser);
    parser->depth--;
    return node;
}

static ASTNode *parse_unary_inner(Parser *parser)
{
    const Token *token = current_token(parser);
    if (token && (token->type == TOKEN_PLUS || token->type == TOKEN_MINUS ||
        token->type == TOKEN_LOGICAL_NOT || token->type == TOKEN_BITWISE_NOT ||
    token->type == TOKEN_INCREMENT || token->type == TOKEN_DECREMENT ||
    token->type == TOKEN_MULTIPLY || token->type == TOKEN_BITWISE_AND)) {
        TokenType op = token->type;
        advance(parser);
        ASTNode *operand = parse_unary(parser);
        if (!operand) return NULL;
        ASTNode *node = ast_new(parser, AST_UNARY_EXPR);
        if (!node) { ast_free(operand); return NULL; }
        node->as.unary_expr.op = op;
        node->as.unary_expr.operand = operand;
        return node;
    }
    return parse_postfix(parser);
}

static ASTNode *parse_expression(Parser *parser, int min_precedence)
{
    ASTNode *left = parse_unary(parser);
    if (!left) return NULL;
    for (;;) {
        const Token *operator_token = current_token(parser);
        if (!operator_token) break;
        int precedence = get_precedence(operator_token->type);
        if (precedence < min_precedence || precedence == 0) break;
        TokenType op = operator_token->type;
        advance(parser);
        ASTNode *right = parse_expression(parser, precedence + 1);
        if (!right) { ast_free(left); return NULL; }
        ASTNode *binary = ast_new(parser, AST_BINARY_EXPR);
        if (!binary) { ast_free(left); ast_free(right); return NULL; }
        binary->as.binary_expr.op = op;
        binary->as.binary_expr.left = left;
        binary->as.binary_expr.right = right;
        left = binary;
    }
    return left;
}

static void synchronize(Parser *parser)
{
    while (current_token(parser)) {
        TokenType type = current_token(parser)->type;
        if (type == TOKEN_NEWLINE) { advance(parser); return; }
        if (type == TOKEN_DEDENT || type == TOKEN_EOF) return;
        advance(parser);
    }
}

static int consume_line_end(Parser *parser)
{
    if (match(parser, TOKEN_NEWLINE)) return 1;
    const Token *token = current_token(parser);
    if (token && (token->type == TOKEN_DEDENT || token->type == TOKEN_EOF)) return 1;
    parser_error(parser, token, "expected end of line");
    return 0;
}

static ASTNode *parse_block(Parser *parser)
{
    if (!match(parser, TOKEN_COLON)) {
        parser_error(parser, current_token(parser), "expected ':' before block");
        return NULL;
    }
    if (!consume_line_end(parser)) return NULL;
    if (!match(parser, TOKEN_INDENT)) {
        parser_error(parser, current_token(parser), "expected an indented block");
        return NULL;
    }
    ASTNode *block = ast_new(parser, AST_BLOCK);
    if (!block) return NULL;
    while (current_token(parser) && current_token(parser)->type != TOKEN_DEDENT && current_token(parser)->type != TOKEN_EOF) {
        if (match(parser, TOKEN_NEWLINE)) continue;
        size_t before = parser->position;
        ASTNode *statement = parse_statement(parser);
        if (statement) {
            ASTNodeType statement_type = statement->type;
            if (!list_push(parser, &block->as.block.statements, statement)) {
                ast_free(statement);
                ast_free(block);
                return NULL;
            }
            int compound = statement_type == AST_IF || statement_type == AST_WHILE ||
            statement_type == AST_FOR || statement_type == AST_DO_WHILE ||
            statement_type == AST_STRUCT_DECLARATION || statement_type == AST_SWITCH ||
            statement_type == AST_TRY || statement_type == AST_FUNCTION;
            if (!compound && !consume_line_end(parser)) synchronize(parser);
        } else {
            synchronize(parser);
        }
        if (parser->position == before && current_token(parser) && current_token(parser)->type != TOKEN_EOF)
            advance(parser);
        if (parser->fatal) { ast_free(block); return NULL; }
    }
    if (!match(parser, TOKEN_DEDENT)) {
        parser_error(parser, current_token(parser), "expected end of indented block");
        ast_free(block);
        return NULL;
    }
    return block;
}

static ASTNode *parse_parameter(Parser *parser)
{
    SourceSlice declared_type = {0};
    if (!parse_type_specifier(parser, &declared_type)) return NULL;
    const Token *name = current_token(parser);
    if (!name || name->type != TOKEN_IDENTIFIER) {
        parser_error(parser, name, "expected parameter name");
        return NULL;
    }
    ASTNode *parameter = ast_new(parser, AST_PARAMETER);
    if (!parameter) return NULL;
    parameter->as.parameter.declared_type = declared_type;
    parameter->as.parameter.name = token_slice(name);
    advance(parser);
    return parameter;
}

static ASTNode *parse_function(Parser *parser)
{
    SourceSlice return_type = {0};
    if (!parse_type_specifier(parser, &return_type)) return NULL;
    const Token *name = current_token(parser);
    if (!name || name->type != TOKEN_IDENTIFIER) {
        parser_error(parser, name, "expected function name");
        return NULL;
    }
    SourceSlice function_name = token_slice(name);
    advance(parser);
    if (!match(parser, TOKEN_LEFT_PAREN)) {
        parser_error(parser, current_token(parser), "expected '(' after function name");
        return NULL;
    }
    ASTNode *function = ast_new(parser, AST_FUNCTION);
    if (!function) return NULL;
    function->as.function.return_type = return_type;
    function->as.function.name = function_name;
    if (!match(parser, TOKEN_RIGHT_PAREN)) {
        for (;;) {
            ASTNode *parameter = parse_parameter(parser);
            if (!parameter || !list_push(parser, &function->as.function.parameters, parameter)) {
                ast_free(parameter);
                ast_free(function);
                return NULL;
            }
            if (match(parser, TOKEN_RIGHT_PAREN)) break;
            if (!match(parser, TOKEN_COMMA)) {
                parser_error(parser, current_token(parser), "expected ',' or ')' in parameter list");
                ast_free(function);
                return NULL;
            }
        }
    }
    function->as.function.body = parse_block(parser);
    if (!function->as.function.body) { ast_free(function); return NULL; }
    return function;
}

static ASTNode *parse_variable_declaration(Parser *parser)
{
    SourceSlice declared_type = {0};
    if (!parse_type_specifier(parser, &declared_type)) return NULL;
    const Token *name = current_token(parser);
    if (!name || name->type != TOKEN_IDENTIFIER) {
        parser_error(parser, name, "expected variable name after type");
        return NULL;
    }
    SourceSlice variable_name = token_slice(name);
    advance(parser);
    ASTNode *node = ast_new(parser, AST_VARIABLE_DECLARATION);
    if (!node) return NULL;
    node->as.variable_declaration.declared_type = declared_type;
    node->as.variable_declaration.name = variable_name;
    if (match(parser, TOKEN_LEFT_BRACKET)) {
        if (current_token(parser) && current_token(parser)->type != TOKEN_RIGHT_BRACKET) {
            node->as.variable_declaration.array_size = parse_expression(parser, 1);
            if (!node->as.variable_declaration.array_size) { ast_free(node); return NULL; }
        }
        if (!match(parser, TOKEN_RIGHT_BRACKET)) {
            parser_error(parser, current_token(parser), "expected ']' in array declaration");
            ast_free(node);
            return NULL;
        }
    }
    if (match(parser, TOKEN_ASSIGN)) {
        node->as.variable_declaration.value = parse_expression(parser, 1);
        if (!node->as.variable_declaration.value) { ast_free(node); return NULL; }
    }
    return node;
}

static ASTNode *parse_if(Parser *parser)
{
    advance(parser);
    ASTNode *node = ast_new(parser, AST_IF);
    if (!node) return NULL;
    node->as.if_statement.condition = parse_expression(parser, 1);
    if (!node->as.if_statement.condition) { ast_free(node); return NULL; }
    node->as.if_statement.body = parse_block(parser);
    if (!node->as.if_statement.body) { ast_free(node); return NULL; }
    const Token *next = current_token(parser);
    if (next && next->type == TOKEN_KEYWORD && token_is(next, "elif")) {
        node->as.if_statement.else_branch = parse_if(parser);
    } else if (next && next->type == TOKEN_KEYWORD && token_is(next, "else")) {
        advance(parser);
        node->as.if_statement.else_branch = parse_block(parser);
        if (!node->as.if_statement.else_branch) { ast_free(node); return NULL; }
    }
    return node;
}

static ASTNode *parse_while(Parser *parser)
{
    advance(parser);
    ASTNode *node = ast_new(parser, AST_WHILE);
    if (!node) return NULL;
    node->as.while_statement.condition = parse_expression(parser, 1);
    node->as.while_statement.body = node->as.while_statement.condition ? parse_block(parser) : NULL;
    if (!node->as.while_statement.body) { ast_free(node); return NULL; }
    return node;
}

static ASTNode *parse_for(Parser *parser)
{
    advance(parser);
    const Token *variable = current_token(parser);
    if (!variable || variable->type != TOKEN_IDENTIFIER) {
        parser_error(parser, variable, "expected loop variable after 'for'");
        return NULL;
    }
    advance(parser);
    const Token *in = current_token(parser);
    if (!in || in->type != TOKEN_KEYWORD || !token_is(in, "in")) {
        parser_error(parser, in, "expected 'in' after loop variable");
        return NULL;
    }
    advance(parser);
    ASTNode *node = ast_new(parser, AST_FOR);
    if (!node) return NULL;
    node->as.for_statement.variable = token_slice(variable);
    node->as.for_statement.iterable = parse_expression(parser, 1);
    node->as.for_statement.body = node->as.for_statement.iterable ? parse_block(parser) : NULL;
    if (!node->as.for_statement.body) { ast_free(node); return NULL; }
    return node;
}

static ASTNode *parse_do_while(Parser *parser)
{
    advance(parser);
    ASTNode *node = ast_new(parser, AST_DO_WHILE);
    if (!node) return NULL;
    node->as.do_while_statement.body = parse_block(parser);
    if (!node->as.do_while_statement.body) { ast_free(node); return NULL; }
    if (!current_token(parser) || current_token(parser)->type != TOKEN_KEYWORD || !token_is(current_token(parser), "while")) {
        parser_error(parser, current_token(parser), "expected 'while' after do block");
        ast_free(node); return NULL;
    }
    advance(parser);
    node->as.do_while_statement.condition = parse_expression(parser, 1);
    if (!node->as.do_while_statement.condition) { ast_free(node); return NULL; }
    return node;
}

static ASTNode *parse_struct(Parser *parser)
{
    advance(parser);
    const Token *name = current_token(parser);
    if (!name || name->type != TOKEN_IDENTIFIER) {
        parser_error(parser, name, "expected struct name");
        return NULL;
    }
    ASTNode *node = ast_new(parser, AST_STRUCT_DECLARATION);
    if (!node) return NULL;
    node->as.struct_declaration.name = token_slice(name);
    advance(parser);
    if (!match(parser, TOKEN_COLON) || !consume_line_end(parser) || !match(parser, TOKEN_INDENT)) {
        parser_error(parser, current_token(parser), "expected indented struct fields");
        ast_free(node);
        return NULL;
    }
    while (current_token(parser) && current_token(parser)->type != TOKEN_DEDENT &&
        current_token(parser)->type != TOKEN_EOF) {
        if (match(parser, TOKEN_NEWLINE)) continue;
        SourceSlice field_type = {0};
        if (!parse_type_specifier(parser, &field_type)) {
            synchronize(parser);
            continue;
        }
        const Token *field_name = current_token(parser);
        if (!field_name || field_name->type != TOKEN_IDENTIFIER) {
            parser_error(parser, field_name, "expected struct field name");
            synchronize(parser);
            continue;
        }
        ASTNode *field = ast_new(parser, AST_STRUCT_FIELD);
        if (!field) { ast_free(node); return NULL; }
        field->as.struct_field.declared_type = field_type;
        field->as.struct_field.name = token_slice(field_name);
        advance(parser);
        if (match(parser, TOKEN_LEFT_BRACKET)) {
            if (current_token(parser) && current_token(parser)->type != TOKEN_RIGHT_BRACKET) {
                field->as.struct_field.array_size = parse_expression(parser, 1);
                if (!field->as.struct_field.array_size) {
                    ast_free(field);
                    ast_free(node);
                    return NULL;
                }
            }
            if (!match(parser, TOKEN_RIGHT_BRACKET)) {
                parser_error(parser, current_token(parser), "expected ']' after struct field array size");
                ast_free(field);
                ast_free(node);
                return NULL;
            }
        }
        if (!list_push(parser, &node->as.struct_declaration.fields, field)) {
            ast_free(field);
            ast_free(node);
            return NULL;
        }
        if (!consume_line_end(parser)) synchronize(parser);
    }
    if (!match(parser, TOKEN_DEDENT)) {
        parser_error(parser, current_token(parser), "expected end of struct body");
        ast_free(node);
        return NULL;
    }
    return node;
}

static ASTNode *parse_switch(Parser *parser)
{
    advance(parser);
    ASTNode *node = ast_new(parser, AST_SWITCH);
    if (!node) return NULL;
    if (match(parser, TOKEN_LEFT_PAREN)) {
        node->as.switch_statement.expression = parse_expression(parser, 1);
        if (!node->as.switch_statement.expression || !match(parser, TOKEN_RIGHT_PAREN)) {
            parser_error(parser, current_token(parser), "expected ')' after switch expression"); ast_free(node); return NULL;
        }
    } else {
        node->as.switch_statement.expression = parse_expression(parser, 1);
    }
    if (!node->as.switch_statement.expression || !match(parser, TOKEN_COLON) || !consume_line_end(parser) || !match(parser, TOKEN_INDENT)) {
        parser_error(parser, current_token(parser), "expected indented switch body"); ast_free(node); return NULL;
    }
    while (current_token(parser) && current_token(parser)->type != TOKEN_DEDENT && current_token(parser)->type != TOKEN_EOF) {
        if (match(parser, TOKEN_NEWLINE)) continue;
        const Token *keyword = current_token(parser);
        int is_default = keyword && keyword->type == TOKEN_KEYWORD && token_is(keyword, "default");
        if (!keyword || keyword->type != TOKEN_KEYWORD || (!is_default && !token_is(keyword, "case"))) {
            parser_error(parser, keyword, "expected 'case' or 'default'"); synchronize(parser); continue;
        }
        advance(parser);
        ASTNode *case_node = ast_new(parser, AST_CASE);
        if (!case_node) { ast_free(node); return NULL; }
        if (!is_default) {
            case_node->as.case_statement.value = parse_expression(parser, 1);
            if (!case_node->as.case_statement.value) { ast_free(case_node); ast_free(node); return NULL; }
        }
        case_node->as.case_statement.body = parse_block(parser);
        if (!case_node->as.case_statement.body || !list_push(parser, &node->as.switch_statement.cases, case_node)) {
            ast_free(case_node); ast_free(node); return NULL;
        }
    }
    if (!match(parser, TOKEN_DEDENT)) { parser_error(parser, current_token(parser), "expected end of switch body"); ast_free(node); return NULL; }
    return node;
}

static ASTNode *parse_try(Parser *parser)
{
    advance(parser);
    ASTNode *node = ast_new(parser, AST_TRY);
    if (!node) return NULL;
    node->as.try_statement.body = parse_block(parser);
    if (!node->as.try_statement.body) { ast_free(node); return NULL; }
    const Token *catch_token = current_token(parser);
    if (!catch_token || catch_token->type != TOKEN_KEYWORD || !token_is(catch_token, "catch")) {
        parser_error(parser, catch_token, "expected 'catch' after try block"); ast_free(node); return NULL;
    }
    advance(parser);
    if (match(parser, TOKEN_LEFT_PAREN)) {
        const Token *name = current_token(parser);
        if (name && name->type == TOKEN_IDENTIFIER) { node->as.try_statement.error_name = token_slice(name); advance(parser); }
        if (!match(parser, TOKEN_RIGHT_PAREN)) { parser_error(parser, current_token(parser), "expected ')' after catch binding"); ast_free(node); return NULL; }
    }
    node->as.try_statement.handler = parse_block(parser);
    if (!node->as.try_statement.handler) { ast_free(node); return NULL; }
    return node;
}

static ASTNode *parse_preprocessor(Parser *parser)
{
    const Token *hash = current_token(parser);
    advance(parser);
    const Token *last = hash;
    while (current_token(parser) && current_token(parser)->type != TOKEN_NEWLINE && current_token(parser)->type != TOKEN_EOF) {
        last = current_token(parser);
        advance(parser);
    }
    ASTNode *node = ast_new(parser, AST_PREPROCESSOR);
    if (!node) return NULL;
    node->as.preprocessor.source.start = hash->start;
    if (current_token(parser) && current_token(parser)->type == TOKEN_NEWLINE)
        node->as.preprocessor.source.length = (size_t)(current_token(parser)->start - hash->start);
    else
        node->as.preprocessor.source.length = (size_t)((last->start + last->length) - hash->start);
    return node;
}

static ASTNode *parse_statement(Parser *parser)
{
    const Token *token = current_token(parser);
    if (!token) return NULL;
    if (token->type == TOKEN_HASH) return parse_preprocessor(parser);
    if (token->type == TOKEN_KEYWORD) {
        if (token_is(token, "if")) return parse_if(parser);
        if (token_is(token, "while")) return parse_while(parser);
        if (token_is(token, "for")) return parse_for(parser);
        if (token_is(token, "do")) return parse_do_while(parser);
        if (token_is(token, "struct") && peek_token(parser, 1) &&
            peek_token(parser, 1)->type == TOKEN_IDENTIFIER && peek_token(parser, 2) &&
        peek_token(parser, 2)->type == TOKEN_COLON)
        return parse_struct(parser);
        if (token_is(token, "switch")) return parse_switch(parser);
        if (token_is(token, "try")) return parse_try(parser);
        if (token_is(token, "return")) {
            advance(parser);
            ASTNode *node = ast_new(parser, AST_RETURN);
            if (!node) return NULL;
            if (current_token(parser) && current_token(parser)->type != TOKEN_NEWLINE && current_token(parser)->type != TOKEN_DEDENT && current_token(parser)->type != TOKEN_EOF) {
                node->as.return_statement.value = parse_expression(parser, 1);
                if (!node->as.return_statement.value) { ast_free(node); return NULL; }
            }
            return node;
        }
        if (token_is(token, "break") || token_is(token, "continue")) {
            ASTNode *node = ast_new(parser, token_is(token, "break") ? AST_BREAK : AST_CONTINUE);
            if (node) advance(parser);
            return node;
        }
        if (token_is(token, "goto")) {
            advance(parser);
            const Token *label = current_token(parser);
            if (!label || label->type != TOKEN_IDENTIFIER) { parser_error(parser, label, "expected label after goto"); return NULL; }
            ASTNode *node = ast_new(parser, AST_GOTO);
            if (!node) return NULL;
            node->as.jump.name = token_slice(label);
            advance(parser);
            return node;
        }
        if (token_is(token, "fallthrough")) {
            ASTNode *node = ast_new(parser, AST_FALLTHROUGH);
            if (node) advance(parser);
            return node;
        }
        if (token_is(token, "typedef")) {
            advance(parser);
            const Token *original = current_token(parser);
            if (original && original->type == TOKEN_KEYWORD && token_is(original, "struct") &&
                peek_token(parser, 1) && peek_token(parser, 1)->type == TOKEN_IDENTIFIER &&
                peek_token(parser, 2) && peek_token(parser, 2)->type == TOKEN_COLON) {
                ASTNode *node = parse_struct(parser);
                if (node) node->as.struct_declaration.is_typedef = 1;
                return node;
            }
            SourceSlice original_type = {0};
            if (!parse_type_specifier(parser, &original_type)) return NULL;
            const Token *alias = current_token(parser);
            if (!alias || alias->type != TOKEN_IDENTIFIER) { parser_error(parser, alias, "expected typedef alias"); return NULL; }
            ASTNode *node = ast_new(parser, AST_TYPEDEF);
            if (!node) return NULL;
            node->as.typedef_declaration.original_type = original_type;
            node->as.typedef_declaration.alias = token_slice(alias);
            advance(parser);
            return node;
        }
    }
    if (is_type_start(token)) {
        int is_function = 0;
        if (looks_like_declaration(parser, &is_function))
            return is_function ? parse_function(parser) : parse_variable_declaration(parser);
    }
    if (token->type == TOKEN_IDENTIFIER && peek_token(parser, 1) &&
        peek_token(parser, 1)->type == TOKEN_COLON) {
        ASTNode *label = ast_new(parser, AST_LABEL);
        if (!label) return NULL;
        label->as.label.name = token_slice(token);
        advance(parser);
        advance(parser);
        if (current_token(parser) && current_token(parser)->type != TOKEN_NEWLINE) {
            label->as.label.statement = parse_statement(parser);
            if (!label->as.label.statement) { ast_free(label); return NULL; }
        }
        return label;
    }
    ASTNode *expression = parse_expression(parser, 1);
    if (!expression) return NULL;
    const Token *assignment_operator = current_token(parser);
    if (assignment_operator &&
        (assignment_operator->type == TOKEN_ASSIGN ||
    assignment_operator->type == TOKEN_PLUS_ASSIGN ||
    assignment_operator->type == TOKEN_MINUS_ASSIGN ||
    assignment_operator->type == TOKEN_MULTIPLY_ASSIGN ||
    assignment_operator->type == TOKEN_DIVIDE_ASSIGN)) {
        TokenType op = assignment_operator->type;
        advance(parser);
        ASTNode *value = parse_expression(parser, 1);
        if (!value) { ast_free(expression); return NULL; }
        ASTNode *assignment = ast_new(parser, AST_ASSIGNMENT);
        if (!assignment) { ast_free(expression); ast_free(value); return NULL; }
        assignment->as.assignment.target = expression;
        assignment->as.assignment.op = op;
        assignment->as.assignment.value = value;
        return assignment;
    }
    ASTNode *statement = ast_new(parser, AST_EXPRESSION_STATEMENT);
    if (!statement) { ast_free(expression); return NULL; }
    statement->as.expression_statement.expression = expression;
    return statement;
}

ASTNode *parser_parse(const Token *tokens, size_t token_count)
{
    if (!tokens || token_count == 0 || tokens[token_count - 1].type != TOKEN_EOF)
        return NULL;
    Parser parser = { .tokens = tokens, .token_count = token_count };
    ASTNode *program = ast_new(&parser, AST_PROGRAM);
    if (!program) return NULL;
    while (current_token(&parser) && current_token(&parser)->type != TOKEN_EOF) {
        if (match(&parser, TOKEN_NEWLINE)) continue;
        size_t before = parser.position;
        ASTNode *statement = parse_statement(&parser);
        if (statement) {
            ASTNodeType statement_type = statement->type;
            if (!list_push(&parser, &program->as.program.statements, statement)) {
                ast_free(statement); ast_free(program); return NULL;
            }
            if (statement_type != AST_FUNCTION && statement_type != AST_IF &&
                statement_type != AST_WHILE && statement_type != AST_FOR &&
            statement_type != AST_DO_WHILE && statement_type != AST_STRUCT_DECLARATION &&
            statement_type != AST_SWITCH && statement_type != AST_TRY) {
                if (!consume_line_end(&parser)) synchronize(&parser);
            }
        } else {
            synchronize(&parser);
        }
        if (parser.position == before && current_token(&parser) && current_token(&parser)->type != TOKEN_EOF)
            advance(&parser);
        if (parser.fatal) { ast_free(program); return NULL; }
    }
    if (parser.errors) {
        ast_free(program);
        return NULL;
    }
    return program;
}
