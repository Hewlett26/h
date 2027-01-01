#ifndef H_SEMANTIC_H
#define H_SEMANTIC_H

#include "parser.h"

typedef enum {
    TYPE_VOID,
    TYPE_BOOL,
    TYPE_CHAR,
    TYPE_INT,
    TYPE_FLOAT,
    TYPE_DOUBLE,
    TYPE_STRING,
    TYPE_STRUCT,
    TYPE_NULL,
    TYPE_UNKNOWN,
    TYPE_ERROR
} SemanticTypeKind;

typedef struct {
    SemanticTypeKind kind;
    int is_unsigned;
    int is_const;
    unsigned int pointer_depth;
    unsigned int array_depth;
    unsigned int bit_width;
    SourceSlice name;                                                   
} SemanticType;

typedef struct {
    int errors;
    int warnings;
} SemanticResult;

                                                                                  
SemanticResult *semantic_analyze(const ASTNode *program);
void semantic_result_free(SemanticResult *result);
int semantic_user_name(const char *start, size_t length, int as_type);

#endif
