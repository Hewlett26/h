CC ?= cc
CFLAGS ?= -std=c11 -O3 -flto -DNDEBUG -Wall -Wextra -Wpedantic
CPPFLAGS ?= -Isrc
LDFLAGS ?= -s

SOURCES = src/lexer.c src/parser.c src/semantic.c src/codegen.c src/main.c
HEADERS = src/lexer.h src/parser.h src/semantic.h src/codegen.h
TARGET = build/hcl
EXAMPLE_BINARIES = examples/for_if_continue examples/header_passthrough examples/hello examples/switch examples/control_flow examples/data_and_switch examples/pointers_and_typedefs examples/negative_range examples/input examples/global_variables examples/pointer_members examples/struct_typedef examples/goto examples/elif examples/fixed_width examples/recursion examples/one_arg_range examples/operators examples/break_continue examples/input_no_prompt examples/zero_initializer

.PHONY: all clean test

all: $(TARGET)

$(TARGET): $(SOURCES) $(HEADERS)
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SOURCES) $(LDFLAGS) -o $(TARGET)

clean:
	rm -f $(TARGET) $(EXAMPLE_BINARIES) examples/*.c

test: $(TARGET)
	HCC="$(CC)" ./$(TARGET) --run examples/hello.hc
	HCC="$(CC)" ./$(TARGET) --run examples/for_if_continue.hc
	HCC="$(CC)" ./$(TARGET) --run examples/header_passthrough.hc
	HCC="$(CC)" ./$(TARGET) --run examples/control_flow.hc
	HCC="$(CC)" ./$(TARGET) --run examples/data_and_switch.hc
	HCC="$(CC)" ./$(TARGET) --run examples/pointers_and_typedefs.hc
	HCC="$(CC)" ./$(TARGET) --run examples/negative_range.hc
	HCC="$(CC)" ./$(TARGET) --run examples/operators.hc
	HCC="$(CC)" ./$(TARGET) --run examples/break_continue.hc
	HCC="$(CC)" ./$(TARGET) --run examples/global_variables.hc
	HCC="$(CC)" ./$(TARGET) --run examples/pointer_members.hc
	HCC="$(CC)" ./$(TARGET) --run examples/struct_typedef.hc
	HCC="$(CC)" ./$(TARGET) --run examples/goto.hc
	HCC="$(CC)" ./$(TARGET) --run examples/elif.hc
	HCC="$(CC)" ./$(TARGET) --run examples/fixed_width.hc
	HCC="$(CC)" ./$(TARGET) --run examples/recursion.hc
	HCC="$(CC)" ./$(TARGET) --run examples/one_arg_range.hc
	HCC="$(CC)" ./$(TARGET) --run examples/switch.hc
	HCC="$(CC)" ./$(TARGET) --run examples/zero_initializer.hc
	printf 'Hewlett\n' | HCC="$(CC)" ./$(TARGET) --run examples/input.hc
	printf 'without prompt\n' | HCC="$(CC)" ./$(TARGET) --run examples/input_no_prompt.hc
	HCC="$(CC)" ./$(TARGET) -o build/strings tests/strings.hc
	./build/strings < tests/strings.in | diff - tests/strings.out
	HCC="$(CC)" ./$(TARGET) -o build/fixes tests/fixes.hc
	./build/fixes | diff - tests/fixes.out
	HCC="$(CC)" ./$(TARGET) -o build/names tests/names.hc
	./build/names | diff - tests/names.out
