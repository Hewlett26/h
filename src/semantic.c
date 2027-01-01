#include "semantic.h"

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_TYPE_WORDS 12

typedef enum { SYMBOL_VARIABLE, SYMBOL_FUNCTION, SYMBOL_TYPE } SymbolKind;
typedef struct Symbol Symbol;
typedef struct Scope Scope;
typedef struct StructInfo StructInfo;
typedef struct FunctionInfo FunctionInfo;

typedef struct {
    SourceSlice *labels;
    size_t label_count;
    size_t label_capacity;
    SourceSlice *jumps;
    size_t jump_count;
    size_t jump_capacity;
} FunctionLabels;

struct Symbol {
    SourceSlice name;
    SemanticType type;
    SymbolKind kind;
    FunctionInfo *function;
    Symbol *next;
    int is_global;
    unsigned int id;
};

struct Scope {
    Scope *parent;
    Symbol *symbols;
    Symbol **table;
    size_t capacity;
    size_t count;
};

struct StructInfo {
    SourceSlice name;
    Symbol *fields;
    int defined;
    StructInfo *next;
};

struct FunctionInfo {
    SemanticType return_type;
    SemanticType *parameter_types;
    size_t parameter_count;
};

typedef struct {
    SemanticResult result;
    Scope *scope;
    StructInfo *structs;
    int loop_depth;
    int switch_depth;
    int fallthrough_allowed;
    int range_context;
    SemanticType current_return;
    int in_function;
    FunctionLabels labels;
} Analyzer;

static SemanticType type_make(SemanticTypeKind kind)
{
    SemanticType type = {0};
    type.kind = kind;
    return type;
}

static int slice_valid(SourceSlice s)
{
    return s.start != NULL && s.length != 0;
}

static int slice_equal(SourceSlice a, SourceSlice b)
{
    return a.length == b.length && a.start && b.start &&
           memcmp(a.start, b.start, a.length) == 0;
}

static int slice_is(SourceSlice a, const char *text)
{
    size_t n = strlen(text);
    return a.start && a.length == n && memcmp(a.start, text, n) == 0;
}

static SourceSlice slice_trim(SourceSlice s)
{
    while (s.length && isspace((unsigned char)*s.start)) {
        ++s.start;
        --s.length;
    }
    while (s.length && isspace((unsigned char)s.start[s.length - 1]))
        --s.length;
    return s;
}

static void report(Analyzer *a, const char *message, SourceSlice name)
{
    if (name.start && name.length) {
        fprintf(stderr, "Semantic error: %.*s: %s\n",
                (int)name.length, name.start, message);
    } else {
        fprintf(stderr, "Semantic error: %s\n", message);
    }
    ++a->result.errors;
}

static Scope *scope_new(Scope *parent)
{
    Scope *scope = calloc(1, sizeof(*scope));
    if (scope)
        scope->parent = parent;
    return scope;
}

static void function_info_free(FunctionInfo *info)
{
    if (!info)
        return;
    free(info->parameter_types);
    free(info);
}

static void scope_free(Scope *scope)
{
    if (!scope)
        return;
    Symbol *symbol = scope->symbols;
    while (symbol) {
        Symbol *next = symbol->next;
        function_info_free(symbol->function);
        free(symbol);
        symbol = next;
    }
    free(scope->table);
    free(scope);
}

static size_t slice_hash(SourceSlice name)
{
    size_t hash = 2166136261u;
    for (size_t i = 0; i < name.length; i++)
        hash = (hash ^ (unsigned char)name.start[i]) * 16777619u;
    return hash;
}

static void table_put(Symbol **table, size_t capacity, Symbol *symbol)
{
    size_t i = slice_hash(symbol->name) & (capacity - 1);
    while (table[i])
        i = (i + 1) & (capacity - 1);
    table[i] = symbol;
}

static void scope_index(Scope *scope, Symbol *added)
{
    scope->count++;
    if (scope->count <= 8)
        return;
    if (scope->table && scope->count * 2 <= scope->capacity) {
        table_put(scope->table, scope->capacity, added);
        return;
    }
    size_t capacity = scope->capacity ? scope->capacity * 2 : 32;
    Symbol **table = calloc(capacity, sizeof(*table));
    free(scope->table);
    scope->table = table;
    scope->capacity = table ? capacity : 0;
    if (!table)
        return;
    for (Symbol *s = scope->symbols; s; s = s->next)
        table_put(table, capacity, s);
}

static Symbol *lookup_local(Scope *scope, SourceSlice name)
{
    if (scope && scope->table) {
        size_t mask = scope->capacity - 1;
        for (size_t i = slice_hash(name) & mask; scope->table[i]; i = (i + 1) & mask)
            if (slice_equal(scope->table[i]->name, name))
                return scope->table[i];
        return NULL;
    }
    for (Symbol *s = scope ? scope->symbols : NULL; s; s = s->next)
        if (slice_equal(s->name, name))
            return s;
    return NULL;
}

static Symbol *lookup(Scope *scope, SourceSlice name)
{
    for (Scope *s = scope; s; s = s->parent) {
        Symbol *found = lookup_local(s, name);
        if (found)
            return found;
    }
    return NULL;
}

typedef struct {
    SourceSlice name;
    int is_type;
} UserName;

static UserName *user_names;
static size_t user_name_count, user_name_capacity;
static int user_names_sorted;

static int compare_names(const void *left, const void *right)
{
    const SourceSlice *a = &((const UserName *)left)->name, *b = &((const UserName *)right)->name;
    size_t length = a->length < b->length ? a->length : b->length;
    int order = memcmp(a->start, b->start, length);
    return order ? order : (a->length > b->length) - (a->length < b->length);
}

static void note_name(Analyzer *a, SourceSlice name, int is_type)
{
    if (!name.start || !name.length || (name.length == 4 && !memcmp(name.start, "main", 4)))
        return;
    if (user_name_count == user_name_capacity) {
        size_t capacity = user_name_capacity ? user_name_capacity * 2 : 64;
        UserName *grown = realloc(user_names, capacity * sizeof(*grown));
        if (!grown) {
            report(a, "out of memory recording a name", name);
            return;
        }
        user_names = grown;
        user_name_capacity = capacity;
    }
    user_names[user_name_count++] = (UserName){name, is_type};
    user_names_sorted = 0;
}

int semantic_user_name(const char *start, size_t length, int as_type)
{
    if (!user_name_count)
        return 0;
    if (!user_names_sorted) {
        qsort(user_names, user_name_count, sizeof(*user_names), compare_names);
        size_t kept = 0;
        for (size_t i = 1; i < user_name_count; i++) {
            if (compare_names(&user_names[kept], &user_names[i]))
                user_names[++kept] = user_names[i];
            else
                user_names[kept].is_type |= user_names[i].is_type;
        }
        user_name_count = kept + 1;
        user_names_sorted = 1;
    }
    UserName key = {{start, length}, 0};
    const UserName *found = bsearch(&key, user_names, user_name_count, sizeof(*user_names), compare_names);
    return found && (!as_type || found->is_type);
}

static Symbol *declare_symbol(Analyzer *a, Scope *scope, SourceSlice name,
                              SemanticType type, SymbolKind kind)
{
    if (!slice_valid(name)) {
        report(a, "declaration has an empty name", name);
        return NULL;
    }
    if (lookup_local(scope, name)) {
        report(a, "duplicate declaration in the same scope", name);
        return NULL;
    }
    Symbol *symbol = calloc(1, sizeof(*symbol));
    if (!symbol) {
        report(a, "out of memory while creating symbol", name);
        return NULL;
    }
    note_name(a, name, kind == SYMBOL_TYPE);
    symbol->name = name;
    symbol->type = type;
    symbol->kind = kind;
    symbol->next = scope->symbols;
    scope->symbols = symbol;
    symbol->is_global = !scope->parent;
    scope_index(scope, symbol);
    return symbol;
}

static int type_is_numeric(SemanticType t)
{
    return t.pointer_depth == 0 && t.array_depth == 0 &&
           (t.kind == TYPE_CHAR || t.kind == TYPE_INT ||
            t.kind == TYPE_FLOAT || t.kind == TYPE_DOUBLE);
}

static int type_is_integer(SemanticType t)
{
    return t.pointer_depth == 0 && t.array_depth == 0 &&
           (t.kind == TYPE_CHAR || t.kind == TYPE_INT || t.kind == TYPE_BOOL);
}

static int type_is_scalar(SemanticType t)
{
    if (t.array_depth != 0)
        return 0;
    return type_is_numeric(t) ||
           (t.kind == TYPE_BOOL && t.pointer_depth == 0) ||
           t.pointer_depth != 0 || t.kind == TYPE_NULL;
}

static int type_same(SemanticType a, SemanticType b)
{
    if (a.kind != b.kind || a.pointer_depth != b.pointer_depth ||
        a.array_depth != b.array_depth || a.is_unsigned != b.is_unsigned ||
        (a.bit_width && b.bit_width && a.bit_width != b.bit_width))
        return 0;
    if (a.kind == TYPE_STRUCT)
        return slice_equal(a.name, b.name);
    return 1;
}

static int assignable(SemanticType dst, SemanticType src)
{
    if (dst.kind == TYPE_ERROR || src.kind == TYPE_ERROR)
        return 1;

                                                                         
                                                                         
    if (dst.array_depth || src.array_depth)
        return type_same(dst, src);

    if (type_same(dst, src))
        return 1;

    if (dst.pointer_depth && src.kind == TYPE_NULL && !src.pointer_depth)
        return 1;

    if (dst.pointer_depth || src.pointer_depth) {
        if (!dst.pointer_depth || !src.pointer_depth ||
            dst.pointer_depth != src.pointer_depth)
            return 0;
        if (dst.kind == TYPE_VOID || src.kind == TYPE_VOID)
            return 1;
        if (dst.kind != src.kind)
            return 0;
        if (dst.kind == TYPE_STRUCT)
            return slice_equal(dst.name, src.name);
        return dst.kind == TYPE_CHAR || dst.kind == TYPE_INT ||
               dst.kind == TYPE_BOOL || dst.kind == TYPE_FLOAT ||
               dst.kind == TYPE_DOUBLE;
    }

    if (type_is_numeric(dst) && type_is_numeric(src)) {
                                                                  
        if (dst.kind == TYPE_DOUBLE)
            return 1;
        if (dst.kind == TYPE_FLOAT)
            return src.kind != TYPE_DOUBLE;
        if (src.kind == TYPE_CHAR)
            return 1;
        if (dst.kind == TYPE_INT && src.kind == TYPE_INT) {
            unsigned dst_width = dst.bit_width ? dst.bit_width : 32;
            unsigned src_width = src.bit_width ? src.bit_width : 32;
            if (dst_width >= src_width &&
                (dst.is_unsigned == src.is_unsigned || dst.is_unsigned))
                return 1;
        }
    }
    return 0;
}

static StructInfo *find_struct(Analyzer *a, SourceSlice name)
{
    for (StructInfo *s = a->structs; s; s = s->next)
        if (slice_equal(s->name, name))
            return s;
    return NULL;
}

                                                                                 
static SemanticType resolve_type(Analyzer *a, SourceSlice raw)
{
    SourceSlice s = slice_trim(raw);
    SemanticType t = type_make(TYPE_UNKNOWN);
    if (!slice_valid(s))
        return t;

    size_t i = 0, words = 0;
    char parts[MAX_TYPE_WORDS][24];
    size_t offsets[MAX_TYPE_WORDS];
    unsigned pointers = 0;
    while (i < s.length) {
        while (i < s.length && (isspace((unsigned char)s.start[i]) || s.start[i] == '*')) {
            if (s.start[i] == '*')
                ++pointers;
            ++i;
        }
        if (i == s.length)
            break;
        size_t begin = i;
        while (i < s.length && (isalnum((unsigned char)s.start[i]) || s.start[i] == '_'))
            ++i;
        if (begin == i || words == MAX_TYPE_WORDS)
            return t;
        size_t n = i - begin;
        if (n >= sizeof(parts[0]))
            return t;
        offsets[words] = begin;
        memcpy(parts[words], s.start + begin, n);
        parts[words][n] = '\0';
        ++words;
    }
    if (!words)
        return t;

    size_t first = 0;
    while (first < words &&
           (strcmp(parts[first], "const") == 0 || strcmp(parts[first], "volatile") == 0 ||
            strcmp(parts[first], "static") == 0 || strcmp(parts[first], "extern") == 0)) {
        if (strcmp(parts[first], "const") == 0)
            t.is_const = 1;
        ++first;
    }
    if (first >= words)
        return t;

    size_t count = words - first;
    const char *base = parts[first];
    if (count == 1) {
        if (strcmp(base, "void") == 0) t.kind = TYPE_VOID;
        else if (strcmp(base, "bool") == 0 || strcmp(base, "_Bool") == 0) t.kind = TYPE_BOOL;
        else if (strcmp(base, "char") == 0) { t.kind = TYPE_CHAR; t.bit_width = 8; }
        else if (strcmp(base, "float") == 0) { t.kind = TYPE_FLOAT; t.bit_width = 32; }
        else if (strcmp(base, "double") == 0) { t.kind = TYPE_DOUBLE; t.bit_width = 64; }
        else if (strcmp(base, "string") == 0) t.kind = TYPE_STRING;
        else if (strcmp(base, "int") == 0 || strcmp(base, "signed") == 0) { t.kind = TYPE_INT; t.bit_width = 32; }
        else if (strcmp(base, "unsigned") == 0) { t.kind = TYPE_INT; t.is_unsigned = 1; t.bit_width = 32; }
        else if (strcmp(base, "short") == 0) { t.kind = TYPE_INT; t.bit_width = 16; }
        else if (strcmp(base, "long") == 0) { t.kind = TYPE_INT; t.bit_width = 64; }
        else if (strcmp(base, "byte") == 0 || strcmp(base, "uint8_t") == 0) { t.kind = TYPE_INT; t.is_unsigned = 1; t.bit_width = 8; }
        else if (strcmp(base, "uint16_t") == 0) { t.kind = TYPE_INT; t.is_unsigned = 1; t.bit_width = 16; }
        else if (strcmp(base, "uint32_t") == 0) { t.kind = TYPE_INT; t.is_unsigned = 1; t.bit_width = 32; }
        else if (strcmp(base, "uint64_t") == 0) { t.kind = TYPE_INT; t.is_unsigned = 1; t.bit_width = 64; }
        else if (strcmp(base, "int8_t") == 0) { t.kind = TYPE_INT; t.bit_width = 8; }
        else if (strcmp(base, "int16_t") == 0) { t.kind = TYPE_INT; t.bit_width = 16; }
        else if (strcmp(base, "int32_t") == 0) { t.kind = TYPE_INT; t.bit_width = 32; }
        else if (strcmp(base, "int64_t") == 0) { t.kind = TYPE_INT; t.bit_width = 64; }
        else if (strcmp(base, "size_t") == 0 || strcmp(base, "uintptr_t") == 0 || strcmp(base, "uintmax_t") == 0) { t.kind = TYPE_INT; t.is_unsigned = 1; t.bit_width = 64; }
        else if (strcmp(base, "ptrdiff_t") == 0 || strcmp(base, "intptr_t") == 0 || strcmp(base, "intmax_t") == 0) { t.kind = TYPE_INT; t.bit_width = 64; }
        else if (strcmp(base, "wchar_t") == 0 || strcmp(base, "wint_t") == 0) { t.kind = TYPE_INT; t.bit_width = 32; }
        else {
            SourceSlice name = { s.start + offsets[first], strlen(base) };
            Symbol *alias = lookup(a->scope, name);
            if (alias && alias->kind == SYMBOL_TYPE)
                t = alias->type;
            else if (find_struct(a, name)) { t.kind = TYPE_STRUCT; t.name = name; }
            else { t.kind = TYPE_UNKNOWN; }
        }
    } else if (count == 2 && strcmp(parts[first], "struct") == 0) {
        t.kind = TYPE_STRUCT;
        t.name.start = s.start + offsets[first + 1];
        t.name.length = strlen(parts[first + 1]);
    } else {
        int is_unsigned = 0, is_signed = 0, is_short = 0;
        unsigned longs = 0;
        int has_int = 0, has_char = 0, has_double = 0, has_float = 0;
        for (size_t k = first; k < words; ++k) {
            if (!strcmp(parts[k], "unsigned")) is_unsigned = 1;
            else if (!strcmp(parts[k], "signed")) is_signed = 1;
            else if (!strcmp(parts[k], "short")) is_short = 1;
            else if (!strcmp(parts[k], "long")) ++longs;
            else if (!strcmp(parts[k], "int")) has_int = 1;
            else if (!strcmp(parts[k], "char")) has_char = 1;
            else if (!strcmp(parts[k], "double")) has_double = 1;
            else if (!strcmp(parts[k], "float")) has_float = 1;
            else return t;
        }
        (void)is_signed;
        if (has_char && !has_int && !is_short && !longs) { t.kind = TYPE_CHAR; t.bit_width = 8; t.is_unsigned = is_unsigned; }
        else if (has_float && count == 1) { t.kind = TYPE_FLOAT; t.bit_width = 32; }
        else if (has_double && longs <= 1 && count <= 2) { t.kind = TYPE_DOUBLE; t.bit_width = longs ? 80 : 64; }
        else if (!has_char && !has_float && !has_double && (has_int || is_short || longs || is_unsigned || is_signed)) {
            t.kind = TYPE_INT; t.is_unsigned = is_unsigned;
            t.bit_width = is_short ? 16 : (longs ? 64 : 32);
        }
    }
    t.pointer_depth += pointers;
    return t;
}

static SemanticType analyze_expr(Analyzer *a, const ASTNode *node);
static void analyze_statement(Analyzer *a, const ASTNode *node);
static int node_is_lvalue(const ASTNode *node);

static SemanticType numeric_promote(SemanticType x, SemanticType y)
{
    if (x.kind == TYPE_DOUBLE || y.kind == TYPE_DOUBLE) return type_make(TYPE_DOUBLE);
    if (x.kind == TYPE_FLOAT || y.kind == TYPE_FLOAT) return type_make(TYPE_FLOAT);
    SemanticType r = type_make(TYPE_INT);
    r.is_unsigned = x.is_unsigned || y.is_unsigned;
    r.bit_width = x.bit_width > y.bit_width ? x.bit_width : y.bit_width;
    return r;
}

static SemanticType error_type(void) { return type_make(TYPE_ERROR); }
static SemanticType bool_type(void) { return type_make(TYPE_BOOL); }

static int format_integer_type(SemanticType type)
{
    return type_is_integer(type) ||
           (type.kind == TYPE_INT && type.pointer_depth == 0 && type.array_depth == 0);
}

static int format_signed_type(SemanticType type)
{
    return format_integer_type(type) && !type.is_unsigned;
}

static int format_unsigned_type(SemanticType type)
{
    return format_integer_type(type) && type.is_unsigned;
}

static int format_string_type(SemanticType type)
{
    return (type.kind == TYPE_STRING && type.pointer_depth == 0 && type.array_depth == 0) ||
           (type.kind == TYPE_CHAR && type.pointer_depth == 1 && type.array_depth == 0);
}

static int format_pointer_type(SemanticType type)
{
    return type.pointer_depth > 0 && type.array_depth == 0;
}

static int format_float_type(SemanticType type)
{
    return type.pointer_depth == 0 && type.array_depth == 0 &&
           (type.kind == TYPE_FLOAT || type.kind == TYPE_DOUBLE);
}

static int format_count_pointer_type(SemanticType type, const char *length,
                                     size_t length_size)
{
    if (type.pointer_depth != 1 || type.array_depth != 0)
        return 0;
    if (length_size == 0)
        return type.kind == TYPE_INT && !type.is_unsigned &&
               (type.bit_width == 0 || type.bit_width == 32);
    if (length_size == 1 && length[0] == 'h')
        return type.kind == TYPE_INT && type.bit_width == 16;
    if (length_size == 2 && length[0] == 'h')
        return type.kind == TYPE_CHAR;
    if (length_size == 1 && (length[0] == 'l' || length[0] == 't' || length[0] == 'j'))
        return type.kind == TYPE_INT && !type.is_unsigned && type.bit_width >= 64;
    if (length_size == 2 && length[0] == 'l')
        return type.kind == TYPE_INT && !type.is_unsigned && type.bit_width >= 64;
    if (length_size == 1 && length[0] == 'z')
        return type.kind == TYPE_INT && !type.is_unsigned && type.bit_width >= 64;
    return 0;
}

static int format_integer_compatible(SemanticType type, char conversion,
                                     const char *length, size_t length_size)
{
    if (!format_integer_type(type))
        return 0;

    if (conversion == 'd' || conversion == 'i') {
        if (!format_signed_type(type))
            return 0;
    } else if (!format_unsigned_type(type)) {
        return 0;
    }

    if (length_size == 0 ||
        (length_size == 1 && (length[0] == 'h' || length[0] == 'l' ||
                              length[0] == 'z' || length[0] == 't' ||
                              length[0] == 'j')) ||
        (length_size == 2 && ((length[0] == 'h' && length[1] == 'h') ||
                              (length[0] == 'l' && length[1] == 'l')))) {
        if (length_size == 0 ||
            (length_size == 1 && length[0] == 'h') ||
            (length_size == 2 && length[0] == 'h'))
            return type.bit_width == 0 || type.bit_width <= 32;
        if (length_size == 1 && length[0] == 'l')
            return type.bit_width == 0 || type.bit_width >= 64;
        if (length_size == 2 && length[0] == 'l')
            return type.bit_width == 0 || type.bit_width >= 64;
        if (length_size == 1 && (length[0] == 'z' || length[0] == 't' || length[0] == 'j'))
            return type.bit_width == 0 || type.bit_width >= 64;
        return 1;
    }

    return 0;
}

static void validate_print_format(Analyzer *a, const ASTNode *node,
                                  const ASTNodeList *arguments)
{
    SourceSlice name = {0};
    if (node->as.call_expr.callee &&
        node->as.call_expr.callee->type == AST_IDENTIFIER)
        name = node->as.call_expr.callee->as.identifier.name;

    if (arguments->count == 0) {
        report(a, "print() requires a format string", name);
        return;
    }

    SemanticType format_type = analyze_expr(a, arguments->items[0]);
    if (format_type.kind != TYPE_STRING) {
        report(a, "print() first argument must be a string", name);
        for (size_t i = 1; i < arguments->count; ++i)
            (void)analyze_expr(a, arguments->items[i]);
        return;
    }

    const ASTNode *format_node = arguments->items[0];
    if (!format_node || format_node->type != AST_STRING)
        return;

    SourceSlice format = format_node->as.literal.value;
    size_t argument_index = 1;

    for (size_t i = 0; i < format.length; ++i) {
        if (format.start[i] != '%')
            continue;
        ++i;
        if (i >= format.length) {
            report(a, "print() format string ends with an incomplete conversion", name);
            break;
        }
        if (format.start[i] == '%')
            continue;

        while (i < format.length && strchr("-+ #0'", format.start[i]))
            ++i;

        if (i < format.length && format.start[i] == '*') {
            if (argument_index >= arguments->count) {
                report(a, "print() format requires a missing width argument", name);
            } else {
                SemanticType width = analyze_expr(a, arguments->items[argument_index++]);
                if (!format_signed_type(width))
                    report(a, "print() dynamic width must be a signed integer", name);
            }
            ++i;
        } else {
            while (i < format.length && isdigit((unsigned char)format.start[i]))
                ++i;
        }

        if (i < format.length && format.start[i] == '.') {
            ++i;
            if (i < format.length && format.start[i] == '*') {
                if (argument_index >= arguments->count) {
                    report(a, "print() format requires a missing precision argument", name);
                } else {
                    SemanticType precision = analyze_expr(a, arguments->items[argument_index++]);
                    if (!format_signed_type(precision))
                        report(a, "print() dynamic precision must be a signed integer", name);
                }
                ++i;
            } else {
                while (i < format.length && isdigit((unsigned char)format.start[i]))
                    ++i;
            }
        }

        size_t length_start = i;
        if (i < format.length && (format.start[i] == 'h' || format.start[i] == 'l')) {
            char first = format.start[i++];
            if (i < format.length && format.start[i] == first)
                ++i;
        } else if (i < format.length && strchr("jztL", format.start[i])) {
            ++i;
        }
        size_t length_size = i - length_start;

        if (i >= format.length) {
            report(a, "print() format string has an incomplete conversion", name);
            break;
        }

        char conversion = format.start[i];
        if (!strchr("diuoxXfFeEgGaAcspn", conversion)) {
            report(a, "print() format string contains an unknown conversion", name);
            continue;
        }
        if (length_size && format.start[length_start] == 'L' && conversion != 'f' &&
            conversion != 'F' && conversion != 'e' && conversion != 'E' &&
            conversion != 'g' && conversion != 'G' && conversion != 'a' && conversion != 'A') {
            report(a, "print() uses an invalid long double conversion", name);
            continue;
        }
        if (argument_index >= arguments->count) {
            report(a, "print() format requires more arguments", name);
            continue;
        }

        SemanticType value = analyze_expr(a, arguments->items[argument_index++]);
        int compatible = 0;

        if (conversion == 'n') {
            compatible = format_count_pointer_type(value,
                                                   format.start + length_start,
                                                   length_size);
        } else if (strchr("di", conversion)) {
            compatible = format_integer_compatible(value, conversion,
                                                   format.start + length_start,
                                                   length_size);
        } else if (strchr("uoxX", conversion)) {
            compatible = format_integer_compatible(value, conversion,
                                                   format.start + length_start,
                                                   length_size);
        } else if (strchr("fFeEgGaA", conversion)) {
            if (length_size == 1 && format.start[length_start] == 'L')
                compatible = value.kind == TYPE_DOUBLE && value.bit_width >= 80 &&
                             value.pointer_depth == 0 && value.array_depth == 0;
            else
                compatible = format_float_type(value) && value.bit_width <= 64 &&
                             (length_size == 0 ||
                              (length_size == 1 && format.start[length_start] == 'l'));
        } else if (conversion == 'c') {
            compatible = format_integer_type(value) &&
                         (length_size == 0 ||
                          (length_size == 1 && format.start[length_start] == 'l'));
        } else if (conversion == 's') {
            if (length_size == 0)
                compatible = format_string_type(value);
            else if (length_size == 1 && format.start[length_start] == 'l')
                compatible = value.kind == TYPE_INT && value.pointer_depth == 1;
        } else if (conversion == 'p') {
            compatible = format_pointer_type(value) && length_size == 0;
        }

        if (!compatible)
            report(a, "print() format specifier does not match its argument type", name);
    }

    for (size_t i = argument_index; i < arguments->count; ++i)
        (void)analyze_expr(a, arguments->items[i]);
}

static SemanticType analyze_call(Analyzer *a, const ASTNode *node)
{
    const ASTNode *callee = node->as.call_expr.callee;
    SourceSlice name = {0};
    if (callee && callee->type == AST_IDENTIFIER)
        name = callee->as.identifier.name;

    if (slice_is(name, "range")) {
        if (!a->range_context)
            report(a, "range() can only be used as a for-loop iterable", name);
        if (node->as.call_expr.arguments.count < 1 || node->as.call_expr.arguments.count > 3)
            report(a, "range() expects one to three integer arguments", name);
        for (size_t i = 0; i < node->as.call_expr.arguments.count; ++i) {
            SemanticType arg = analyze_expr(a, node->as.call_expr.arguments.items[i]);
            if (arg.kind != TYPE_ERROR && !type_is_integer(arg))
                report(a, "range() arguments must be integers", name);
        }
        return type_make(TYPE_UNKNOWN);                                 
    }

    if (slice_is(name, "print")) {
        validate_print_format(a, node, &node->as.call_expr.arguments);
        return type_make(TYPE_VOID);
    }
    if (slice_is(name, "input")) {
        if (node->as.call_expr.arguments.count > 1)
            report(a, "input() accepts zero arguments or one string prompt", name);
        for (size_t i = 0; i < node->as.call_expr.arguments.count; ++i) {
            SemanticType argument = analyze_expr(a, node->as.call_expr.arguments.items[i]);
            if (i == 0 && argument.kind != TYPE_ERROR && !format_string_type(argument))
                report(a, "input() prompt must be a string", name);
        }
        return type_make(TYPE_STRING);
    }

    if (!slice_valid(name)) {
        (void)analyze_expr(a, callee);
        for (size_t i = 0; i < node->as.call_expr.arguments.count; ++i)
            (void)analyze_expr(a, node->as.call_expr.arguments.items[i]);
        report(a, "calling an expression value is not supported", name);
        return error_type();
    }

    Symbol *symbol = lookup(a->scope, name);
    if (!symbol || symbol->kind != SYMBOL_FUNCTION) {
        report(a, "call to an undeclared function", name);
        for (size_t i = 0; i < node->as.call_expr.arguments.count; ++i)
            (void)analyze_expr(a, node->as.call_expr.arguments.items[i]);
        return error_type();
    }

    FunctionInfo *fn = symbol->function;
    if (fn && node->as.call_expr.arguments.count != fn->parameter_count)
        report(a, "function argument count does not match its declaration", name);
    for (size_t i = 0; i < node->as.call_expr.arguments.count; ++i) {
        SemanticType actual = analyze_expr(a, node->as.call_expr.arguments.items[i]);
        if (fn && i < fn->parameter_count && !assignable(fn->parameter_types[i], actual))
            report(a, "function argument has an incompatible type", name);
    }
    return fn ? fn->return_type : symbol->type;
}

static int uses_strings, has_goto;
static unsigned int next_id;

static int plain_string(SemanticType t)
{
    return t.kind == TYPE_STRING && !t.pointer_depth && !t.array_depth;
}

static void mark(const ASTNode *node, int str)
{
    ((ASTNode *)node)->str = (unsigned char)str;
}

static SemanticType analyze_expr_type(Analyzer *a, const ASTNode *node);

static SemanticType analyze_expr(Analyzer *a, const ASTNode *node)
{
    SemanticType type = analyze_expr_type(a, node);
    if (node)
        mark(node, plain_string(type));
    return type;
}

static int integer_constant_value(const ASTNode *node, long long *value);

static SemanticType analyze_expr_type(Analyzer *a, const ASTNode *node)
{
    if (!node)
        return error_type();
    switch (node->type) {
    case AST_NUMBER: {
        SourceSlice s = node->as.literal.value;
        if (!s.start || !s.length) return error_type();
        for (size_t i = 0; i < s.length; ++i)
            if (s.start[i] == '.' || s.start[i] == 'e' || s.start[i] == 'E')
                return type_make(TYPE_DOUBLE);
        SemanticType integer = type_make(TYPE_INT);
        integer.bit_width = 32;
        return integer;
    }
    case AST_STRING: return type_make(TYPE_STRING);
    case AST_CHARACTER: { SemanticType t = type_make(TYPE_CHAR); t.bit_width = 8; return t; }
    case AST_IDENTIFIER: {
        SourceSlice name = node->as.identifier.name;
        if (slice_is(name, "true") || slice_is(name, "false")) return bool_type();
        if (slice_is(name, "NULL")) return type_make(TYPE_NULL);
        Symbol *s = lookup(a->scope, name);
        if (!s) { report(a, "use of an undeclared identifier", name); return error_type(); }
        if (s->kind == SYMBOL_FUNCTION) { report(a, "function name used without a call", name); return error_type(); }
        if (s->kind == SYMBOL_TYPE) { report(a, "type name used as a value", name); return error_type(); }
        ((ASTNode *)node)->global = (unsigned char)s->is_global;
        ((ASTNode *)node)->id = s->id;
        return s->type;
    }
    case AST_UNARY_EXPR: {
        SemanticType operand = analyze_expr(a, node->as.unary_expr.operand);
        TokenType op = node->as.unary_expr.op;
        if (operand.kind == TYPE_ERROR) return operand;
        if (op == TOKEN_LOGICAL_NOT) {
            if (!type_is_scalar(operand)) report(a, "logical not requires a scalar operand", (SourceSlice){0});
            return bool_type();
        }
        if (op == TOKEN_BITWISE_NOT) {
            if (!type_is_integer(operand)) report(a, "bitwise not requires an integer operand", (SourceSlice){0});
            return operand;
        }
        if (op == TOKEN_INCREMENT || op == TOKEN_DECREMENT) {
            const ASTNode *target = node->as.unary_expr.operand;
            if (!node_is_lvalue(target))
                report(a, "increment/decrement requires a modifiable lvalue", (SourceSlice){0});
            if (!type_is_numeric(operand) && !operand.pointer_depth)
                report(a, "increment/decrement requires a numeric or pointer operand", (SourceSlice){0});
            if (operand.is_const)
                report(a, "cannot modify a const-qualified object", (SourceSlice){0});
            return operand;
        }
        if (op == TOKEN_BITWISE_AND) {
            if (node->as.unary_expr.operand->type != AST_IDENTIFIER &&
                node->as.unary_expr.operand->type != AST_INDEX_EXPR &&
                node->as.unary_expr.operand->type != AST_MEMBER_EXPR)
                report(a, "address-of requires an assignable operand", (SourceSlice){0});
            ++operand.pointer_depth;
            return operand;
        }
        if (op == TOKEN_MULTIPLY) {
            if (!operand.pointer_depth) { report(a, "dereference requires a pointer", (SourceSlice){0}); return error_type(); }
            --operand.pointer_depth;
            return operand;
        }
        if (op == TOKEN_PLUS || op == TOKEN_MINUS) {
            if (!type_is_numeric(operand)) report(a, "unary arithmetic requires a numeric operand", (SourceSlice){0});
            return operand;
        }
        return operand;
    }
    case AST_BINARY_EXPR: {
        SemanticType l = analyze_expr(a, node->as.binary_expr.left);
        SemanticType r = analyze_expr(a, node->as.binary_expr.right);
        TokenType op = node->as.binary_expr.op;
        if (l.kind == TYPE_ERROR || r.kind == TYPE_ERROR) return error_type();
        if (op == TOKEN_LOGICAL_AND || op == TOKEN_LOGICAL_OR) {
            if (!type_is_scalar(l) || !type_is_scalar(r)) report(a, "logical operators require scalar operands", (SourceSlice){0});
            return bool_type();
        }
        if (op == TOKEN_EQUAL || op == TOKEN_NOT_EQUAL) {
            if (plain_string(l) && plain_string(r)) uses_strings = 1;
            if (!assignable(l, r) && !assignable(r, l)) report(a, "equality operands have incompatible types", (SourceSlice){0});
            return bool_type();
        }
        if (op == TOKEN_LESS || op == TOKEN_GREATER || op == TOKEN_LESS_EQUAL || op == TOKEN_GREATER_EQUAL) {
            if (plain_string(l) && plain_string(r)) {
                uses_strings = 1;
                return bool_type();
            }
            if (!(type_is_numeric(l) && type_is_numeric(r)) &&
                !(l.pointer_depth && r.pointer_depth && type_same(l, r)))
                report(a, "relational operators require compatible numeric or pointer operands", (SourceSlice){0});
            return bool_type();
        }
        if (op == TOKEN_BITWISE_AND || op == TOKEN_BITWISE_OR || op == TOKEN_BITWISE_XOR ||
            op == TOKEN_SHIFT_LEFT || op == TOKEN_SHIFT_RIGHT || op == TOKEN_MODULO) {
            if (!type_is_integer(l) || !type_is_integer(r)) report(a, "operator requires integer operands", (SourceSlice){0});
            return numeric_promote(l, r);
        }
        if (op == TOKEN_PLUS && plain_string(l) && plain_string(r)) {
            uses_strings = 1;
            return type_make(TYPE_STRING);
        }
        long long divisor = 1;
        if ((op == TOKEN_DIVIDE || op == TOKEN_MODULO) && type_is_integer(l) && type_is_integer(r) &&
            integer_constant_value(node->as.binary_expr.right, &divisor) && !divisor)
            report(a, "division by zero", (SourceSlice){0});
        if (!type_is_numeric(l) || !type_is_numeric(r)) {
            report(a, "arithmetic operator requires numeric operands", (SourceSlice){0});
            return error_type();
        }
        return numeric_promote(l, r);
    }
    case AST_CALL_EXPR: return analyze_call(a, node);
    case AST_INDEX_EXPR: {
        SemanticType object = analyze_expr(a, node->as.index_expr.object);
        SemanticType index = analyze_expr(a, node->as.index_expr.index);
        if (object.kind == TYPE_ERROR || index.kind == TYPE_ERROR)
            return error_type();
        if (!type_is_integer(index)) report(a, "array index must be an integer", (SourceSlice){0});
        if (object.array_depth) --object.array_depth;
        else if (object.pointer_depth) --object.pointer_depth;
        else if (object.kind == TYPE_STRING) return type_make(TYPE_CHAR);
        else { report(a, "indexing requires an array, pointer or string", (SourceSlice){0}); return error_type(); }
        return object;
    }
    case AST_MEMBER_EXPR: {
        SemanticType object = analyze_expr(a, node->as.member_expr.object);
        if (object.kind == TYPE_ERROR)
            return error_type();
        if (node->as.member_expr.op == TOKEN_ARROW) {
            if (!object.pointer_depth) { report(a, "arrow member access requires a pointer", node->as.member_expr.member); return error_type(); }
            --object.pointer_depth;
        }
        if (object.kind != TYPE_STRUCT) {
            if (object.kind == TYPE_STRING && slice_is(node->as.member_expr.member, "length")) {
                uses_strings = 1;
                SemanticType length = type_make(TYPE_INT);
                length.bit_width = 32;
                return length;
            }
            report(a, "member access requires a structure", node->as.member_expr.member);
            return error_type();
        }
        StructInfo *info = find_struct(a, object.name);
        Symbol *field = info ? lookup_local((Scope *)&(Scope){ .symbols = info->fields }, node->as.member_expr.member) : NULL;
        if (!field) { report(a, "structure has no such field", node->as.member_expr.member); return error_type(); }
        return field->type;
    }
    case AST_LIST: {
        report(a, "list literals are not supported by this compiler version", (SourceSlice){0});
        const ASTNodeList *items = &node->as.list.elements;
        SemanticType element = type_make(TYPE_UNKNOWN);
        for (size_t i = 0; i < items->count; ++i) {
            SemanticType current = analyze_expr(a, items->items[i]);
            if (current.kind == TYPE_ERROR) continue;
            if (element.kind == TYPE_UNKNOWN) element = current;
            else if (!assignable(element, current) && !assignable(current, element))
                report(a, "list elements must have compatible types", (SourceSlice){0});
        }
        ++element.array_depth;
        return error_type();
    }
    case AST_ARRAY_INITIALIZER: {
        const ASTNodeList *items = &node->as.list.elements;
        SemanticType element = type_make(TYPE_UNKNOWN);
        for (size_t i = 0; i < items->count; ++i) {
            SemanticType current = analyze_expr(a, items->items[i]);
            if (element.kind == TYPE_UNKNOWN) element = current;
            else if (!assignable(element, current)) report(a, "array initializer elements have incompatible types", (SourceSlice){0});
        }
        ++element.array_depth;
        return element;
    }
    default:
        report(a, "AST node is not a valid expression", (SourceSlice){0});
        return error_type();
    }
}

static int mentions(const ASTNode *node, SourceSlice name)
{
    if (!node)
        return 0;
    switch (node->type) {
    case AST_IDENTIFIER: return slice_equal(node->as.identifier.name, name);
    case AST_UNARY_EXPR: return mentions(node->as.unary_expr.operand, name);
    case AST_BINARY_EXPR:
        return mentions(node->as.binary_expr.left, name) || mentions(node->as.binary_expr.right, name);
    case AST_INDEX_EXPR:
        return mentions(node->as.index_expr.object, name) || mentions(node->as.index_expr.index, name);
    case AST_MEMBER_EXPR: return mentions(node->as.member_expr.object, name);
    case AST_CALL_EXPR:
        for (size_t i = 0; i < node->as.call_expr.arguments.count; ++i)
            if (mentions(node->as.call_expr.arguments.items[i], name))
                return 1;
        return 0;
    case AST_ARRAY_INITIALIZER:
        for (size_t i = 0; i < node->as.list.elements.count; ++i)
            if (mentions(node->as.list.elements.items[i], name))
                return 1;
        return 0;
    default: return 0;
    }
}

static int node_is_lvalue(const ASTNode *node)
{
    return node && (node->type == AST_IDENTIFIER || node->type == AST_INDEX_EXPR ||
                    node->type == AST_MEMBER_EXPR ||
                    (node->type == AST_UNARY_EXPR && node->as.unary_expr.op == TOKEN_MULTIPLY));
}

static void analyze_block(Analyzer *a, const ASTNode *node, int create_scope)
{
    Scope *previous = a->scope;
    if (create_scope) {
        Scope *child = scope_new(previous);
        if (!child) { report(a, "out of memory creating block scope", (SourceSlice){0}); return; }
        a->scope = child;
    }
    for (size_t i = 0; i < node->as.block.statements.count; ++i)
        analyze_statement(a, node->as.block.statements.items[i]);
    if (create_scope) {
        Scope *child = a->scope;
        a->scope = previous;
        scope_free(child);
    }
}

static int slice_array_contains(const SourceSlice *items, size_t count, SourceSlice value)
{
    for (size_t i = 0; i < count; ++i)
        if (slice_equal(items[i], value))
            return 1;
    return 0;
}

static int append_slice(SourceSlice **items, size_t *count, size_t *capacity,
                        SourceSlice value)
{
    if (*count == *capacity) {
        size_t next = *capacity ? *capacity * 2 : 8;
        if (next < *capacity || next > (size_t)-1 / sizeof(**items))
            return 0;
        SourceSlice *grown = realloc(*items, next * sizeof(**items));
        if (!grown)
            return 0;
        *items = grown;
        *capacity = next;
    }
    (*items)[(*count)++] = value;
    return 1;
}

static void labels_reset(FunctionLabels *labels)
{
    free(labels->labels);
    free(labels->jumps);
    memset(labels, 0, sizeof(*labels));
}

                                                                               
static void collect_labels(Analyzer *a, const ASTNode *node)
{
    if (!node)
        return;

    switch (node->type) {
    case AST_BLOCK:
        for (size_t i = 0; i < node->as.block.statements.count; ++i)
            collect_labels(a, node->as.block.statements.items[i]);
        break;
    case AST_LABEL: {
        SourceSlice name = node->as.label.name;
        note_name(a, name, 0);
        if (slice_array_contains(a->labels.labels, a->labels.label_count, name))
            report(a, "duplicate label in function", name);
        else if (!append_slice(&a->labels.labels, &a->labels.label_count,
                               &a->labels.label_capacity, name))
            report(a, "out of memory collecting labels", name);
        collect_labels(a, node->as.label.statement);
        break;
    }
    case AST_GOTO:
        if (!append_slice(&a->labels.jumps, &a->labels.jump_count,
                          &a->labels.jump_capacity, node->as.jump.name))
            report(a, "out of memory collecting goto statements", node->as.jump.name);
        break;
    case AST_IF:
        collect_labels(a, node->as.if_statement.body);
        collect_labels(a, node->as.if_statement.else_branch);
        break;
    case AST_WHILE:
        collect_labels(a, node->as.while_statement.body);
        break;
    case AST_FOR:
        collect_labels(a, node->as.for_statement.body);
        break;
    case AST_DO_WHILE:
        collect_labels(a, node->as.do_while_statement.body);
        break;
    case AST_SWITCH:
        for (size_t i = 0; i < node->as.switch_statement.cases.count; ++i)
            collect_labels(a, node->as.switch_statement.cases.items[i]);
        break;
    case AST_CASE:
        collect_labels(a, node->as.case_statement.body);
        break;
    case AST_TRY:
        collect_labels(a, node->as.try_statement.body);
        collect_labels(a, node->as.try_statement.handler);
        break;
    default:
        break;
    }
}

static void resolve_function_gotos(Analyzer *a)
{
    for (size_t i = 0; i < a->labels.jump_count; ++i) {
        SourceSlice target = a->labels.jumps[i];
        if (!slice_array_contains(a->labels.labels, a->labels.label_count, target))
            report(a, "goto target label does not exist in this function", target);
    }
}

                                                                                     
static int statement_always_returns(const ASTNode *node)
{
    if (!node)
        return 0;
    switch (node->type) {
    case AST_RETURN:
        return 1;
    case AST_BLOCK:
        for (size_t i = 0; i < node->as.block.statements.count; ++i)
            if (statement_always_returns(node->as.block.statements.items[i]))
                return 1;
        return 0;
    case AST_IF:
        return node->as.if_statement.else_branch != NULL &&
               statement_always_returns(node->as.if_statement.body) &&
               statement_always_returns(node->as.if_statement.else_branch);
    case AST_SWITCH: {
        int has_default = 0;
        if (!node->as.switch_statement.cases.count)
            return 0;
        for (size_t i = 0; i < node->as.switch_statement.cases.count; ++i) {
            const ASTNode *item = node->as.switch_statement.cases.items[i];
            if (!item || item->type != AST_CASE)
                return 0;
            if (!item->as.case_statement.value)
                has_default = 1;
            if (!statement_always_returns(item->as.case_statement.body))
                return 0;
        }
        return has_default;
    }
    case AST_TRY:
        return statement_always_returns(node->as.try_statement.body) &&
               statement_always_returns(node->as.try_statement.handler);
    case AST_LABEL:
        return statement_always_returns(node->as.label.statement);
    default:
        return 0;
    }
}

static void analyze_function(Analyzer *a, const ASTNode *node)
{
    SourceSlice name = node->as.function.name;
    Symbol *symbol = lookup_local(a->scope, name);
    if (!symbol || symbol->kind != SYMBOL_FUNCTION) {
        report(a, "function was not registered before analysis", name);
        return;
    }
    FunctionInfo *fn = symbol->function;
    Scope *function_scope = scope_new(a->scope);
    if (!function_scope) { report(a, "out of memory creating function scope", name); return; }
    Scope *previous_scope = a->scope;
    SemanticType previous_return = a->current_return;
    int previous_in_function = a->in_function;
    FunctionLabels previous_labels = a->labels;
    memset(&a->labels, 0, sizeof(a->labels));
    a->scope = function_scope;
    a->current_return = fn->return_type;
    a->in_function = 1;
    has_goto = 0;

    for (size_t i = 0; i < node->as.function.parameters.count; ++i) {
        const ASTNode *param = node->as.function.parameters.items[i];
        if (!param || param->type != AST_PARAMETER) continue;
        SemanticType pt = fn->parameter_types[i];
        if (plain_string(pt)) { mark(param, 1); uses_strings = 1; }
        (void)declare_symbol(a, a->scope, param->as.parameter.name, pt, SYMBOL_VARIABLE);
    }
    if (node->as.function.body && node->as.function.body->type == AST_BLOCK) {
        collect_labels(a, node->as.function.body);
        analyze_block(a, node->as.function.body, 0);
        resolve_function_gotos(a);
        ((ASTNode *)node)->has_goto = (unsigned char)has_goto;
        if (fn->return_type.kind != TYPE_VOID &&
            !statement_always_returns(node->as.function.body))
            report(a, "non-void function may finish without returning a value", name);
    } else {
        report(a, "function has no valid body", name);
    }

    labels_reset(&a->labels);
    a->labels = previous_labels;
    a->scope = previous_scope;
    a->current_return = previous_return;
    a->in_function = previous_in_function;
    scope_free(function_scope);
}

static const ASTNode *last_statement(const ASTNode *node)
{
    if (!node)
        return NULL;
    if (node->type == AST_BLOCK) {
        const ASTNodeList *items = &node->as.block.statements;
        return items->count ? items->items[items->count - 1] : NULL;
    }
    return node;
}

static int integer_constant_value(const ASTNode *node, long long *value)
{
    if (!node || !value)
        return 0;
    if (node->type == AST_NUMBER) {
        SourceSlice text = node->as.literal.value;
        if (!text.start || !text.length || text.length >= 96)
            return 0;
        char buffer[96];
        memcpy(buffer, text.start, text.length);
        buffer[text.length] = '\0';
        char *end = NULL;
        long long parsed = strtoll(buffer, &end, 0);
        if (!end || end == buffer || *end != '\0')
            return 0;
        *value = parsed;
        return 1;
    }
    if (node->type == AST_UNARY_EXPR &&
        (node->as.unary_expr.op == TOKEN_MINUS || node->as.unary_expr.op == TOKEN_PLUS)) {
        long long inner;
        if (!integer_constant_value(node->as.unary_expr.operand, &inner))
            return 0;
        if (node->as.unary_expr.op == TOKEN_MINUS) {
            if (inner == LLONG_MIN)
                return 0;
            inner = -inner;
        }
        *value = inner;
        return 1;
    }
    return 0;
}

static void analyze_statement(Analyzer *a, const ASTNode *node)
{
    if (!node) return;
    switch (node->type) {
    case AST_BLOCK:
        analyze_block(a, node, 1);
        break;
    case AST_FUNCTION:
        analyze_function(a, node);
        break;
    case AST_VARIABLE_DECLARATION: {
        SourceSlice name = node->as.variable_declaration.name;
        SemanticType declared = resolve_type(a, node->as.variable_declaration.declared_type);
        SemanticType value = node->as.variable_declaration.value ? analyze_expr(a, node->as.variable_declaration.value) : type_make(TYPE_UNKNOWN);
        if (declared.kind == TYPE_UNKNOWN) report(a, "unknown or unsupported declared type", node->as.variable_declaration.declared_type);
        if (declared.kind == TYPE_VOID && !declared.pointer_depth) report(a, "variables cannot have void type", name);
        if (node->as.variable_declaration.array_size) {
            SemanticType size = analyze_expr(a, node->as.variable_declaration.array_size);
            long long dimension = 0;
            if (!type_is_integer(size) ||
                !integer_constant_value(node->as.variable_declaration.array_size, &dimension) ||
                dimension <= 0)
                report(a, "array size must be a positive integer constant", name);
            ++declared.array_depth;
        }
        int empty_array_initializer = node->as.variable_declaration.value &&
                                      node->as.variable_declaration.value->type == AST_ARRAY_INITIALIZER &&
                                      node->as.variable_declaration.value->as.list.elements.count == 0;
        if (node->as.variable_declaration.value && !empty_array_initializer &&
            !assignable(declared, value))
            report(a, "initializer is incompatible with declared variable type", name);
        if (declared.kind == TYPE_STRING && !declared.pointer_depth) {
            uses_strings = 1;
            mark(node, !node->as.variable_declaration.array_size && !declared.array_depth);
            ((ASTNode *)node)->global = !a->scope->parent;
            const ASTNode *init = node->as.variable_declaration.value;
            if (!a->scope->parent && init && init->type == AST_ARRAY_INITIALIZER)
                for (size_t i = 0; i < init->as.list.elements.count; ++i)
                    if (init->as.list.elements.items[i]->type != AST_STRING)
                        report(a, "a global string array can only be initialized with literals", name);
        }
        if (a->scope->parent && mentions(node->as.variable_declaration.value, name))
            report(a, "a variable cannot be used in its own initializer", name);
        Symbol *added = declare_symbol(a, a->scope, name, declared, SYMBOL_VARIABLE);
        if (added && node->str && a->scope->parent) {
            added->id = ++next_id;
            ((ASTNode *)node)->id = added->id;
        }
        break;
    }
    case AST_ASSIGNMENT: {
        const ASTNode *target = node->as.assignment.target;
        TokenType op = node->as.assignment.op;
        SemanticType rhs = analyze_expr(a, node->as.assignment.value);

                                                                    
        if (target && target->type == AST_IDENTIFIER && op == TOKEN_ASSIGN &&
            !lookup(a->scope, target->as.identifier.name)) {
            if (!a->in_function) {
                report(a, "implicit variable inference is only allowed inside functions",
                       target->as.identifier.name);
            } else if (rhs.kind == TYPE_ERROR || rhs.kind == TYPE_VOID ||
                       rhs.kind == TYPE_NULL || rhs.kind == TYPE_UNKNOWN) {
                report(a, "cannot infer a variable type from this value",
                       target->as.identifier.name);
            } else {
                SourceSlice name = target->as.identifier.name;
                ASTNode *value = node->as.assignment.value;
                if (rhs.array_depth) {
                    report(a, "cannot infer a variable type from an array", name);
                    break;
                }
                const char *ctype = "__auto_type";
                if (plain_string(rhs)) ctype = "string";
                else if (!rhs.pointer_depth && rhs.kind == TYPE_CHAR) ctype = "char";
                else if (!rhs.pointer_depth && rhs.kind == TYPE_BOOL) ctype = "bool";
                Symbol *added = declare_symbol(a, a->scope, name, rhs, SYMBOL_VARIABLE);
                ASTNode *decl = (ASTNode *)node;
                ast_free((ASTNode *)target);
                decl->type = AST_VARIABLE_DECLARATION;
                decl->as.variable_declaration.name = name;
                decl->as.variable_declaration.declared_type = (SourceSlice){ctype, strlen(ctype)};
                decl->as.variable_declaration.array_size = NULL;
                decl->as.variable_declaration.value = value;
                decl->str = (unsigned char)plain_string(rhs);
                decl->global = 0;
                decl->id = 0;
                if (decl->str && added) {
                    uses_strings = 1;
                    added->id = ++next_id;
                    decl->id = added->id;
                }
            }
            break;
        }

        if (!node_is_lvalue(target))
            report(a, "assignment target is not assignable", (SourceSlice){0});
        SemanticType lhs = analyze_expr(a, target);
        if (target && target->type == AST_MEMBER_EXPR && target->as.member_expr.object->str)
            report(a, "string.length is read-only", target->as.member_expr.member);
        if (op == TOKEN_PLUS_ASSIGN && plain_string(lhs) && plain_string(rhs)) {
            uses_strings = 1;
            break;
        }
        if (lhs.kind != TYPE_ERROR && lhs.is_const)
            report(a, "cannot assign to a const-qualified object", (SourceSlice){0});
        if (op == TOKEN_ASSIGN && lhs.array_depth)
            report(a, "arrays cannot be assigned as whole objects", (SourceSlice){0});
        if (op != TOKEN_ASSIGN && lhs.kind != TYPE_ERROR && rhs.kind != TYPE_ERROR) {
            if (!type_is_numeric(lhs) || !type_is_numeric(rhs))
                report(a, "compound assignment requires numeric operands", (SourceSlice){0});
            else if (!assignable(lhs, numeric_promote(lhs, rhs)))
                report(a, "compound assignment would narrow the target type", (SourceSlice){0});
        } else if (!assignable(lhs, rhs)) {
            report(a, "assigned value has an incompatible type", (SourceSlice){0});
        }
        break;
    }
    case AST_RETURN: {
        if (!a->in_function) { report(a, "return statement outside a function", (SourceSlice){0}); break; }
        ASTNode *value_node = node->as.return_statement.value;
        if (!value_node) {
            if (a->current_return.kind != TYPE_VOID) report(a, "non-void function must return a value", (SourceSlice){0});
        } else {
            SemanticType value = analyze_expr(a, value_node);
            if (a->current_return.kind == TYPE_VOID) report(a, "void function cannot return a value", (SourceSlice){0});
            else if (!assignable(a->current_return, value)) report(a, "return value has an incompatible type", (SourceSlice){0});
        }
        break;
    }
    case AST_IF: {
        SemanticType condition = analyze_expr(a, node->as.if_statement.condition);
        if (!type_is_scalar(condition)) report(a, "if condition must be scalar", (SourceSlice){0});
        analyze_statement(a, node->as.if_statement.body);
        analyze_statement(a, node->as.if_statement.else_branch);
        break;
    }
    case AST_WHILE: {
        SemanticType condition = analyze_expr(a, node->as.while_statement.condition);
        if (!type_is_scalar(condition)) report(a, "while condition must be scalar", (SourceSlice){0});
        ++a->loop_depth; analyze_statement(a, node->as.while_statement.body); --a->loop_depth;
        break;
    }
    case AST_DO_WHILE: {
        ++a->loop_depth; analyze_statement(a, node->as.do_while_statement.body); --a->loop_depth;
        SemanticType condition = analyze_expr(a, node->as.do_while_statement.condition);
        if (!type_is_scalar(condition)) report(a, "do-while condition must be scalar", (SourceSlice){0});
        break;
    }
    case AST_FOR: {
        Scope *child = scope_new(a->scope);
        if (!child) { report(a, "out of memory creating for-loop scope", (SourceSlice){0}); break; }
        Scope *previous = a->scope; a->scope = child;
        const ASTNode *iterable_node = node->as.for_statement.iterable;
        int is_range = iterable_node && iterable_node->type == AST_CALL_EXPR &&
                       iterable_node->as.call_expr.callee &&
                       iterable_node->as.call_expr.callee->type == AST_IDENTIFIER &&
                       slice_is(iterable_node->as.call_expr.callee->as.identifier.name, "range");
        if (!is_range)
            report(a, "only range(...) for-loops are supported by this compiler version", node->as.for_statement.variable);
        int previous_range_context = a->range_context;
        a->range_context = is_range;
        SemanticType iterable = analyze_expr(a, iterable_node);
        a->range_context = previous_range_context;
        SemanticType item = iterable;
        if (item.array_depth) --item.array_depth;
        else if (item.kind == TYPE_STRING) item = type_make(TYPE_CHAR);
        else if (item.kind == TYPE_UNKNOWN) item = type_make(TYPE_INT);
        else if (item.pointer_depth) --item.pointer_depth;
        else if (!is_range) report(a, "for-loop iterable must be an array, string or range", node->as.for_statement.variable);
        (void)declare_symbol(a, a->scope, node->as.for_statement.variable, item, SYMBOL_VARIABLE);
        ++a->loop_depth; analyze_statement(a, node->as.for_statement.body); --a->loop_depth;
        a->scope = previous; scope_free(child);
        break;
    }
    case AST_BREAK:
        if (!a->loop_depth && !a->switch_depth) report(a, "break used outside a loop or switch", (SourceSlice){0});
        break;
    case AST_CONTINUE:
        if (!a->loop_depth) report(a, "continue used outside a loop", (SourceSlice){0});
        break;
    case AST_GOTO:
        has_goto = 1;
                                                                                   
        break;
    case AST_LABEL:
        if (node->as.label.statement) analyze_statement(a, node->as.label.statement);
        break;
    case AST_STRUCT_DECLARATION: {
        SourceSlice name = node->as.struct_declaration.name;
        StructInfo *info = find_struct(a, name);
        if (info && info->defined) {
            report(a, "duplicate structure declaration", name);
            break;
        }
        if (!info) {
            info = calloc(1, sizeof(*info));
            if (!info) { report(a, "out of memory registering structure", name); break; }
            info->name = name;
            info->next = a->structs;
            a->structs = info;
        }
        info->defined = 1;
        for (size_t i = 0; i < node->as.struct_declaration.fields.count; ++i) {
            const ASTNode *field = node->as.struct_declaration.fields.items[i];
            if (!field || field->type != AST_STRUCT_FIELD) continue;
            SemanticType ft = resolve_type(a, field->as.struct_field.declared_type);
            if (ft.kind == TYPE_UNKNOWN) report(a, "unknown structure field type", field->as.struct_field.name);
            if (field->as.struct_field.array_size) {
                SemanticType size_type = analyze_expr(a, field->as.struct_field.array_size);
                long long dimension = 0;
                if (!type_is_integer(size_type) ||
                    !integer_constant_value(field->as.struct_field.array_size, &dimension) ||
                    dimension <= 0)
                    report(a, "structure field array size must be a positive integer constant", field->as.struct_field.name);
                ++ft.array_depth;
            }
            int duplicate_field = 0;
            for (Symbol *old = info->fields; old; old = old->next) {
                if (slice_equal(old->name, field->as.struct_field.name)) {
                    report(a, "duplicate structure field", field->as.struct_field.name);
                    duplicate_field = 1;
                    break;
                }
            }
            if (duplicate_field)
                continue;
            Symbol *f = calloc(1, sizeof(*f));
            if (!f) { report(a, "out of memory registering structure field", field->as.struct_field.name); continue; }
            f->name = field->as.struct_field.name; f->type = ft;
            note_name(a, f->name, 0);
            if (ft.kind == TYPE_STRUCT && !ft.pointer_depth) {
                StructInfo *inner = find_struct(a, ft.name);
                if (!inner || !inner->fields || slice_equal(ft.name, node->as.struct_declaration.name))
                    report(a, "a struct field needs a previously defined struct or a pointer", f->name);
            }
            f->next = info->fields; info->fields = f;
        }
        break;
    }
    case AST_TYPEDEF: {
        SemanticType original = resolve_type(a, node->as.typedef_declaration.original_type);
        if (original.kind == TYPE_UNKNOWN) report(a, "typedef refers to an unknown type", node->as.typedef_declaration.alias);
        (void)declare_symbol(a, a->scope, node->as.typedef_declaration.alias, original, SYMBOL_TYPE);
        break;
    }
    case AST_SWITCH: {
        SemanticType value = analyze_expr(a, node->as.switch_statement.expression);
        if (!type_is_integer(value))
            report(a, "switch expression must be an integer or character", (SourceSlice){0});
        ++a->switch_depth;
        int saw_default = 0;
        long long *case_values = NULL;
        size_t case_count = 0;
        size_t case_capacity = 0;
        for (size_t i = 0; i < node->as.switch_statement.cases.count; ++i) {
            const ASTNode *c = node->as.switch_statement.cases.items[i];
            if (!c || c->type != AST_CASE) {
                report(a, "switch contains an invalid case node", (SourceSlice){0});
                continue;
            }
            if (!c->as.case_statement.value) {
                if (saw_default)
                    report(a, "switch contains more than one default case", (SourceSlice){0});
                saw_default = 1;
            } else {
                SemanticType cv = analyze_expr(a, c->as.case_statement.value);
                long long constant = 0;
                if (!type_is_integer(cv) || !type_is_integer(value) ||
                    !integer_constant_value(c->as.case_statement.value, &constant)) {
                    report(a, "case value must be an integer constant compatible with the switch", (SourceSlice){0});
                } else {
                    int duplicate = 0;
                    for (size_t j = 0; j < case_count; ++j)
                        if (case_values[j] == constant) duplicate = 1;
                    if (duplicate)
                        report(a, "duplicate switch case value", (SourceSlice){0});
                    else if (case_count == case_capacity) {
                        if (case_capacity > (size_t)-1 / 2 / sizeof(*case_values)) {
                            report(a, "too many switch cases", (SourceSlice){0});
                            continue;
                        }
                        size_t next = case_capacity ? case_capacity * 2 : 8;
                        long long *grown = realloc(case_values, next * sizeof(*case_values));
                        if (!grown)
                            report(a, "out of memory validating switch cases", (SourceSlice){0});
                        else {
                            case_values = grown;
                            case_capacity = next;
                            case_values[case_count++] = constant;
                        }
                    } else {
                        case_values[case_count++] = constant;
                    }
                }
            }
            const ASTNode *last = last_statement(c->as.case_statement.body);
            int previous_fallthrough_allowed = a->fallthrough_allowed;
            a->fallthrough_allowed = last && last->type == AST_FALLTHROUGH &&
                                     i + 1 < node->as.switch_statement.cases.count;
            analyze_statement(a, c->as.case_statement.body);
            a->fallthrough_allowed = previous_fallthrough_allowed;
        }
        free(case_values);
        --a->switch_depth;
        break;
    }
    case AST_FALLTHROUGH:
        if (!a->switch_depth)
            report(a, "fallthrough used outside a switch", (SourceSlice){0});
        else if (!a->fallthrough_allowed)
            report(a, "fallthrough must be the final statement of a non-final case", (SourceSlice){0});
        break;
    case AST_TRY: {
        report(a, "try/catch is not supported until H has an exception-raising mechanism", (SourceSlice){0});
        analyze_statement(a, node->as.try_statement.body);
        Scope *child = scope_new(a->scope);
        if (!child) { report(a, "out of memory creating catch scope", (SourceSlice){0}); break; }
        Scope *previous = a->scope; a->scope = child;
        if (slice_valid(node->as.try_statement.error_name))
            (void)declare_symbol(a, a->scope, node->as.try_statement.error_name, type_make(TYPE_STRING), SYMBOL_VARIABLE);
        analyze_statement(a, node->as.try_statement.handler);
        a->scope = previous; scope_free(child);
        break;
    }
    case AST_EXPRESSION_STATEMENT:
        (void)analyze_expr(a, node->as.expression_statement.expression);
        break;
    case AST_PREPROCESSOR:
        break;
    default:
        report(a, "unexpected AST node in statement position", (SourceSlice){0});
        break;
    }
}

static void register_top_level(Analyzer *a, const ASTNode *program)
{
    if (!program || program->type != AST_PROGRAM) return;
    for (size_t i = 0; i < program->as.program.statements.count; ++i) {
        const ASTNode *node = program->as.program.statements.items[i];
        if (!node) continue;
        if (node->type == AST_FUNCTION) {
            SemanticType ret = resolve_type(a, node->as.function.return_type);
            if (ret.kind == TYPE_UNKNOWN) report(a, "unknown function return type", node->as.function.name);
            FunctionInfo *fn = calloc(1, sizeof(*fn));
            if (!fn) { report(a, "out of memory registering function", node->as.function.name); continue; }
            fn->return_type = ret;
            if (plain_string(ret)) { mark(node, 1); uses_strings = 1; }
            fn->parameter_count = node->as.function.parameters.count;
            if (fn->parameter_count) {
                fn->parameter_types = calloc(fn->parameter_count, sizeof(*fn->parameter_types));
                if (!fn->parameter_types) { function_info_free(fn); report(a, "out of memory registering function parameters", node->as.function.name); continue; }
            }
            for (size_t p = 0; p < fn->parameter_count; ++p) {
                const ASTNode *param = node->as.function.parameters.items[p];
                if (param && param->type == AST_PARAMETER) {
                    fn->parameter_types[p] = resolve_type(a, param->as.parameter.declared_type);
                    if (fn->parameter_types[p].kind == TYPE_UNKNOWN)
                        report(a, "unknown parameter type", param->as.parameter.name);
                }
            }
            Symbol *sym = declare_symbol(a, a->scope, node->as.function.name, ret, SYMBOL_FUNCTION);
            if (sym) sym->function = fn; else function_info_free(fn);
        }
    }
}

SemanticResult *semantic_analyze(const ASTNode *program)
{
    SemanticResult *out = calloc(1, sizeof(*out));
    if (!out) return NULL;
    Analyzer a = {0};
    uses_strings = 0;
    user_name_count = 0;
    next_id = 0;
    a.scope = scope_new(NULL);
    if (!a.scope) { free(out); return NULL; }
    if (!program || program->type != AST_PROGRAM) {
        report(&a, "root node is not a program", (SourceSlice){0});
    } else {
                                                                              
        for (size_t i = 0; i < program->as.program.statements.count; ++i) {
            const ASTNode *n = program->as.program.statements.items[i];
            if (n && n->type == AST_STRUCT_DECLARATION) {
                SourceSlice name = n->as.struct_declaration.name;
                if (find_struct(&a, name)) {
                    report(&a, "duplicate structure declaration", name);
                    continue;
                }
                StructInfo *info = calloc(1, sizeof(*info));
                if (!info) {
                    report(&a, "out of memory predeclaring structure", name);
                    continue;
                }
                info->name = name;
                note_name(&a, name, 1);
                info->next = a.structs;
                a.structs = info;
            }
        }
        for (size_t i = 0; i < program->as.program.statements.count; ++i) {
            const ASTNode *n = program->as.program.statements.items[i];
            if (n && n->type == AST_TYPEDEF)
                analyze_statement(&a, n);
        }
        for (size_t i = 0; i < program->as.program.statements.count; ++i) {
            const ASTNode *n = program->as.program.statements.items[i];
            if (n && n->type == AST_STRUCT_DECLARATION)
                analyze_statement(&a, n);
        }
                                                                     
        register_top_level(&a, program);
        for (size_t i = 0; i < program->as.program.statements.count; ++i) {
            const ASTNode *n = program->as.program.statements.items[i];
            if (!n || n->type == AST_STRUCT_DECLARATION || n->type == AST_TYPEDEF)
                continue;
            analyze_statement(&a, n);
        }
    }
    if (program)
        mark(program, uses_strings);
    *out = a.result;
    scope_free(a.scope);
    while (a.structs) {
        StructInfo *next = a.structs->next;
        Symbol *field = a.structs->fields;
        while (field) { Symbol *fn = field->next; free(field); field = fn; }
        free(a.structs);
        a.structs = next;
    }
    return out;
}

void semantic_result_free(SemanticResult *result)
{
    free(result);
}
