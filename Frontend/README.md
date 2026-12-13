# Warp Frontend

`warpc` checks Warp source, generates LLVM IR, and runs [Warp Tunnel](app.warp) with LLVM MCJIT.

## Build and run

Requires CMake 3.28+, a C++17 compiler, ANTLR4 and its C++ runtime, LLVM, and SDL2.
CMake fetches CLI11 through CPM during configuration.

Run from the repository root.

```bash
cmake -S Frontend -B build/frontend
cmake --build build/frontend --target warpc
build/frontend/bin/warpc Frontend/app.warp --run
```

Click the window to stop the animation, then close it.

## Command-line options

By default, `warpc` checks the source file.

| Option | Effect |
| --- | --- |
| `--dump-symbols` | Print the symbol table. |
| `-o FILE`, `--output FILE` | Write verified LLVM IR. Use `-o -` for stdout, which sends the symbol dump to stderr. |
| `--run` | Execute `fn app()` with MCJIT. Combine with `-o` to save the IR before execution. |
| `-h`, `--help` | Show command-line help. |

## Grammar

See [Warp.g4](Warp.g4) for the ANTLR4 grammar and [tests](tests/) for examples.
Scalars and function results are `i64`. Conditions treat zero as false.
In the BNF below, `ε` denotes an empty production.

```bnf
<program> ::= <decl> | <program> <decl>
<decl> ::= "const" IDENT "=" <expr> ";"
         | "const" IDENT ":" <array> "=" "[" <args> <comma> "]" ";"
         | "fn" IDENT "(" <params> ")" <block>
<array> ::= "[" <size> "]"
<size> ::= INTEGER | IDENT
<comma> ::= "," | ε
<params> ::= <param-list> | ε
<param-list> ::= <param> | <param-list> "," <param>
<param> ::= IDENT | IDENT ":" "ref" <mut> <array>
<mut> ::= "mut" | ε

<block> ::= "{" <stmts> "}"
<stmts> ::= <stmts> <stmt> | ε
<stmt> ::= "let" <mut> IDENT "=" <expr> ";"
         | "let" "mut" IDENT ":" <array> ";"
         | <place> "=" <expr> ";" | <call> ";"
         | "if" <expr> <block> <else>
         | "for" IDENT "in" <expr> <range> <expr> <block>
         | "return" <expr> ";" | "return" ";"
<else> ::= "else" <block> | ε
<range> ::= ".." | "..="
<place> ::= IDENT | IDENT "[" <expr> "]"
<call> ::= IDENT "(" <opt-args> ")"
<opt-args> ::= <args> | ε
<args> ::= <expr> | <args> "," <expr>

<expr> ::= <or>
<or> ::= <and> | <or> "||" <and>
<and> ::= <cmp> | <and> "&&" <cmp>
<cmp> ::= <bit-or> | <bit-or> <cmp-op> <bit-or>
<cmp-op> ::= "==" | "!=" | "<" | "<=" | ">" | ">="
<bit-or> ::= <shift> | <bit-or> "|" <shift>
<shift> ::= <sum> | <shift> "<<" <sum> | <shift> ">>" <sum>
<sum> ::= <product> | <sum> "+" <product> | <sum> "-" <product>
<product> ::= <unary> | <product> "*" <unary> | <product> "/" <unary> | <product> "%" <unary>
<unary> ::= <primary> | "-" <unary> | "!" <unary>
<primary> ::= INTEGER | "true" | "false" | <place> | <call> | "(" <expr> ")"
```
