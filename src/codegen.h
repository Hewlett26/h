#ifndef H_CODEGEN_H
#define H_CODEGEN_H

#include <stdio.h>
#include "parser.h"

int codegen_generate(const ASTNode *program, FILE *output);

#endif
