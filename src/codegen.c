#include "codegen.h"
#include "semantic.h"
#include <stdio.h>
#include <stddef.h>
#include <string.h>

static const char *const string_runtime[] = {
    "#define H_PINNED SIZE_MAX\n",
    "typedef struct HStr { struct HStr *next; char *data; size_t refs, len, cap; } HStr;\n",
    "typedef struct { const char **items; size_t top, cap; } HList;\n",
    "static HStr **h_table;\n",
    "static size_t h_buckets, h_count;\n",
    "static HList h_pool, h_retired;\n",
    "static inline __attribute__((unused)) void h_die(void) { fputs(\"H string runtime: out of memory\\n\", stderr); exit(EXIT_FAILURE); }\n",
    "static inline __attribute__((unused)) void *h_alloc(void *p, size_t n) { p = realloc(p, n ? n : 1); if (!p) h_die(); return p; }\n",
    "static inline __attribute__((unused)) size_t h_slot(const char *s) { return (size_t)(((uintptr_t)s >> 4) * 11400714819323198485ull >> 16) & (h_buckets - 1); }\n",
    "static inline __attribute__((unused)) HStr *h_find(const char *s)\n",
    "{\n",
    "    if (!h_count || !s) return NULL;\n",
    "    for (HStr *e = h_table[h_slot(s)]; e; e = e->next)\n",
    "        if (e->data == s) return e;\n",
    "    return NULL;\n",
    "}\n",
    "static inline __attribute__((unused)) void h_link(HStr *e) { size_t i = h_slot(e->data); e->next = h_table[i]; h_table[i] = e; }\n",
    "static inline __attribute__((unused)) void h_unlink(HStr *e)\n",
    "{\n",
    "    HStr **p = &h_table[h_slot(e->data)];\n",
    "    while (*p != e) p = &(*p)->next;\n",
    "    *p = e->next;\n",
    "}\n",
    "static inline __attribute__((unused)) void h_push(HList *l, const char *s)\n",
    "{\n",
    "    if (l->top == l->cap) {\n",
    "        l->cap = l->cap ? l->cap * 2 : 64;\n",
    "        l->items = h_alloc(l->items, l->cap * sizeof(*l->items));\n",
    "    }\n",
    "    l->items[l->top++] = s;\n",
    "}\n",
    "static inline __attribute__((unused)) const char *h_keep(const char *s) { HStr *e = h_find(s); if (e && e->refs != H_PINNED) e->refs++; return s; }\n",
    "static inline __attribute__((unused)) void h_drop(const char *s)\n",
    "{\n",
    "    HStr *e = h_find(s);\n",
    "    if (!e || e->refs == H_PINNED || --e->refs) return;\n",
    "    h_unlink(e); h_count--; free(e->data); free(e);\n",
    "}\n",
    "static inline __attribute__((unused)) void h_drain(size_t mark) { while (h_pool.top > mark) h_drop(h_pool.items[--h_pool.top]); }\n",
    "static inline __attribute__((unused)) void h_flush(void) { while (h_retired.top) h_drop(h_retired.items[--h_retired.top]); }\n",
    "static inline __attribute__((unused)) void h_shutdown(void)\n",
    "{\n",
    "    for (size_t i = 0; i < h_buckets; i++)\n",
    "        for (HStr *e = h_table[i], *n; e; e = n) { n = e->next; free(e->data); free(e); }\n",
    "    free(h_table); free(h_pool.items); free(h_retired.items);\n",
    "}\n",
    "static inline __attribute__((unused)) const char *h_adopt(char *data, size_t len, size_t cap)\n",
    "{\n",
    "    if (h_count >= h_buckets) {\n",
    "        size_t old = h_buckets, n = old ? old * 2 : 64;\n",
    "        HStr **table = calloc(n, sizeof(*table)), **prev = h_table;\n",
    "        if (!table) h_die();\n",
    "        if (!old) atexit(h_shutdown);\n",
    "        h_table = table; h_buckets = n;\n",
    "        for (size_t i = 0; i < old; i++)\n",
    "            for (HStr *e = prev[i], *next; e; e = next) { next = e->next; h_link(e); }\n",
    "        free(prev);\n",
    "    }\n",
    "    HStr *e = h_alloc(NULL, sizeof(*e));\n",
    "    e->data = data; e->len = len; e->cap = cap; e->refs = 1;\n",
    "    h_link(e); h_count++; h_push(&h_pool, data);\n",
    "    return data;\n",
    "}\n",
    "static inline __attribute__((unused)) size_t h_size(const char *s) { HStr *e = h_find(s); return e ? e->len : s ? strlen(s) : 0; }\n",
    "static inline __attribute__((unused)) int h_len(const char *s) { return (int)h_size(s); }\n",
    "static inline __attribute__((unused)) int h_cmp(const char *a, const char *b) { return strcmp(a ? a : \"\", b ? b : \"\"); }\n",
    "static inline __attribute__((unused)) bool h_eq(const char *a, const char *b) { return a == b || strcmp(a ? a : \"\", b ? b : \"\") == 0; }\n",
    "static inline __attribute__((unused)) const char *h_cat(size_t n, const char *const *parts)\n",
    "{\n",
    "    size_t len[n], total = 0;\n",
    "    for (size_t i = 0; i < n; i++) {\n",
    "        len[i] = h_size(parts[i]);\n",
    "        if (len[i] >= SIZE_MAX - total) h_die();\n",
    "        total += len[i];\n",
    "    }\n",
    "    char *data = h_alloc(NULL, total + 1), *at = data;\n",
    "    for (size_t i = 0; i < n; i++) { if (len[i]) memcpy(at, parts[i], len[i]); at += len[i]; }\n",
    "    *at = '\\0';\n",
    "    return h_adopt(data, total, total + 1);\n",
    "}\n",
    "static inline __attribute__((unused)) void h_set(const char **slot, const char *v)\n",
    "{\n",
    "    h_keep(v);\n",
    "    if (h_find(*slot)) h_push(&h_pool, *slot);\n",
    "    *slot = v;\n",
    "}\n",
    "static inline __attribute__((unused)) void h_global(const char **slot, const char *v)\n",
    "{\n",
    "    h_keep(v);\n",
    "    if (h_find(*slot)) h_push(&h_retired, *slot);\n",
    "    *slot = v;\n",
    "}\n",
    "static inline __attribute__((unused)) void h_unset(const char **slot) { h_drop(*slot); }\n",
    "static inline __attribute__((unused)) void h_unparam(const char ***slot) { h_drop(**slot); }\n",
    "static inline __attribute__((unused)) const char *h_pin(const char *s) { HStr *e = h_find(s); if (e) e->refs = H_PINNED; return s; }\n",
    "static inline __attribute__((unused)) void h_pinadd(const char **slot, const char *v) { *slot = h_pin(h_cat(2, (const char *[]){*slot, v})); }\n",
    "static inline __attribute__((unused)) void h_append(const char **slot, const char *v)\n",
    "{\n",
    "    HStr *e = h_find(*slot);\n",
    "    if (!e || e->refs != 1) { h_set(slot, h_cat(2, (const char *[]){*slot, v})); return; }\n",
    "    int self = v == e->data;\n",
    "    size_t n = h_size(v);\n",
    "    if (n >= SIZE_MAX / 2 - e->len) h_die();\n",
    "    if (e->len + n + 1 > e->cap) {\n",
    "        h_unlink(e);\n",
    "        e->cap = (e->len + n + 1) * 2;\n",
    "        e->data = h_alloc(e->data, e->cap);\n",
    "        h_link(e);\n",
    "        if (self) v = e->data;\n",
    "        *slot = e->data;\n",
    "    }\n",
    "    if (n) memcpy(e->data + e->len, v, n);\n",
    "    e->len += n;\n",
    "    e->data[e->len] = '\\0';\n",
    "}\n",
    "static inline __attribute__((unused)) const char *h_ret(size_t mark, const char *s)\n",
    "{\n",
    "    h_keep(s);\n",
    "    h_drain(mark);\n",
    "    if (h_find(s)) h_push(&h_pool, s);\n",
    "    return s;\n",
    "}\n",
    "static inline __attribute__((unused)) const char *h_input(void)\n",
    "{\n",
    "    size_t len = 0, cap = 64;\n",
    "    char *data = h_alloc(NULL, cap);\n",
    "    int c;\n",
    "    while ((c = getchar()) != EOF && c != '\\n') {\n",
    "        if (len + 1 >= cap) data = h_alloc(data, cap *= 2);\n",
    "        data[len++] = (char)c;\n",
    "    }\n",
    "    data[len] = '\\0';\n",
    "    return h_adopt(data, strlen(data), cap);\n",
    "}\n",
    "static inline __attribute__((unused)) const char *h_input_prompt(const char *prompt)\n",
    "{\n",
    "    if (prompt) { fputs(prompt, stdout); fflush(stdout); }\n",
    "    return h_input();\n",
    "}\n",
};

static int strings_used, in_main, returns_string, hoisting;
static const ASTNode *root;

static int emit_statement(FILE *output, const ASTNode *node, unsigned int depth);
static int emit_expression(FILE *output, const ASTNode *node);
static size_t count_parts(const ASTNode *node);
static int emit_parts(FILE *output, const ASTNode *node, size_t *first);
static int emit_block_contents(FILE *output, const ASTNode *node, unsigned int depth);
static int emit_block(FILE *output, const ASTNode *node, unsigned int depth);
static int emit_drain(FILE *output, unsigned int depth);

static int emit_raw(FILE *output, SourceSlice slice)
{
    if (slice.length == 0)
        return 1;
    if (!slice.start)
        return 0;
    return fwrite(slice.start, 1, slice.length, output) == slice.length;
}

static int is_word(char c)
{
    return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

static int emit_words(FILE *output, SourceSlice slice, int as_type)
{
    size_t i = 0;
    while (i < slice.length) {
        size_t end = i + 1;
        if (is_word(slice.start[i])) {
            while (end < slice.length && is_word(slice.start[end]))
                end++;
            if (semantic_user_name(slice.start + i, end - i, as_type) && fputs("hu_", output) == EOF)
                return 0;
        }
        if (!emit_raw(output, (SourceSlice){slice.start + i, end - i}))
            return 0;
        i = end;
    }
    return 1;
}

static int emit_slice(FILE *output, SourceSlice slice)
{
    return emit_words(output, slice, 0);
}

static int emit_type(FILE *output, SourceSlice slice)
{
    return emit_words(output, slice, 1);
}

static int emit_indent(FILE *output, unsigned int depth)
{
    for (unsigned int i = 0; i < depth; i++) {
        if (fputs("    ", output) == EOF)
            return 0;
    }
    return 1;
}

static const char *binary_operator(TokenType op)
{
    switch (op) {
        case TOKEN_PLUS: return "+";
        case TOKEN_MINUS: return "-";
        case TOKEN_MULTIPLY: return "*";
        case TOKEN_DIVIDE: return "/";
        case TOKEN_MODULO: return "%";
        case TOKEN_EQUAL: return "==";
        case TOKEN_NOT_EQUAL: return "!=";
        case TOKEN_LESS: return "<";
        case TOKEN_GREATER: return ">";
        case TOKEN_LESS_EQUAL: return "<=";
        case TOKEN_GREATER_EQUAL: return ">=";
        case TOKEN_LOGICAL_AND: return "&&";
        case TOKEN_LOGICAL_OR: return "||";
        case TOKEN_BITWISE_AND: return "&";
        case TOKEN_BITWISE_OR: return "|";
        case TOKEN_BITWISE_XOR: return "^";
        case TOKEN_SHIFT_LEFT: return "<<";
        case TOKEN_SHIFT_RIGHT: return ">>";
        default: return NULL;
    }
}

static const char *unary_operator(TokenType op)
{
    switch (op) {
        case TOKEN_LOGICAL_NOT: return "!";
        case TOKEN_PLUS: return "+";
        case TOKEN_MINUS: return "-";
        case TOKEN_BITWISE_NOT: return "~";
        case TOKEN_INCREMENT: return "++";
        case TOKEN_DECREMENT: return "--";
        case TOKEN_BITWISE_AND: return "&";
        case TOKEN_MULTIPLY: return "*";
        default: return NULL;
    }
}

static const char *assignment_operator(TokenType op)
{
    switch (op) {
        case TOKEN_ASSIGN: return "=";
        case TOKEN_PLUS_ASSIGN: return "+=";
        case TOKEN_MINUS_ASSIGN: return "-=";
        case TOKEN_MULTIPLY_ASSIGN: return "*=";
        case TOKEN_DIVIDE_ASSIGN: return "/=";
        default: return NULL;
    }
}

static int slice_is(SourceSlice slice, const char *text)
{
    size_t length = strlen(text);
    return slice.start && slice.length == length && memcmp(slice.start, text, length) == 0;
}

static int emit_expression(FILE *output, const ASTNode *node)
{
    if (!node)
        return 0;

    switch (node->type) {
        case AST_IDENTIFIER:
            if (hoisting && node->id)
                return fprintf(output, "h_local_%u", node->id) >= 0;
            return emit_slice(output, node->as.identifier.name);

        case AST_NUMBER:
            return emit_raw(output, node->as.literal.value);

        case AST_STRING:
            return fputc('"', output) != EOF &&
                   emit_raw(output, node->as.literal.value) &&
                   fputc('"', output) != EOF;

        case AST_CHARACTER:
            return fputc('\'', output) != EOF &&
                   emit_raw(output, node->as.literal.value) &&
                   fputc('\'', output) != EOF;

        case AST_BINARY_EXPR: {
            if (node->str) {
                size_t count = count_parts(node), first = 1;
                return fprintf(output, "h_cat(%zu, (const char *[]){", count) >= 0 &&
                       emit_parts(output, node, &first) && fputs("})", output) != EOF;
            }
            if (node->as.binary_expr.left->str && node->as.binary_expr.right->str) {
                TokenType o = node->as.binary_expr.op;
                if (o == TOKEN_LESS || o == TOKEN_GREATER || o == TOKEN_LESS_EQUAL || o == TOKEN_GREATER_EQUAL)
                    return fputs("(h_cmp(", output) != EOF && emit_expression(output, node->as.binary_expr.left) &&
                           fputs(", ", output) != EOF && emit_expression(output, node->as.binary_expr.right) &&
                           fprintf(output, ") %s 0)", binary_operator(o)) >= 0;
            }
            if ((node->as.binary_expr.op == TOKEN_EQUAL || node->as.binary_expr.op == TOKEN_NOT_EQUAL) &&
                node->as.binary_expr.left->str && node->as.binary_expr.right->str) {
                return fputs(node->as.binary_expr.op == TOKEN_EQUAL ? "h_eq(" : "!h_eq(", output) != EOF &&
                       emit_expression(output, node->as.binary_expr.left) && fputs(", ", output) != EOF &&
                       emit_expression(output, node->as.binary_expr.right) && fputc(')', output) != EOF;
            }
            const char *op = binary_operator(node->as.binary_expr.op);
            if (!op || fputc('(', output) == EOF)
                return 0;
            if (!emit_expression(output, node->as.binary_expr.left))
                return 0;
            if (fprintf(output, " %s ", op) < 0)
                return 0;
            if (!emit_expression(output, node->as.binary_expr.right))
                return 0;
            return fputc(')', output) != EOF;
        }

        case AST_UNARY_EXPR: {
            const char *op = unary_operator(node->as.unary_expr.op);
            const ASTNode *operand = node->as.unary_expr.operand;
            if (!op || fputc('(', output) == EOF)
                return 0;
            if (node->as.unary_expr.is_postfix) {
                if (!emit_expression(output, operand) || fputs(op, output) == EOF)
                    return 0;
            } else {
                if (fputs(op, output) == EOF || !emit_expression(output, operand))
                    return 0;
            }
            return fputc(')', output) != EOF;
        }

        case AST_CALL_EXPR: {
            const ASTNode *callee = node->as.call_expr.callee;
            if (callee && callee->type == AST_IDENTIFIER &&
                slice_is(callee->as.identifier.name, "print")) {
                if (fputs("printf", output) == EOF)
                    return 0;
            } else if (callee && callee->type == AST_IDENTIFIER &&
                       slice_is(callee->as.identifier.name, "input")) {
                if (node->as.call_expr.arguments.count > 1) {
                    fputs("Code generation error: input() accepts at most one prompt argument.\n", stderr);
                    return 0;
                }
                if (fputs(node->as.call_expr.arguments.count == 0 ? "h_input" : "h_input_prompt", output) == EOF)
                    return 0;
            } else if (callee && callee->type == AST_IDENTIFIER &&
                       slice_is(callee->as.identifier.name, "range")) {
                fputs("Code generation error: range() can only be used as a for-loop iterable.\n", stderr);
                return 0;
            } else if (!emit_expression(output, callee)) {
                return 0;
            }
            if (fputc('(', output) == EOF)
                return 0;
            for (size_t i = 0; i < node->as.call_expr.arguments.count; i++) {
                const ASTNode *arg = node->as.call_expr.arguments.items[i];
                int guard = arg->str && (arg->type == AST_MEMBER_EXPR || arg->type == AST_INDEX_EXPR ||
                                         arg->type == AST_UNARY_EXPR);
                if ((i && fputs(", ", output) == EOF) || (guard && fputs("hcl_text(", output) == EOF) ||
                    !emit_expression(output, arg) || (guard && fputc(')', output) == EOF))
                    return 0;
            }
            return fputc(')', output) != EOF;
        }

        case AST_INDEX_EXPR:
            if (!emit_expression(output, node->as.index_expr.object) ||
                fputc('[', output) == EOF ||
                !emit_expression(output, node->as.index_expr.index))
                return 0;
            return fputc(']', output) != EOF;

        case AST_MEMBER_EXPR: {
            const char *op;
            if (node->as.member_expr.object->str)
                return fputs("h_len(", output) != EOF &&
                       emit_expression(output, node->as.member_expr.object) && fputc(')', output) != EOF;
            if (node->as.member_expr.op == TOKEN_DOT)
                op = ".";
            else if (node->as.member_expr.op == TOKEN_ARROW)
                op = "->";
            else
                return 0;
            if (!emit_expression(output, node->as.member_expr.object) || fputs(op, output) == EOF)
                return 0;
            return emit_slice(output, node->as.member_expr.member);
        }

        case AST_ARRAY_INITIALIZER:
            if (node->as.list.elements.count == 0)
                return fputs("{0}", output) != EOF;
            if (fputc('{', output) == EOF)
                return 0;
            for (size_t i = 0; i < node->as.list.elements.count; i++) {
                const ASTNode *item = node->as.list.elements.items[i];
                int pin = item->str && item->type != AST_STRING;
                if ((i && fputs(", ", output) == EOF) || (pin && fputs("h_pin(", output) == EOF) ||
                    !emit_expression(output, item) || (pin && fputc(')', output) == EOF))
                    return 0;
            }
            return fputc('}', output) != EOF;

        case AST_LIST:
            fprintf(stderr, "Code generation error: list literals need a defined H runtime representation.\n");
            return 0;

        default:
            return 0;
    }
}

static size_t count_parts(const ASTNode *node)
{
    if (node->type == AST_BINARY_EXPR && node->str)
        return count_parts(node->as.binary_expr.left) + count_parts(node->as.binary_expr.right);
    return 1;
}

static int emit_parts(FILE *output, const ASTNode *node, size_t *first)
{
    if (node->type == AST_BINARY_EXPR && node->str)
        return emit_parts(output, node->as.binary_expr.left, first) &&
               emit_parts(output, node->as.binary_expr.right, first);
    if (!*first && fputs(", ", output) == EOF)
        return 0;
    *first = 0;
    return emit_expression(output, node);
}

static int emit_parameter(FILE *output, const ASTNode *parameter)
{
    if (!parameter || parameter->type != AST_PARAMETER)
        return 0;
    return emit_type(output, parameter->as.parameter.declared_type) &&
           fputc(' ', output) != EOF &&
           emit_slice(output, parameter->as.parameter.name);
}

static int emit_parameters(FILE *output, const ASTNodeList *parameters)
{
    if (parameters->count == 0)
        return fputs("void", output) != EOF;
    for (size_t i = 0; i < parameters->count; i++) {
        if (i && fputs(", ", output) == EOF)
            return 0;
        if (!emit_parameter(output, parameters->items[i]))
            return 0;
    }
    return 1;
}

static int emit_drain(FILE *output, unsigned int depth)
{
    return emit_indent(output, depth) &&
           fputs(in_main ? "h_drain(h_mark); h_flush();\n" : "h_drain(h_mark);\n", output) != EOF;
}

static int deferred(const ASTNode *node)
{
    return node->type == AST_VARIABLE_DECLARATION && node->str && node->global &&
           node->as.variable_declaration.value && node->as.variable_declaration.value->type != AST_STRING;
}

static int emit_global_strings(FILE *output)
{
    for (size_t i = 0; i < root->as.program.statements.count; i++) {
        const ASTNode *node = root->as.program.statements.items[i];
        if (deferred(node) &&
            (fputs("    h_global(&", output) == EOF || !emit_slice(output, node->as.variable_declaration.name) ||
             fputs(", ", output) == EOF || !emit_expression(output, node->as.variable_declaration.value) ||
             fputs(");\n    h_drain(h_mark);\n", output) == EOF))
            return 0;
    }
    return 1;
}

static int emit_hoisted(FILE *output, const ASTNode *node)
{
    if (!node)
        return 1;
    switch (node->type) {
        case AST_VARIABLE_DECLARATION:
            return !(node->str && node->id) ||
                   fprintf(output, "    const char *h_local_%u __attribute__((cleanup(h_unset))) = \"\";\n",
                           node->id) >= 0;
        case AST_BLOCK:
            for (size_t i = 0; i < node->as.block.statements.count; i++)
                if (!emit_hoisted(output, node->as.block.statements.items[i]))
                    return 0;
            return 1;
        case AST_IF:
            return emit_hoisted(output, node->as.if_statement.body) &&
                   emit_hoisted(output, node->as.if_statement.else_branch);
        case AST_WHILE: return emit_hoisted(output, node->as.while_statement.body);
        case AST_DO_WHILE: return emit_hoisted(output, node->as.do_while_statement.body);
        case AST_FOR: return emit_hoisted(output, node->as.for_statement.body);
        case AST_LABEL: return emit_hoisted(output, node->as.label.statement);
        case AST_CASE: return emit_hoisted(output, node->as.case_statement.body);
        case AST_SWITCH:
            for (size_t i = 0; i < node->as.switch_statement.cases.count; i++)
                if (!emit_hoisted(output, node->as.switch_statement.cases.items[i]))
                    return 0;
            return 1;
        default:
            return 1;
    }
}

static int emit_function_body(FILE *output, const ASTNode *node, unsigned int depth)
{
    if (!strings_used)
        return emit_block(output, node->as.function.body, depth);
    in_main = slice_is(node->as.function.name, "main");
    returns_string = node->str;
    hoisting = node->has_goto;
    if (fputs("{\n    size_t h_mark = h_pool.top;\n    (void)h_mark;\n", output) == EOF)
        return 0;
    for (size_t i = 0; i < node->as.function.parameters.count; i++) {
        const ASTNode *p = node->as.function.parameters.items[i];
        if (p->str &&
            (fprintf(output, "    const char **h_param_%zu __attribute__((cleanup(h_unparam), unused)) = &", i) < 0 ||
             !emit_slice(output, p->as.parameter.name) || fputs(";\n    h_keep(", output) == EOF ||
             !emit_slice(output, p->as.parameter.name) || fputs(");\n", output) == EOF))
            return 0;
    }
    if (in_main && !emit_global_strings(output))
        return 0;
    if (hoisting && !emit_hoisted(output, node->as.function.body))
        return 0;
    int ok = emit_block_contents(output, node->as.function.body, depth + 1) && fputc('}', output) != EOF;
    hoisting = 0;
    return ok;
}

static int emit_block_contents(FILE *output, const ASTNode *node, unsigned int depth)
{
    if (!node || node->type != AST_BLOCK)
        return 0;
    for (size_t i = 0; i < node->as.block.statements.count; i++) {
        const ASTNode *child = node->as.block.statements.items[i];
        if (strings_used && child->type != AST_LABEL && !emit_drain(output, depth))
            return 0;
        if (!emit_statement(output, child, depth))
            return 0;
    }
    return 1;
}

static int emit_block(FILE *output, const ASTNode *node, unsigned int depth)
{
    if (!node || node->type != AST_BLOCK)
        return 0;
    if (fputs("{\n", output) == EOF)
        return 0;
    if (!emit_block_contents(output, node, depth + 1))
        return 0;
    if (!emit_indent(output, depth) || fputc('}', output) == EOF)
        return 0;
    return 1;
}

static int emit_if_chain(FILE *output, const ASTNode *node, unsigned int depth)
{
    if (fputs("if (!!(", output) == EOF ||
        !emit_expression(output, node->as.if_statement.condition) ||
        fputs(")) ", output) == EOF ||
        !emit_block(output, node->as.if_statement.body, depth))
        return 0;

    if (node->as.if_statement.else_branch) {
        const ASTNode *branch = node->as.if_statement.else_branch;
        if (fputs(" else ", output) == EOF)
            return 0;
        if (branch->type == AST_IF) {
            if (!emit_if_chain(output, branch, depth))
                return 0;
        } else if (!emit_block(output, branch, depth)) {
            return 0;
        }
    }
    return 1;
}

static int emit_if(FILE *output, const ASTNode *node, unsigned int depth)
{
    return emit_indent(output, depth) &&
           emit_if_chain(output, node, depth) &&
           fputc('\n', output) != EOF;
}

static size_t range_counter;

static int emit_range_for(FILE *output, const ASTNode *node, unsigned int depth)
{
    const ASTNode *iterable = node->as.for_statement.iterable;
    if (!iterable || iterable->type != AST_CALL_EXPR || !iterable->as.call_expr.callee ||
        iterable->as.call_expr.callee->type != AST_IDENTIFIER)
        return 0;

    SourceSlice callee = iterable->as.call_expr.callee->as.identifier.name;
    if (!slice_is(callee, "range"))
        return 0;

    const ASTNodeList *args = &iterable->as.call_expr.arguments;
    if (args->count < 1 || args->count > 3)
        return 0;

    size_t id = range_counter++;
    if (!emit_indent(output, depth) || fputs("{\n", output) == EOF)
        return 0;

    if (!emit_indent(output, depth + 1) ||
        fprintf(output, "int hcl_range_start_%zu = ", id) < 0)
        return 0;
    if (args->count == 1) {
        if (fputs("0", output) == EOF)
            return 0;
    } else if (!emit_expression(output, args->items[0])) {
        return 0;
    }
    if (fputs(";\n", output) == EOF)
        return 0;

    if (!emit_indent(output, depth + 1) ||
        fprintf(output, "int hcl_range_stop_%zu = ", id) < 0)
        return 0;
    if (!emit_expression(output, args->items[args->count == 1 ? 0 : 1]) ||
        fputs(";\n", output) == EOF)
        return 0;

    if (!emit_indent(output, depth + 1) ||
        fprintf(output, "int hcl_range_step_%zu = ", id) < 0)
        return 0;
    if (args->count == 3) {
        if (!emit_expression(output, args->items[2]))
            return 0;
    } else if (fputc('1', output) == EOF) {
        return 0;
    }
    if (fputs(";\n", output) == EOF || !emit_indent(output, depth + 1) ||
        fprintf(output,
                "if (hcl_range_step_%zu == 0) { fputs(\"range() step cannot be zero\\n\", stderr); exit(EXIT_FAILURE); }\n",
                id) < 0 ||
        !emit_indent(output, depth + 1) || fputs("for (int ", output) == EOF ||
        !emit_slice(output, node->as.for_statement.variable) ||
        fprintf(output,
                " = hcl_range_start_%zu; (hcl_range_step_%zu > 0 ? ", id, id) < 0 ||
        !emit_slice(output, node->as.for_statement.variable) ||
        fprintf(output, " < hcl_range_stop_%zu : ", id) < 0 ||
        !emit_slice(output, node->as.for_statement.variable) ||
        fprintf(output, " > hcl_range_stop_%zu); ", id) < 0 ||
        !emit_slice(output, node->as.for_statement.variable) ||
        fputs(" = hcl_next(", output) == EOF ||
        !emit_slice(output, node->as.for_statement.variable) ||
        fprintf(output, ", hcl_range_step_%zu, hcl_range_stop_%zu)) ", id, id) < 0 ||
        !emit_block(output, node->as.for_statement.body, depth + 1) ||
        fputc('\n', output) == EOF || !emit_indent(output, depth) ||
        fputs("}\n", output) == EOF)
        return 0;

    return 1;
}

static int emit_statement(FILE *output, const ASTNode *node, unsigned int depth)
{
    if (!node)
        return 0;

    switch (node->type) {
        case AST_PROGRAM:
            for (size_t i = 0; i < node->as.program.statements.count; i++) {
                if (!emit_statement(output, node->as.program.statements.items[i], depth))
                    return 0;
            }
            return 1;

        case AST_BLOCK:
            if (!emit_indent(output, depth) || !emit_block(output, node, depth))
                return 0;
            return fputc('\n', output) != EOF;

        case AST_FUNCTION:
            if (!emit_indent(output, depth) || !emit_type(output, node->as.function.return_type) ||
                fputc(' ', output) == EOF || !emit_slice(output, node->as.function.name) ||
                fputc('(', output) == EOF || !emit_parameters(output, &node->as.function.parameters) ||
                fputs(") ", output) == EOF || !emit_function_body(output, node, depth))
                return 0;
            return fputs("\n\n", output) != EOF;

        case AST_VARIABLE_DECLARATION:
            if (hoisting && node->str && node->id) {
                const ASTNode *init = node->as.variable_declaration.value;
                return emit_indent(output, depth) && fprintf(output, "h_set(&h_local_%u, ", node->id) >= 0 &&
                       (init ? emit_expression(output, init) : fputs("\"\"", output) != EOF) &&
                       fputs(");\n", output) != EOF;
            }
            if (!emit_indent(output, depth) ||
                !emit_type(output, node->as.variable_declaration.declared_type) ||
                fputc(' ', output) == EOF || !emit_slice(output, node->as.variable_declaration.name))
                return 0;
            if (node->as.variable_declaration.array_size) {
                if (fputc('[', output) == EOF ||
                    !emit_expression(output, node->as.variable_declaration.array_size) ||
                    fputc(']', output) == EOF)
                    return 0;
            }
            if (node->str) {
                const ASTNode *init = node->as.variable_declaration.value;
                if (!node->global && fputs(" __attribute__((cleanup(h_unset))) = h_keep(", output) == EOF)
                    return 0;
                if (node->global && fputs(" = ", output) == EOF)
                    return 0;
                if (init && !deferred(node) ? !emit_expression(output, init) : fputs("\"\"", output) == EOF)
                    return 0;
                if (!node->global && fputc(')', output) == EOF)
                    return 0;
            } else if (node->as.variable_declaration.value) {
                if (fputs(" = ", output) == EOF ||
                    !emit_expression(output, node->as.variable_declaration.value))
                    return 0;
            } else if (fputs(" = {0}", output) == EOF) {
                return 0;
            }
            return fputs(";\n", output) != EOF;

        case AST_ASSIGNMENT: {
            const ASTNode *target = node->as.assignment.target;
            const ASTNode *value = node->as.assignment.value;
            if (strings_used && target->str) {
                int add = node->as.assignment.op == TOKEN_PLUS_ASSIGN;
                int variable = target->type == AST_IDENTIFIER;
                if (!emit_indent(output, depth))
                    return 0;
                if (variable) {
                    const char *fn = target->global ? "h_global" : add ? "h_append" : "h_set";
                    if (fprintf(output, "%s(&", fn) < 0 || !emit_expression(output, target) ||
                        fputs(", ", output) == EOF)
                        return 0;
                    if (add && target->global &&
                        (fputs("h_cat(2, (const char *[]){", output) == EOF || !emit_expression(output, target) ||
                         fputs(", ", output) == EOF || !emit_expression(output, value) ||
                         fputs("})", output) == EOF))
                        return 0;
                    if (!(add && target->global) && !emit_expression(output, value))
                        return 0;
                    return fputs(");\n", output) != EOF;
                }
                if (add)
                    return fputs("h_pinadd(&(", output) != EOF && emit_expression(output, target) &&
                           fputs("), ", output) != EOF && emit_expression(output, value) &&
                           fputs(");\n", output) != EOF;
                return emit_expression(output, target) && fputs(" = h_pin(", output) != EOF &&
                       emit_expression(output, value) && fputs(");\n", output) != EOF;
            }
            const char *op = assignment_operator(node->as.assignment.op);
            if (!op || !emit_indent(output, depth) ||
                !emit_expression(output, node->as.assignment.target) ||
                fprintf(output, " %s ", op) < 0 ||
                !emit_expression(output, node->as.assignment.value))
                return 0;
            return fputs(";\n", output) != EOF;
        }

        case AST_RETURN:
            if (!emit_indent(output, depth) || fputs("return", output) == EOF)
                return 0;
            if (strings_used && returns_string && node->as.return_statement.value)
                return fputs(" h_ret(h_mark, ", output) != EOF &&
                       emit_expression(output, node->as.return_statement.value) &&
                       fputs(");\n", output) != EOF;
            if (node->as.return_statement.value &&
                (fputc(' ', output) == EOF || !emit_expression(output, node->as.return_statement.value)))
                return 0;
            return fputs(";\n", output) != EOF;

        case AST_IF:
            return emit_if(output, node, depth);

        case AST_WHILE:
            if (!emit_indent(output, depth) || fputs("while (!!(", output) == EOF ||
                !emit_expression(output, node->as.while_statement.condition) ||
                fputs(")) ", output) == EOF || !emit_block(output, node->as.while_statement.body, depth))
                return 0;
            return fputc('\n', output) != EOF;

        case AST_FOR:
            if (!emit_range_for(output, node, depth)) {
                fprintf(stderr, "Code generation error: only range(...) iteration is currently supported.\n");
                return 0;
            }
            return 1;

        case AST_DO_WHILE:
            if (!emit_indent(output, depth) || fputs("do ", output) == EOF ||
                !emit_block(output, node->as.do_while_statement.body, depth) ||
                fputs(" while (!!(", output) == EOF ||
                !emit_expression(output, node->as.do_while_statement.condition) ||
                fputs("));\n", output) == EOF)
                return 0;
            return 1;

        case AST_BREAK:
            return emit_indent(output, depth) && fputs("break;\n", output) != EOF;

        case AST_CONTINUE:
            return emit_indent(output, depth) && fputs("continue;\n", output) != EOF;

        case AST_GOTO:
            return emit_indent(output, depth) && fputs("goto ", output) != EOF &&
                   emit_slice(output, node->as.jump.name) && fputs(";\n", output) != EOF;

        case AST_LABEL:
            if (!emit_indent(output, depth) || !emit_slice(output, node->as.label.name) ||
                fputs(":\n", output) == EOF)
                return 0;
            if (strings_used && !emit_drain(output, depth + 1))
                return 0;
            if (node->as.label.statement)
                return emit_statement(output, node->as.label.statement, depth + 1);
            return emit_indent(output, depth + 1) && fputs(";\n", output) != EOF;

        case AST_STRUCT_DECLARATION:
            if (!emit_indent(output, depth))
                return 0;
            if (fputs("struct ", output) == EOF ||
                !emit_slice(output, node->as.struct_declaration.name) || fputs(" {\n", output) == EOF)
                return 0;
            for (size_t i = 0; i < node->as.struct_declaration.fields.count; i++) {
                const ASTNode *field = node->as.struct_declaration.fields.items[i];
                if (!emit_indent(output, depth + 1) ||
                    !emit_type(output, field->as.struct_field.declared_type) ||
                    fputc(' ', output) == EOF || !emit_slice(output, field->as.struct_field.name))
                    return 0;
                if (field->as.struct_field.array_size &&
                    (fputc('[', output) == EOF ||
                     !emit_expression(output, field->as.struct_field.array_size) ||
                     fputc(']', output) == EOF))
                    return 0;
                if (fputs(";\n", output) == EOF)
                    return 0;
            }
            if (!emit_indent(output, depth) || fputc('}', output) == EOF)
                return 0;
            return fputs(";\n", output) != EOF;

        case AST_TYPEDEF:
            return emit_indent(output, depth) && fputs("typedef ", output) != EOF &&
                   emit_type(output, node->as.typedef_declaration.original_type) &&
                   fputc(' ', output) != EOF && emit_slice(output, node->as.typedef_declaration.alias) &&
                   fputs(";\n", output) != EOF;

        case AST_PREPROCESSOR:
            return emit_raw(output, node->as.preprocessor.source) && fputc('\n', output) != EOF;

        case AST_SWITCH:
            if (!emit_indent(output, depth) || fputs("switch (", output) == EOF ||
                !emit_expression(output, node->as.switch_statement.expression) || fputs(") {\n", output) == EOF)
                return 0;
            for (size_t i = 0; i < node->as.switch_statement.cases.count; i++) {
                if (!emit_statement(output, node->as.switch_statement.cases.items[i], depth + 1))
                    return 0;
            }
            if (!emit_indent(output, depth) || fputs("}\n", output) == EOF)
                return 0;
            return 1;

        case AST_CASE: {
            if (!emit_indent(output, depth))
                return 0;
            if (node->as.case_statement.value) {
                if (fputs("case ", output) == EOF ||
                    !emit_expression(output, node->as.case_statement.value) || fputs(": ", output) == EOF)
                    return 0;
            } else if (fputs("default: ", output) == EOF) {
                return 0;
            }
            if (!emit_block(output, node->as.case_statement.body, depth))
                return 0;
            const ASTNode *last = NULL;
            const ASTNode *body = node->as.case_statement.body;
            if (body && body->type == AST_BLOCK && body->as.block.statements.count)
                last = body->as.block.statements.items[body->as.block.statements.count - 1];
            if (!last || (last->type != AST_FALLTHROUGH && last->type != AST_BREAK &&
                          last->type != AST_RETURN && last->type != AST_GOTO)) {
                if (fputs(" break;", output) == EOF)
                    return 0;
            }
            return fputc('\n', output) != EOF;
        }

        case AST_FALLTHROUGH:
            return emit_indent(output, depth) && fputs("H_FALLTHROUGH;\n", output) != EOF;

        case AST_TRY:
            fprintf(stderr, "Code generation error: try/catch requires a defined exception-raising mechanism, which H does not yet provide.\n");
            return 0;

        case AST_EXPRESSION_STATEMENT:
            return emit_indent(output, depth) &&
                   emit_expression(output, node->as.expression_statement.expression) &&
                   fputs(";\n", output) != EOF;

        default:
            fprintf(stderr, "Code generation error: unsupported statement node type %d.\n", (int)node->type);
            return 0;
    }
}

static int emit_function_prototype(FILE *output, const ASTNode *node)
{
    if (!node || node->type != AST_FUNCTION)
        return 0;
    return emit_type(output, node->as.function.return_type) &&
           fputc(' ', output) != EOF &&
           emit_slice(output, node->as.function.name) &&
           fputc('(', output) != EOF &&
           emit_parameters(output, &node->as.function.parameters) &&
           fputs(");\n", output) != EOF;
}

int codegen_generate(const ASTNode *program, FILE *output)
{
    range_counter = 0;
    if (!program || program->type != AST_PROGRAM || !output)
        return 0;

    strings_used = program->str;
    root = program;
    hoisting = 0;
    in_main = returns_string = 0;

    if (fputs("#ifdef __clang__\n#pragma clang diagnostic ignored \"-Wgnu-auto-type\"\n#endif\n#include <stdio.h>\n#include <stdbool.h>\n#include <stddef.h>\n#include <stdint.h>\n#include <stdlib.h>\n#include <string.h>\ntypedef const char *string;\nstatic inline __attribute__((unused)) const char *hcl_text(const char *s) { return s ? s : \"\"; }\nstatic inline __attribute__((unused)) int hcl_next(int i, int step, int stop) { int n; return __builtin_add_overflow(i, step, &n) ? stop : n; }\n#if defined(__GNUC__) && __GNUC__ >= 7\n#define H_FALLTHROUGH __attribute__((fallthrough))\n#else\n#define H_FALLTHROUGH ((void)0)\n#endif\n", output) == EOF)
        return 0;

    for (size_t i = 0; strings_used && i < sizeof(string_runtime) / sizeof(*string_runtime); i++)
        if (fputs(string_runtime[i], output) == EOF)
            return 0;

    for (size_t i = 0; i < program->as.program.statements.count; i++) {
        const ASTNode *node = program->as.program.statements.items[i];
        if (node && node->type == AST_PREPROCESSOR) {
            if (!emit_statement(output, node, 0))
                return 0;
        }
    }

    if (fputc('\n', output) == EOF)
        return 0;

    for (size_t i = 0; i < program->as.program.statements.count; i++) {
        const ASTNode *node = program->as.program.statements.items[i];
        if (node && node->type == AST_STRUCT_DECLARATION &&
            (fputs("typedef struct ", output) == EOF || !emit_slice(output, node->as.struct_declaration.name) ||
             fputc(' ', output) == EOF || !emit_slice(output, node->as.struct_declaration.name) ||
             fputs(";\n", output) == EOF))
            return 0;
    }

    for (size_t i = 0; i < program->as.program.statements.count; i++) {
        const ASTNode *node = program->as.program.statements.items[i];
        if (node && (node->type == AST_STRUCT_DECLARATION || node->type == AST_TYPEDEF)) {
            if (!emit_statement(output, node, 0))
                return 0;
        }
    }

    for (size_t i = 0; i < program->as.program.statements.count; i++) {
        const ASTNode *node = program->as.program.statements.items[i];
        if (node && node->type == AST_FUNCTION) {
            if (!emit_function_prototype(output, node))
                return 0;
        }
    }

    for (size_t i = 0; i < program->as.program.statements.count; i++) {
        const ASTNode *node = program->as.program.statements.items[i];
        if (node && node->type == AST_VARIABLE_DECLARATION) {
            if (!emit_statement(output, node, 0))
                return 0;
        }
    }

    if (fputc('\n', output) == EOF)
        return 0;

    for (size_t i = 0; i < program->as.program.statements.count; i++) {
        const ASTNode *node = program->as.program.statements.items[i];
        if (!node)
            return 0;
        if (node->type == AST_PREPROCESSOR || node->type == AST_STRUCT_DECLARATION ||
            node->type == AST_TYPEDEF || node->type == AST_VARIABLE_DECLARATION)
            continue;
        if (node->type != AST_FUNCTION) {
            fprintf(stderr, "Code generation error: AST node type %d is not valid at file scope.\n",
                    (int)node->type);
            return 0;
        }
        if (!emit_statement(output, node, 0))
            return 0;
    }

    return !ferror(output);
}
