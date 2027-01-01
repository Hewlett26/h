#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "codegen.h"
#include "lexer.h"
#include "parser.h"
#include "semantic.h"

typedef struct {
    const char *source_path;
    const char *output_path;
    const char *compiler;
    int emit_c;
    int run_output;
} Options;

static char *copy_string(const char *value)
{
    size_t length = strlen(value);
    char *copy = malloc(length + 1);
    if (!copy)
        return NULL;
    memcpy(copy, value, length + 1);
    return copy;
}

static int has_hc_extension(const char *path)
{
    size_t length = strlen(path);
    return length >= 3 && strcmp(path + length - 3, ".hc") == 0;
}

static char *source_directory(const char *source_path)
{
    const char *separator = strrchr(source_path, '/');
    if (!separator)
        return copy_string(".");
    size_t length = separator == source_path ? 1 : (size_t)(separator - source_path);
    char *directory = malloc(length + 1);
    if (!directory)
        return NULL;
    memcpy(directory, source_path, length);
    directory[length] = '\0';
    return directory;
}

static char *default_output_path(const char *source_path, int emit_c)
{
    size_t length = strlen(source_path);
    size_t stem_length = length - 3;
    const char *suffix = emit_c ? ".c" : "";
    size_t suffix_length = strlen(suffix);
    char *path = malloc(stem_length + suffix_length + 1);
    if (!path)
        return NULL;
    memcpy(path, source_path, stem_length);
    memcpy(path + stem_length, suffix, suffix_length + 1);
    return path;
}

static void print_usage(FILE *stream)
{
    fputs("Usage: hcl [options] <source.hc>\n"
          "Options:\n"
          "  -o <path>       Set output executable or generated C path\n"
          "  --cc <compiler> Select the C compiler (default: cc)\n"
          "  --emit-c        Generate C source without compiling it\n"
          "  -r, --run       Run the compiled program after a successful build\n"
          "  -h, --help      Show this help\n"
          "  --version       Show compiler version\n", stream);
}

static int blank_comments(char *p)
{
    while (*p) {
        if (*p == '"' || *p == '\'') {
            char quote = *p++;
            while (*p && *p != quote && *p != '\n') {
                if (*p == '\\' && p[1]) p++;
                p++;
            }
            if (*p == quote) p++;
        } else if (p[0] == '/' && p[1] == '/') {
            while (*p && *p != '\n') *p++ = ' ';
        } else if (p[0] == '/' && p[1] == '*') {
            char *end = strstr(p + 2, "*/");
            if (!end) {
                fputs("Error: unterminated block comment.\n", stderr);
                return 0;
            }
            for (end += 2; p < end; p++)
                if (*p != '\n') *p = ' ';
        } else {
            if (*p == '\r' && p[1] == '\n') *p = ' ';
            p++;
        }
    }
    return 1;
}

static int parse_options(int argc, char **argv, Options *options)
{
    options->source_path = NULL;
    options->output_path = NULL;
    options->compiler = getenv("HCC");
    if (!options->compiler || !options->compiler[0])
        options->compiler = "cc";
    options->emit_c = 0;
    options->run_output = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(stdout);
            return 2;
        }
        if (strcmp(argv[i], "--version") == 0) {
            puts("HCl 0.1.2");
            return 2;
        }
        if (strcmp(argv[i], "--emit-c") == 0) {
            options->emit_c = 1;
            continue;
        }
        if (strcmp(argv[i], "--run") == 0 || strcmp(argv[i], "-r") == 0) {
            options->run_output = 1;
            continue;
        }
        if (strcmp(argv[i], "-o") == 0 || strcmp(argv[i], "--cc") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "Error: %s requires an argument.\n", argv[i]);
                return 0;
            }
            const char *value = argv[++i];
            if (strcmp(argv[i - 1], "-o") == 0)
                options->output_path = value;
            else
                options->compiler = value;
            continue;
        }
        if (argv[i][0] == '-') {
            fprintf(stderr, "Error: unknown option '%s'.\n", argv[i]);
            return 0;
        }
        if (options->source_path) {
            fputs("Error: only one input file may be compiled at a time.\n", stderr);
            return 0;
        }
        options->source_path = argv[i];
    }

    if (!options->source_path) {
        fputs("Error: no input file supplied.\n", stderr);
        print_usage(stderr);
        return 0;
    }
    if (options->run_output && options->emit_c) {
        fputs("Error: --run cannot be used with --emit-c.\n", stderr);
        return 0;
    }
    if (!has_hc_extension(options->source_path)) {
        fputs("Error: input file must have a .hc extension.\n", stderr);
        return 0;
    }
    return 1;
}

static char *read_source_file(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        fprintf(stderr, "Error: cannot open '%s': %s\n", path, strerror(errno));
        return NULL;
    }
    if (fseek(file, 0, SEEK_END) != 0) {
        fprintf(stderr, "Error: cannot seek '%s'.\n", path);
        fclose(file);
        return NULL;
    }
    long file_size = ftell(file);
    if (file_size < 0 || (unsigned long)file_size > (unsigned long)(SIZE_MAX - 1)) {
        fprintf(stderr, "Error: invalid or unsupported file size for '%s'.\n", path);
        fclose(file);
        return NULL;
    }
    if (fseek(file, 0, SEEK_SET) != 0) {
        fprintf(stderr, "Error: cannot rewind '%s'.\n", path);
        fclose(file);
        return NULL;
    }

    size_t size = (size_t)file_size;
    char *source = malloc(size + 1);
    if (!source) {
        fputs("Error: memory allocation failed.\n", stderr);
        fclose(file);
        return NULL;
    }
    size_t bytes_read = fread(source, 1, size, file);
    int read_failed = bytes_read != size || ferror(file);
    fclose(file);
    if (read_failed) {
        fprintf(stderr, "Error: failed to read '%s'.\n", path);
        free(source);
        return NULL;
    }
    source[size] = '\0';
    return source;
}

static FILE *create_temporary_c_file(char **path_out)
{
    char template_path[] = "/tmp/hcl-XXXXXX";
    int descriptor = mkstemp(template_path);
    if (descriptor < 0) {
        fprintf(stderr, "Error: cannot create temporary C file: %s\n", strerror(errno));
        return NULL;
    }
    FILE *file = fdopen(descriptor, "wb");
    if (!file) {
        fprintf(stderr, "Error: cannot open temporary C file: %s\n", strerror(errno));
        close(descriptor);
        unlink(template_path);
        return NULL;
    }
    *path_out = copy_string(template_path);
    if (!*path_out) {
        fputs("Error: memory allocation failed.\n", stderr);
        fclose(file);
        unlink(template_path);
        return NULL;
    }
    return file;
}

static int run_process(char *const arguments[])
{
    pid_t process = fork();
    if (process < 0) {
        fprintf(stderr, "Error: cannot start process: %s\n", strerror(errno));
        return -1;
    }
    if (process == 0) {
        execvp(arguments[0], arguments);
        fprintf(stderr, "Error: cannot execute '%s': %s\n", arguments[0], strerror(errno));
        _exit(127);
    }

    int status;
    while (waitpid(process, &status, 0) < 0) {
        if (errno == EINTR)
            continue;
        fprintf(stderr, "Error: waiting for process failed: %s\n", strerror(errno));
        return -1;
    }
    if (WIFEXITED(status))
        return WEXITSTATUS(status);
    if (WIFSIGNALED(status))
        return 128 + WTERMSIG(status);
    return -1;
}

static char *create_temporary_output_path(const char *output_path)
{
    size_t length = strlen(output_path);
    const char suffix[] = ".tmpXXXXXX";
    if (length > SIZE_MAX - sizeof(suffix))
        return NULL;
    char *path = malloc(length + sizeof(suffix));
    if (!path)
        return NULL;
    memcpy(path, output_path, length);
    memcpy(path + length, suffix, sizeof(suffix));
    int descriptor = mkstemp(path);
    if (descriptor < 0) {
        fprintf(stderr, "Error: cannot create temporary executable beside '%s': %s\n",
                output_path, strerror(errno));
        free(path);
        return NULL;
    }
    if (fchmod(descriptor, S_IRWXU) != 0) {
        fprintf(stderr, "Error: cannot set temporary executable permissions: %s\n", strerror(errno));
        close(descriptor);
        unlink(path);
        free(path);
        return NULL;
    }
    if (close(descriptor) != 0) {
        fprintf(stderr, "Error: cannot close temporary executable: %s\n", strerror(errno));
        unlink(path);
        free(path);
        return NULL;
    }
    return path;
}

static int compile_c_source(const char *compiler, const char *c_path,
                            const char *include_directory, const char *output_path)
{
    char *arguments[] = {
        (char *)compiler,
        "-std=c11",
        "-Wall",
        "-Wextra",
        "-Wpedantic",
        "-O2",
        "-I",
        (char *)include_directory,
        "-x",
        "c",
        (char *)c_path,
        "-o",
        (char *)output_path,
        NULL
    };
    return run_process(arguments);
}

static int run_output_program(const char *path)
{
    char *execution_path;
    if (strchr(path, '/')) {
        execution_path = copy_string(path);
    } else {
        size_t length = strlen(path);
        execution_path = malloc(length + 3);
        if (execution_path) {
            execution_path[0] = '.';
            execution_path[1] = '/';
            memcpy(execution_path + 2, path, length + 1);
        }
    }
    if (!execution_path) {
        fputs("Error: memory allocation failed.\n", stderr);
        return 1;
    }
    char *arguments[] = { execution_path, NULL };
    int status = run_process(arguments);
    free(execution_path);
    return status < 0 ? 1 : status;
}

int main(int argc, char **argv)
{
    Options options;
    int option_status = parse_options(argc, argv, &options);
    if (option_status == 2)
        return 0;
    if (!option_status)
        return 2;

    char *default_output = NULL;
    const char *output_path = options.output_path;
    if (output_path && (strcmp(output_path, options.source_path) == 0 ||
                        has_hc_extension(output_path))) {
        fputs("Error: output path must not overwrite the H source file.\n", stderr);
        return 2;
    }
    if (!output_path) {
        default_output = default_output_path(options.source_path, options.emit_c);
        if (!default_output) {
            fputs("Error: memory allocation failed.\n", stderr);
            return 1;
        }
        output_path = default_output;
    }

    char *include_directory = source_directory(options.source_path);
    if (!include_directory) {
        fputs("Error: memory allocation failed.\n", stderr);
        free(default_output);
        return 1;
    }

    char *source = read_source_file(options.source_path);
    if (!source) {
        free(include_directory);
        free(default_output);
        return 1;
    }

    size_t token_count = 0;
    if (!blank_comments(source)) {
        free(source);
        return 1;
    }
    Token *tokens = lexer_tokenize(source, &token_count);
    if (!tokens) {
        fputs("Error: tokenization failed.\n", stderr);
        free(source);
        free(include_directory);
        free(default_output);
        return 1;
    }

    ASTNode *program = parser_parse(tokens, token_count);
    if (!program) {
        fputs("Error: parsing failed.\n", stderr);
        free(tokens);
        free(source);
        free(include_directory);
        free(default_output);
        return 1;
    }

    printf("Parsing successful!\nStatements parsed: %zu\n", program->as.program.statements.count);

    SemanticResult *semantic = semantic_analyze(program);
    if (!semantic) {
        fputs("Error: semantic analysis could not run.\n", stderr);
        ast_free(program);
        free(tokens);
        free(source);
        free(include_directory);
        free(default_output);
        return 1;
    }

    printf("\nSemantic analysis complete.\nErrors: %d\nWarnings: %d\n",
           semantic->errors, semantic->warnings);
    if (semantic->errors != 0) {
        fputs("Semantic analysis failed.\n", stderr);
        semantic_result_free(semantic);
        ast_free(program);
        free(tokens);
        free(source);
        free(include_directory);
        free(default_output);
        return 1;
    }
    puts("Program passed semantic analysis!");

    char *temporary_path = NULL;
    FILE *generated_file;
    if (options.emit_c) {
        generated_file = fopen(output_path, "wb");
        if (!generated_file)
            fprintf(stderr, "Error: cannot create '%s': %s\n", output_path, strerror(errno));
    } else {
        generated_file = create_temporary_c_file(&temporary_path);
    }

    int success = generated_file != NULL;
    if (success && !codegen_generate(program, generated_file)) {
        fputs("Error: C code generation failed.\n", stderr);
        success = 0;
    }
    if (generated_file && fclose(generated_file) != 0) {
        fputs("Error: failed to finish writing generated C source.\n", stderr);
        success = 0;
    }
    if (!success && options.emit_c)
        unlink(output_path);

    int result = 0;
    if (success && options.emit_c) {
        printf("Generated C source: %s\n", output_path);
    } else if (success) {
        char *temporary_output = create_temporary_output_path(output_path);
        if (!temporary_output) {
            result = 1;
        } else {
            printf("Compiling with %s...\n", options.compiler);
            result = compile_c_source(options.compiler, temporary_path,
                                      include_directory, temporary_output);
            if (result == 0 && chmod(temporary_output, 0755) != 0) {
                fprintf(stderr, "Error: cannot set executable permissions: %s\n", strerror(errno));
                result = 1;
            }
            if (result == 0 && rename(temporary_output, output_path) != 0) {
                fprintf(stderr, "Error: cannot move executable into '%s': %s\n",
                        output_path, strerror(errno));
                result = 1;
            }
            if (result == 0) {
                printf("Build successful: %s\n", output_path);
                if (options.run_output) {
                    fflush(stdout);
                    result = run_output_program(output_path);
                }
            } else {
                fprintf(stderr, "C compiler or output installation failed with status %d.\n", result);
                unlink(temporary_output);
            }
            free(temporary_output);
        }
    } else {
        result = 1;
    }

    if (temporary_path) {
        unlink(temporary_path);
        free(temporary_path);
    }
    semantic_result_free(semantic);
    ast_free(program);
    free(tokens);
    free(source);
    free(include_directory);
    free(default_output);
    return result;
}
