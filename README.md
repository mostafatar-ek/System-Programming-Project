# C-Subset Compiler Simulator (CCS3202 - Assignment 12)

Arab Academy for Science, Technology & Maritime Transport (AAST)

| Student | ID |
|---|---|
| Mostafa Tarek | 241005529 |
| Amr Mohamed Rashad | 241004991 |
| Fady Waseem | 241004696 |

Instructor: Prof. Gouda Ismail · Teaching Assistant: Mohamed Fouad

A front-end compiler simulator for a small subset of C:
**scanner → parser (Left-Most Derivation + parse tree + syntax tree) → semantic analyzer**,
plus the bonus phases **three-address code (3AC) generation** and **3AC optimization**
(seven techniques from Lecture 6).

The compiler is written in **C (C99)** using only the standard library. All data is kept in
fixed-size arrays (no `malloc`). The optional GUI (`gui.py`) is a small Python/Tkinter
viewer that runs the compiler and shows each section of its output in a tab.

## Build

```bash
make                        # builds ./compiler
# or, without make:
cc -o compiler src/*.c      # gcc works the same way
```

## How to run

```bash
./compiler tests/valid/v2_for_loop.c   # print every phase of one program
./compiler -                           # read the program from standard input
./compiler --grammar                   # print the CFG (numbered productions)
./compiler --test                      # run all 22 tests (also: make test); outputs saved to tests/outputs/
```

The command line prints, in order: the source program, token stream, Left-Most Derivation
(a Predict / Match table with the parser stack and the remaining input, like the LL parser of Lec 4–5),
parse tree, syntax tree (AST), symbol table, diagnostics (lexical / syntax / semantic, each separately), 3AC,
and optimized 3AC with the list of optimizations applied. The exit code is 0 for a valid
program and 1 otherwise.

**GUI:** on macOS double-click `run_gui.command`; elsewhere run `python3 gui.py`.
It builds the compiler with `make` if needed, then: choose any test program from the
**Example** list (it loads and runs at once), or type/open your own and press **Run (F5)**.
Each phase has its own tab (Tokens, Symbol Table, LL Parser, Parse Tree, Syntax Tree,
Diagnostics, 3AC, Optimized 3AC, Grammar (CFG)); **Run all tests** shows the results in **Test Results**.
The Parse Tree and Syntax Tree tabs draw the tree top-down as in the lectures (root at the top,
one arrow per child); use **Zoom −/+** and drag with the mouse to move around a large tree.
The GUI needs Python 3 with Tk 8.6 or newer. Apple's built-in `/usr/bin/python3` ships Tk 8.5,
which can hang on recent macOS, so `run_gui.command` uses Python 3.12 through `uv` when installed.

## Supported language subset

| Feature | Supported |
|---|---|
| Types | `int`, `float` |
| Declarations | `int a, b = 4, c;` (comma lists, optional initializer) |
| Statements | assignment `x = expr;`, `x++;`, `x--;`, blocks `{ ... }` |
| Control flow | `for (init; cond; update) stmt`, `while (cond) stmt`, `if (cond) stmt [else stmt]` |
| Expressions | `+ - * / %`, unary `-`, parentheses, relational `< > <= >= == !=` |
| Comments | `// line` and `/* block */` |

Statements are written at top level (no `main()` function wrapper).

## Optimizations (bonus phase 5)

Constant propagation, copy propagation, common sub-expression elimination, constant folding,
algebraic simplification, strength reduction (`x * 2` → `x + x`) and dead-code elimination,
repeated until nothing changes. Code movement (Lecture 6) is not implemented: it needs loop
analysis. Every optimization is checked by running the 3AC before and after with a small
interpreter; the final values must be identical.

## Project files

| File | Contents |
|---|---|
| `src/compiler.h` | Shared structs (`Token`, `Symbol`, `Error`, `Ast`, `Quad`), size limits, prototypes |
| `src/lexer.c` | Phase 1: hand-written scanner, symbol table, lexical errors |
| `src/parser.c` | Phase 2: the CFG (table `G`), recursive-descent parser, LMD, parse tree, AST and its printing |
| `src/semantic.c` | Phase 3: scopes, type rules, semantic errors |
| `src/codegen.c` | Bonus 4: 3AC generation |
| `src/optimizer.c` | Bonus 5: optimizer and 3AC interpreter (used to verify optimizations) |
| `src/main.c` | Pipeline (`compile()`), command line, text output of each phase |
| `src/tests.c` | Automatic test runner (`./compiler --test`) |
| `Makefile` | Build rules |
| `gui.py`, `run_gui.command` | Optional GUI viewer and its macOS launcher |
| `tests/` | Test programs (`valid/`, `lexical/`, `syntax/`, `semantic/`) and `outputs/` |
| `Report.docx/.pdf`, `IEEE_Paper.docx/.pdf`, `Compiler_Presentation.pptx` | Report, IEEE paper, slides |

## External libraries

None. The compiler uses only the C standard library; the optional GUI uses Python's built-in `tkinter`.
