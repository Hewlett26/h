#include "codegen.h"
#include <stdio.h>
#include <stddef.h>
#include <string.h>

static int emit_statement(FILE *output, const ASTNode *node, unsigned int depth);
static int emit_expression(FILE *output, const ASTNode *node);
static int emit_block_contents(FILE *output, const ASTNode *node, unsigned int depth);

static int emit_slice(FILE *output, SourceSlice slice)
{
    if (slice.length == 0)
        return 1;
    if (!slice.start)
        return 0;
    return fwrite(slice.start, 1, slice.length, output) == slice.length;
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

static int emit_expression_list(FILE *output, const ASTNodeList *list)
{
    for (size_t i = 0; i < list->count; i++) {
        if (i && fputs(", ", output) == EOF)
            return 0;
        if (!emit_expression(output, list->items[i]))
            return 0;
    }
    return 1;
}

static int emit_expression(FILE *output, const ASTNode *node)
{
    if (!node)
        return 0;

    switch (node->type) {
        case AST_IDENTIFIER:
            return emit_slice(output, node->as.identifier.name);

        case AST_NUMBER:
            return emit_slice(output, node->as.literal.value);

        case AST_STRING:
            return fputc('"', output) != EOF &&
                   emit_slice(output, node->as.literal.value) &&
                   fputc('"', output) != EOF;

        case AST_CHARACTER:
            return fputc('\'', output) != EOF &&
                   emit_slice(output, node->as.literal.value) &&
                   fputc('\'', output) != EOF;

        case AST_BINARY_EXPR: {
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
            if (!emit_expression_list(output, &node->as.call_expr.arguments))
                return 0;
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
            if (!emit_expression_list(output, &node->as.list.elements))
                return 0;
            return fputc('}', output) != EOF;

        case AST_LIST:
            fprintf(stderr, "Code generation error: list literals need a defined H runtime representation.\n");
            return 0;

        default:
            return 0;
    }
}

static int emit_parameter(FILE *output, const ASTNode *parameter)
{
    if (!parameter || parameter->type != AST_PARAMETER)
        return 0;
    return emit_slice(output, parameter->as.parameter.declared_type) &&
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

static int emit_block_contents(FILE *output, const ASTNode *node, unsigned int depth)
{
    if (!node || node->type != AST_BLOCK)
        return 0;
    for (size_t i = 0; i < node->as.block.statements.count; i++) {
        if (!emit_statement(output, node->as.block.statements.items[i], depth))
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
        fprintf(output, " += hcl_range_step_%zu) ", id) < 0 ||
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
            if (!emit_indent(output, depth) || !emit_slice(output, node->as.function.return_type) ||
                fputc(' ', output) == EOF || !emit_slice(output, node->as.function.name) ||
                fputc('(', output) == EOF || !emit_parameters(output, &node->as.function.parameters) ||
                fputs(") ", output) == EOF || !emit_block(output, node->as.function.body, depth))
                return 0;
            return fputs("\n\n", output) != EOF;

        case AST_VARIABLE_DECLARATION:
            if (!emit_indent(output, depth) ||
                !emit_slice(output, node->as.variable_declaration.declared_type) ||
                fputc(' ', output) == EOF || !emit_slice(output, node->as.variable_declaration.name))
                return 0;
            if (node->as.variable_declaration.array_size) {
                if (fputc('[', output) == EOF ||
                    !emit_expression(output, node->as.variable_declaration.array_size) ||
                    fputc(']', output) == EOF)
                    return 0;
            }
            if (node->as.variable_declaration.value) {
                if (fputs(" = ", output) == EOF ||
                    !emit_expression(output, node->as.variable_declaration.value))
                    return 0;
            }
            return fputs(";\n", output) != EOF;

        case AST_ASSIGNMENT: {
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
            if (node->as.label.statement)
                return emit_statement(output, node->as.label.statement, depth + 1);
            return emit_indent(output, depth + 1) && fputs(";\n", output) != EOF;

        case AST_STRUCT_DECLARATION:
            if (!emit_indent(output, depth))
                return 0;
            if (node->as.struct_declaration.is_typedef && fputs("typedef ", output) == EOF)
                return 0;
            if (fputs("struct ", output) == EOF ||
                !emit_slice(output, node->as.struct_declaration.name) || fputs(" {\n", output) == EOF)
                return 0;
            for (size_t i = 0; i < node->as.struct_declaration.fields.count; i++) {
                const ASTNode *field = node->as.struct_declaration.fields.items[i];
                if (!emit_indent(output, depth + 1) ||
                    !emit_slice(output, field->as.struct_field.declared_type) ||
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
            if (node->as.struct_declaration.is_typedef &&
                (fputc(' ', output) == EOF || !emit_slice(output, node->as.struct_declaration.name)))
                return 0;
            return fputs(";\n", output) != EOF;

        case AST_TYPEDEF:
            return emit_indent(output, depth) && fputs("typedef ", output) != EOF &&
                   emit_slice(output, node->as.typedef_declaration.original_type) &&
                   fputc(' ', output) != EOF && emit_slice(output, node->as.typedef_declaration.alias) &&
                   fputs(";\n", output) != EOF;

        case AST_PREPROCESSOR:
            return emit_slice(output, node->as.preprocessor.source) && fputc('\n', output) != EOF;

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
    return emit_slice(output, node->as.function.return_type) &&
           fputc(' ', output) != EOF &&
           emit_slice(output, node->as.function.name) &&
           fputc('(', output) != EOF &&
           emit_parameters(output, &node->as.function.parameters) &&
           fputs(");\n", output) != EOF;
}

static void find_input_usage(const ASTNode *node, int *uses_input, int *uses_prompt)
{
    if (!node)
        return;

    switch (node->type) {
        case AST_PROGRAM:
            for (size_t i = 0; i < node->as.program.statements.count; i++)
                find_input_usage(node->as.program.statements.items[i], uses_input, uses_prompt);
            break;
        case AST_FUNCTION:
            find_input_usage(node->as.function.body, uses_input, uses_prompt);
            break;
        case AST_BLOCK:
            for (size_t i = 0; i < node->as.block.statements.count; i++)
                find_input_usage(node->as.block.statements.items[i], uses_input, uses_prompt);
            break;
        case AST_VARIABLE_DECLARATION:
            find_input_usage(node->as.variable_declaration.array_size, uses_input, uses_prompt);
            find_input_usage(node->as.variable_declaration.value, uses_input, uses_prompt);
            break;
        case AST_ASSIGNMENT:
            find_input_usage(node->as.assignment.target, uses_input, uses_prompt);
            find_input_usage(node->as.assignment.value, uses_input, uses_prompt);
            break;
        case AST_RETURN:
            find_input_usage(node->as.return_statement.value, uses_input, uses_prompt);
            break;
        case AST_IF:
            find_input_usage(node->as.if_statement.condition, uses_input, uses_prompt);
            find_input_usage(node->as.if_statement.body, uses_input, uses_prompt);
            find_input_usage(node->as.if_statement.else_branch, uses_input, uses_prompt);
            break;
        case AST_WHILE:
            find_input_usage(node->as.while_statement.condition, uses_input, uses_prompt);
            find_input_usage(node->as.while_statement.body, uses_input, uses_prompt);
            break;
        case AST_FOR:
            find_input_usage(node->as.for_statement.iterable, uses_input, uses_prompt);
            find_input_usage(node->as.for_statement.body, uses_input, uses_prompt);
            break;
        case AST_DO_WHILE:
            find_input_usage(node->as.do_while_statement.body, uses_input, uses_prompt);
            find_input_usage(node->as.do_while_statement.condition, uses_input, uses_prompt);
            break;
        case AST_LABEL:
            find_input_usage(node->as.label.statement, uses_input, uses_prompt);
            break;
        case AST_STRUCT_DECLARATION:
            for (size_t i = 0; i < node->as.struct_declaration.fields.count; i++)
                find_input_usage(node->as.struct_declaration.fields.items[i], uses_input, uses_prompt);
            break;
        case AST_STRUCT_FIELD:
            find_input_usage(node->as.struct_field.array_size, uses_input, uses_prompt);
            break;
        case AST_SWITCH:
            find_input_usage(node->as.switch_statement.expression, uses_input, uses_prompt);
            for (size_t i = 0; i < node->as.switch_statement.cases.count; i++)
                find_input_usage(node->as.switch_statement.cases.items[i], uses_input, uses_prompt);
            break;
        case AST_CASE:
            find_input_usage(node->as.case_statement.value, uses_input, uses_prompt);
            find_input_usage(node->as.case_statement.body, uses_input, uses_prompt);
            break;
        case AST_TRY:
            find_input_usage(node->as.try_statement.body, uses_input, uses_prompt);
            find_input_usage(node->as.try_statement.handler, uses_input, uses_prompt);
            break;
        case AST_EXPRESSION_STATEMENT:
            find_input_usage(node->as.expression_statement.expression, uses_input, uses_prompt);
            break;
        case AST_BINARY_EXPR:
            find_input_usage(node->as.binary_expr.left, uses_input, uses_prompt);
            find_input_usage(node->as.binary_expr.right, uses_input, uses_prompt);
            break;
        case AST_UNARY_EXPR:
            find_input_usage(node->as.unary_expr.operand, uses_input, uses_prompt);
            break;
        case AST_CALL_EXPR:
            if (node->as.call_expr.callee && node->as.call_expr.callee->type == AST_IDENTIFIER &&
                slice_is(node->as.call_expr.callee->as.identifier.name, "input")) {
                *uses_input = 1;
                if (node->as.call_expr.arguments.count == 1)
                    *uses_prompt = 1;
            }
            find_input_usage(node->as.call_expr.callee, uses_input, uses_prompt);
            for (size_t i = 0; i < node->as.call_expr.arguments.count; i++)
                find_input_usage(node->as.call_expr.arguments.items[i], uses_input, uses_prompt);
            break;
        case AST_INDEX_EXPR:
            find_input_usage(node->as.index_expr.object, uses_input, uses_prompt);
            find_input_usage(node->as.index_expr.index, uses_input, uses_prompt);
            break;
        case AST_MEMBER_EXPR:
            find_input_usage(node->as.member_expr.object, uses_input, uses_prompt);
            break;
        case AST_LIST:
        case AST_ARRAY_INITIALIZER:
            for (size_t i = 0; i < node->as.list.elements.count; i++)
                find_input_usage(node->as.list.elements.items[i], uses_input, uses_prompt);
            break;
        default:
            break;
    }
}

int codegen_generate(const ASTNode *program, FILE *output)
{
    range_counter = 0;
    if (!program || program->type != AST_PROGRAM || !output)
        return 0;

    int uses_input = 0;
    int uses_prompt = 0;
    find_input_usage(program, &uses_input, &uses_prompt);

    if (fputs("#include <stdio.h>\n#include <stdbool.h>\n#include <stddef.h>\n#include <stdint.h>\n#include <stdlib.h>\n#include <string.h>\ntypedef const char *string;\n#if defined(__GNUC__) && __GNUC__ >= 7\n#define H_FALLTHROUGH __attribute__((fallthrough))\n#else\n#define H_FALLTHROUGH ((void)0)\n#endif\n", output) == EOF)
        return 0;

    if (uses_input &&
        fputs("static char *h_input_storage;\nstatic size_t h_input_capacity;\nstatic string h_input(void)\n{\n    size_t length = 0;\n    if (!h_input_storage) {\n        h_input_capacity = 128;\n        h_input_storage = malloc(h_input_capacity);\n        if (!h_input_storage) return NULL;\n    }\n    int character;\n    while ((character = getchar()) != EOF && character != '\\n') {\n        if (length + 1 >= h_input_capacity) {\n            if (h_input_capacity > SIZE_MAX / 2) return NULL;\n            size_t next_capacity = h_input_capacity * 2;\n            char *next_storage = realloc(h_input_storage, next_capacity);\n            if (!next_storage) return NULL;\n            h_input_storage = next_storage;\n            h_input_capacity = next_capacity;\n        }\n        h_input_storage[length++] = (char)character;\n    }\n    if (character == EOF && length == 0) return \"\";\n    h_input_storage[length] = '\\0';\n    return h_input_storage;\n}\n", output) == EOF)
        return 0;

    if (uses_prompt &&
        fputs("static string h_input_prompt(const char *prompt)\n{\n    if (prompt) fputs(prompt, stdout);\n    return h_input();\n}\n", output) == EOF)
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
