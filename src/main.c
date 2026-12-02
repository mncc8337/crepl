#include <libtcc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define NOB_STRIP_PREFIX
#define NOB_IMPLEMENTATION
#include <nob.h>

#if defined(Y) || defined(N)
#error "Can only use stb_c_lexer in contexts where the preprocessor symbols 'Y' and 'N' are not defined"
#endif

#define STB_C_LEX_C_DECIMAL_INTS    Y   //  "0|[1-9][0-9]*"                        CLEX_intlit
#define STB_C_LEX_C_HEX_INTS        Y   //  "0x[0-9a-fA-F]+"                       CLEX_intlit
#define STB_C_LEX_C_OCTAL_INTS      Y   //  "[0-7]+"                               CLEX_intlit
#define STB_C_LEX_C_DECIMAL_FLOATS  Y   //  "[0-9]*(.[0-9]*([eE][-+]?[0-9]+)?)     CLEX_floatlit
#define STB_C_LEX_C99_HEX_FLOATS    N   //  "0x{hex}+(.{hex}*)?[pP][-+]?{hex}+     CLEX_floatlit
#define STB_C_LEX_C_IDENTIFIERS     Y   //  "[_a-zA-Z][_a-zA-Z0-9]*"               CLEX_id
#define STB_C_LEX_C_DQ_STRINGS      Y   //  double-quote-delimited strings with escapes  CLEX_dqstring
#define STB_C_LEX_C_SQ_STRINGS      N   //  single-quote-delimited strings with escapes  CLEX_ssstring
#define STB_C_LEX_C_CHARS           Y   //  single-quote-delimited character with escape CLEX_charlits
#define STB_C_LEX_C_COMMENTS        Y   //  "/* comment */"
#define STB_C_LEX_CPP_COMMENTS      Y   //  "// comment to end of line\n"
#define STB_C_LEX_C_COMPARISONS     Y   //  "==" CLEX_eq  "!=" CLEX_noteq   "<=" CLEX_lesseq  ">=" CLEX_greatereq
#define STB_C_LEX_C_LOGICAL         Y   //  "&&"  CLEX_andand   "||"  CLEX_oror
#define STB_C_LEX_C_SHIFTS          Y   //  "<<"  CLEX_shl      ">>"  CLEX_shr
#define STB_C_LEX_C_INCREMENTS      Y   //  "++"  CLEX_plusplus "--"  CLEX_minusminus
#define STB_C_LEX_C_ARROW           Y   //  "->"  CLEX_arrow
#define STB_C_LEX_EQUAL_ARROW       N   //  "=>"  CLEX_eqarrow
#define STB_C_LEX_C_BITWISEEQ       Y   //  "&="  CLEX_andeq    "|="  CLEX_oreq     "^="  CLEX_xoreq
#define STB_C_LEX_C_ARITHEQ         Y   //  "+="  CLEX_pluseq   "-="  CLEX_minuseq
                                        //  "*="  CLEX_muleq    "/="  CLEX_diveq    "%=" CLEX_modeq
                                        //  if both STB_C_LEX_C_SHIFTS & STB_C_LEX_C_ARITHEQ:
                                        //                      "<<=" CLEX_shleq    ">>=" CLEX_shreq

#define STB_C_LEX_PARSE_SUFFIXES    N   // letters after numbers are parsed as part of those numbers, and must be in suffix list below
#define STB_C_LEX_DECIMAL_SUFFIXES  ""  // decimal integer suffixes e.g. "uUlL" -- these are returned as-is in string storage
#define STB_C_LEX_HEX_SUFFIXES      ""  // e.g. "uUlL"
#define STB_C_LEX_OCTAL_SUFFIXES    ""  // e.g. "uUlL"
#define STB_C_LEX_FLOAT_SUFFIXES    ""  //

#define STB_C_LEX_0_IS_EOF             Y  // if Y, ends parsing at '\0'; if N, returns '\0' as token
#define STB_C_LEX_INTEGERS_AS_DOUBLES  N  // parses integers as doubles so they can be larger than 'int', but only if STB_C_LEX_USE_STDLIB==N
#define STB_C_LEX_MULTILINE_DSTRINGS   N  // allow newlines in double-quoted strings // @TODO These two don't currently do anything. See
                                          //                                                  the Status section at the start of the file.
#define STB_C_LEX_MULTILINE_SSTRINGS   N  // allow newlines in single-quoted strings // @TODO See comment above
#define STB_C_LEX_USE_STDLIB           Y  // use strtod,strtol for parsing #s; otherwise inaccurate hack
#define STB_C_LEX_DOLLAR_IDENTIFIER    N  // allow $ as an identifier character
#define STB_C_LEX_FLOAT_NO_DECIMAL     Y  // allow floats that have no decimal point if they have an exponent

#define STB_C_LEX_DISCARD_PREPROCESSOR Y  // discard C-preprocessor directives (e.g. after prepocess
                                          // still have #line, #pragma, etc)

#define STB_C_LEX_OCTAL_CHARS          Y  // allow octal chars in strings

#define STB_C_LEX_HEX_CHARS            Y  // allow hex chars in strings

//#define STB_C_LEX_ISWHITE(str)    ... // return length in bytes of whitespace characters if first char is whitespace

#define STB_C_LEXER_DEFINITIONS         // This line prevents the header file from replacing your definitions

#define STB_C_LEXER_IMPLEMENTATION
#include <stb_c_lexer.h>

typedef struct {
    const char* name;
    const void* addr;
    const char* decl;
    int type;
    TCCState* state;
} symbol_t;

typedef struct {
    symbol_t* items;
    unsigned count;
    unsigned capacity;
} symbols_t;

typedef struct {
    const char** items;
    unsigned count;
    unsigned capacity;
} types_t;

enum LINETYPE {
    SYMBOL,
    EXPRESSION,
    TYPEDEF,
    MACRO,
};

const char* STORAGE_CLASS_SPECIFIERS[] = {
    "extern",
    "static",
    "auto",
    "register",
};

// resolve runtime files relative to the executable instead of the current
// working directory, so crepl can be launched from anywhere.
const char* libtcc1_archive_path(void) {
    String_Builder path = {0};
    char *exe = temp_running_executable_path();
    char *dir = temp_dir_name(exe);
    sb_appendf(&path, "%s/libtcc1.a", dir);
    sb_append_null(&path);
    return path.items;
}

const char* tcc_sysinclude_path(void) {
    // TODO: add option to add custom include path
    String_Builder path = {0};
    char *exe = temp_running_executable_path();
    char *dir = temp_dir_name(exe);
    sb_appendf(&path, "%s/../tcc_include", dir);
    sb_append_null(&path);
    return path.items;
}

void error_func(void* error_opaque, const char* msg) {
    (void)error_opaque;
    puts(msg);
}

// return 1 if succeed
//        0 if already present
//        2 if error
int add_type(types_t* types, const char* typename) {
    for(unsigned i = 0; i < types->count; i++) {
        if(strcmp(typename, types->items[i]) == 0) {
            return 0;
        }
    }

    const char* name = strdup(typename);
    if(!name)
        return 2;

    da_append(types, name);
    return 1;
}

// return 1 if succeed
//        0 if not found
int remove_type(types_t* types, const char* typename) {
    int idx = -1;
    for(unsigned i = 0; i < types->count; i++) {
        if(strcmp(typename, types->items[i]) == 0) {
            idx = i;
            break;
        }
    }

    if(idx < 0) return 0;

    free((void*)types->items[idx]);

    if(idx == (int)(types->count - 1)) {
        types->count--;
        return 1;
    }

    for(unsigned i = idx + 1; i < types->count; i++) {
        types->items[i - 1] = types->items[i];
    }
    types->count--;
    return 1;
}

void clear_symbol(symbol_t* sym) {
    if(sym->name) free((void*)sym->name);
    if(sym->decl) free((void*)sym->decl);
    if(sym->state) tcc_delete(sym->state);
    sym->name = NULL;
    sym->decl = NULL;
    sym->state = NULL;
}

// return 1 if deleted
//        0 if not found
int delete_symbol(symbols_t* syms, types_t* types, symbol_t* sym) {
    int idx = -1;
    for(unsigned i = 0; i < syms->count; i++) {
        if(syms->items + i == sym) {
            idx = i;
            break;
        }
    }

    if(idx < 0) return 0;

    if(syms->items[idx].type == TYPEDEF && syms->items[idx].name) {
        remove_type(types, syms->items[idx].name);
    }

    clear_symbol(sym);

    if(idx == (int)(syms->count - 1)) {
        syms->count--;
        return 1;
    }

    for(unsigned i = idx + 1; i < syms->count; i++) {
        syms->items[i - 1] = syms->items[i];
    }
    syms->count--;

    return 1;
}

// return 1 if replaced
//        0 if not found
int find_and_replace_symbol(symbols_t* syms, types_t* types, const symbol_t sym) {
    int idx = -1;
    for(unsigned i = 0; i < syms->count; i++) {
        if(syms->items[i].type == MACRO) continue;
        if(strcmp(syms->items[i].name, sym.name) == 0) {
            idx = i;
            break;
        }
    }

    if(idx < 0) return 0;

    if(syms->items[idx].type == TYPEDEF && sym.type != TYPEDEF && syms->items[idx].name) {
        remove_type(types, syms->items[idx].name);
    }

    clear_symbol(syms->items + idx);
    syms->items[idx].name = sym.name;
    syms->items[idx].addr = sym.addr;
    syms->items[idx].decl = sym.decl;
    syms->items[idx].type = sym.type;
    syms->items[idx].state = sym.state;
    return 1;
}

// return empty String_Builder if EOF
// string returned is null-terminated
// FIXME: use a proper syntax checker
String_Builder input() {
    String_Builder line = {0};

    int bracket_opended = 0;

    for(;;) {
        int chr = getchar();
        if(chr == EOF) {
            if(line.count == 0) {
                sb_free(line);
                line.items = NULL;
            } else {
                sb_append_null(&line);
            }
            return line;
        }

        if(chr == '\n' && bracket_opended == 0) {
            // only stop if all brackets are closed and we just ended a C line
            // i know it also accept (} or sth like that but it is invalid syntaxs anyway
            sb_append_null(&line);
            return line;
        }

        if(chr == '\b') {
            if(line.count > 0) line.count--;
        } else {
            // add to the buffer
            sb_append(&line, chr);

            if(chr == '(' || chr == '[' || chr == '{') {
                bracket_opended++;
            } else if(chr == ')' || chr == ']' || chr == '}') {
                if(bracket_opended > 0) bracket_opended--;
            }
        }
    }

    // not reachable
}

// return 1 if succeed
//        0 if failed
//        2 if error
//        3 if parser error (let the compiler inspect)
int parse_symbols(symbol_t* sym, stb_lexer* lexer, types_t* types) {
    // NOTE: currently not support function pointer decls
    // FIXME: support arrays: int a[10]; int b[100][100];

    // if the first token is an CLEX_id
    // then maybe it is an declaration
    // get all of then, find the symbol name and type
    // then construct an extern statement for the prefixes

    // loop and save everything up to the symbol name
    // (or the type name if is a typedef)
    // to `prototype`
    String_Builder prototype = {0};
    String_Builder prev_token_str = {0};
    int prev_token = 0;
    unsigned id_count = 0; // counts id token outside any brackets
    int last_token_is_an_id = 0;
    int has_type_specifier = 0;
    int is_typedef = 0;
    int unparsed_struct = 0; // struct or union
    unsigned bracket_opened = 0;
    while(stb_c_lexer_get_token(lexer)) {
        // save '*'s inbetween 2 ids
        if(lexer->token == '*')
            goto save_to_prototype;

        // maintain struct parsing state
        if(unparsed_struct && (lexer->token == '{' || lexer->token == '}')) {
            if(lexer->token == '{') {
                bracket_opened++;
            } else {
                if(bracket_opened == 0) {
                    puts("crepl: parser: error: illegal bracket closing.");
                    sb_free(prototype);
                    sb_free(prev_token_str);
                    return 3;
                }

                bracket_opened--;

                if(bracket_opened == 0)
                    unparsed_struct--;
            }
            // save the bracket
            // this is needed because when the last bracket is closed
            // bracket_opened == 0 but that bracket isnt saved
            goto save_to_prototype;
        }

        // save everything if we have brackets opened
        if(bracket_opened)
            goto save_to_prototype;

        // ignore everything else that arent id tokens
        if(lexer->token != CLEX_id)
            break;

        if(!is_typedef && strcmp(lexer->string, "typedef") == 0) {
            is_typedef = 1;
            goto save_to_prototype;
        }

        for(unsigned i = 0; i < ARRAY_LEN(STORAGE_CLASS_SPECIFIERS); i++) {
            if(strcmp(lexer->string, STORAGE_CLASS_SPECIFIERS[i]) == 0) {
                printf("crepl: parser: storage-class specifier '%s' is not supported\n", lexer->string);
                sb_free(prototype);
                sb_free(prev_token_str);
                return 2;
            }
        }

        if(strcmp(lexer->string, "struct") == 0 || strcmp(lexer->string, "union") == 0) {
            unparsed_struct++;
            has_type_specifier = 1; // struct/union as a type
            goto save_to_prototype;
        }

        if(!has_type_specifier) {
            for(unsigned i = 0; i < types->count; i++) {
                if(strcmp(types->items[i], lexer->string) == 0) {
                    has_type_specifier = 1;
                    goto save_to_prototype;
                }
            }
        }

    save_to_prototype:
        if(lexer->token == CLEX_id) {
            if(last_token_is_an_id)
                sb_append(&prototype, ' ');
            sb_append_cstr(&prototype, lexer->string);
            if(!bracket_opened)
                id_count++;
            last_token_is_an_id = 1;
        } else {
            if(lexer->token == '{') {
                sb_append_cstr(&prototype, " {");
            } else if(lexer->token == '}') {
                sb_append_cstr(&prototype, "} ");
            } else if(lexer->token == ';') {
                sb_append_cstr(&prototype, "; ");
            } else if(lexer->token >= 0 && lexer->token < 256) {
                sb_append(&prototype, (char)lexer->token);
            } else {
                // just ignore
            }
            last_token_is_an_id = 0;
        }

        prev_token_str.count = 0;
        sb_append_cstr(&prev_token_str, lexer->string);
        prev_token = lexer->token;
    }

    if(id_count < 2 || !has_type_specifier) {
        sb_free(prev_token_str);
        sb_free(prototype);
        return 0;
    }

    if(prev_token != CLEX_id) {
        // the last token of the prototype isnt an id token
        // likely an declaration without declaring anything
        // so just pass it as an expression since it does
        // not change the state
        puts("crepl: parser: warning: a declaration which declares nothing.");
        sym->type = EXPRESSION;
        sb_free(prev_token_str);
        sb_free(prototype);
        return 3;
    }

    if(is_typedef) {
        // name of the type must be the last token
        // typedef'ed types cannot have multiple token so this works
        sb_append_cstr(&prototype, ";\n");
        sb_append_null(&prototype);
        sb_append_null(&prev_token_str);
        sym->name = prev_token_str.items;
        sym->addr = NULL;
        sym->decl = prototype.items;
        sym->type = TYPEDEF;
        return 1;
    }

    int is_variable = -1; // either a variable or a function
    if(lexer->token >= 0 && lexer->token < 256) {
        if(lexer->token == ';' || lexer->token == '=') {
            is_variable = 1;
        }
        if(lexer->token =='(') {
            is_variable = 0;
        }
    }

    if(is_variable == 0) {
        // current token is '('
        // find its matching close one and copy everying in between
        sb_append(&prototype, '(');
        unsigned paren_count = 1;
        // only loop while the current paren is not closed
        int is_prev_token_id = 0;
        while(paren_count > 0 && stb_c_lexer_get_token(lexer)) {
            if(lexer->token < 0 || lexer->token >= 256)
                goto add_to_func_param;
            if(lexer->token != '(' && lexer->token != ')')
                goto add_to_func_param;

            if(lexer->token == '(') {
                paren_count++;
            } else if(lexer->token == ')') {
                if(paren_count == 0) {
                    puts("crepl: parser: error: illegal closing parenthesis");
                    sb_free(prev_token_str);
                    sb_free(prototype);
                    return 3;
                }
                paren_count--;
            }

        add_to_func_param:
            if(lexer->token == CLEX_id) {
                if(is_prev_token_id)
                    sb_append(&prototype, ' ');
                sb_append_cstr(&prototype, lexer->string);
                id_count++;
                is_prev_token_id = 1;
            } else {
                // this also append illegal tokens
                // the compiler should catch these anyway
                if(lexer->token == ',') {
                    sb_append_cstr(&prototype, ", ");
                } else {
                    if(lexer->token >= 0 && lexer->token < 256)
                        sb_append(&prototype, lexer->token);
                }
                is_prev_token_id = 0;
            }
        }
        if(paren_count > 0) {
            puts("crepl: parser: error: statement has unclosed parenthesis");
            sb_free(prev_token_str);
            sb_free(prototype);
            return 3;
        }
    } else if(is_variable == 1) {
        // empty
    } else {
        puts("crepl: parser: error: cannot parse this statement");
        sb_free(prev_token_str);
        sb_free(prototype);
        return 3;
    }

    sb_append_cstr(&prototype, ";\n");
    sb_append_null(&prototype);

    String_Builder decl = {0};
    sb_append_cstr(&decl, "extern ");
    sb_append_buf(&decl, prototype.items, prototype.count);
    sb_free(prototype);

    // the final id token should be a symbolname
    sb_append_null(&prev_token_str);
    sym->name = prev_token_str.items;
    sym->addr = NULL;
    sym->decl = decl.items;
    sym->type = SYMBOL;

    return 1;
}

// return 1 if succeed
//        0 if error
//        2 if error and the compiler should identify it
int parse(String_View line, symbol_t* sym, types_t* types) {
    sym->name = NULL;
    sym->addr = NULL;
    sym->decl = NULL;
    sym->type = EXPRESSION;

    if(sv_trim_left(line).data[0] == '#') {
        String_Builder sb = {0};
        sb_append_sv(&sb, line);
        sb_append(&sb, '\n');
        sb_append_null(&sb);
        sym->name = NULL;
        sym->addr = NULL;
        sym->decl = sb.items;
        sym->type = MACRO;
        return 1;
    }

    // set up the lexer
    static char string_store[1024];
    stb_lexer lexer;
    stb_c_lexer_init(&lexer, line.data, NULL, string_store, ARRAY_LEN(string_store));

    int symbol_res = parse_symbols(sym, &lexer, types);
    if(symbol_res == 1) return 1;
    if(symbol_res == 2) return 0;
    if(symbol_res == 3) return 2;

    // treast the rest as expression
    sym->name = NULL;
    sym->addr = NULL;
    sym->decl = NULL;
    sym->type = EXPRESSION;
    return 1;
}

// return a string builder, not null-terminated
String_Builder build_prefix(symbols_t* syms, const char* ignored_symbol) {
    String_Builder prefix = {0};

    for(unsigned i = 0; i < syms->count; i++) {
        // symbols
        if(syms->items[i].type == SYMBOL) {
            if(ignored_symbol && strcmp(ignored_symbol, syms->items[i].name) == 0)
                continue;
            sb_append_cstr(&prefix, syms->items[i].decl);
        }
        // macros, structs
        if(syms->items[i].type == MACRO || syms->items[i].type == TYPEDEF) {
            sb_append_cstr(&prefix, syms->items[i].decl);
        }
    }

    // set the compiler error line number
    // so that it will not count the prefixes we added
    sb_append_cstr(&prefix, "\n#line 1 \"crepl: \"\n");
    return prefix;
}

// return -1 if no builtin called
//        0 if succeed
//        1 if requested exited
int process_builtin(String_View line, symbols_t* syms, types_t* types) {
    String_View sv = sv_trim(line);

    if(sv_eq(sv, sv_from_cstr("#exit"))) {
        return 1;
    } else if(sv_eq(sv, sv_from_cstr("#symbols"))) {
        for(unsigned i = 0; i < syms->count; i++) {
            if(syms->items[i].type == SYMBOL) {
                printf("%s", syms->items[i].decl);
            }
        }
        return 0;
    } else if(sv_eq(sv, sv_from_cstr("#typedefs"))) {
        for(unsigned i = 0; i < syms->count ; i++) {
            if(syms->items[i].type == TYPEDEF) {
                printf("%s", syms->items[i].decl);
            }
        }
        return 0;
    } else if(sv_eq(sv, sv_from_cstr("#prefixes"))) {
        String_Builder prefix = build_prefix(syms, NULL);
        sb_append_null(&prefix);
        printf("%s", prefix.items);
        sb_free(prefix);
        return 0;
    } else if(sv_eq(sv, sv_from_cstr("#types"))) {
        for(unsigned i = 0; i < types->count; i++) {
            printf("%s ", types->items[i]);
        }
        putchar('\n');
        return 0;
    }

    // TODO: implement #symdel to delete defined symbols

    return -1;
}

// return 0 if success
//        1 if exit requested
//        2 if current repl failed
//        3 if cannot create new state
// TODO: pass return value to main()
int repl(symbols_t* syms, types_t* types) {
    if(isatty(STDIN_FILENO))
        fputs(">>> ", stdout);

    String_Builder line = input();
    if(!line.items)
        return 1;

    String_View sv = sv_trim(sb_to_sv(line));
    if(sv.count > 0) sv.count--; // remove the null char at the end
    if(sv.count == 0) {
        sb_free(line);
        return 0;
    }

    int builtin_ret = process_builtin(sv, syms, types);
    if(builtin_ret >= 0) {
        sb_free(line);
        return builtin_ret;
    }

    symbol_t new_sym = {0};

    int parse_res = parse(sv, &new_sym, types);
    if(parse_res == 0) {
        sb_free(line);
        return 2;
    } else if(parse_res == 2) {
        // meaning new_sym contain invalid values
        // because the parser failed to decode the statement
        // treats it as expression because it does not save anything
        // to the state
        new_sym.type = EXPRESSION;
    }

    const char* ignored_symbol = NULL;

    // replace type def if this is a redefinition
    if(new_sym.type == SYMBOL) {
        for(unsigned i = 0; i < syms->count; i++) {
            if(syms->items[i].type != SYMBOL)
                continue;
             if(strcmp(new_sym.name, syms->items[i].name) == 0) {
                ignored_symbol = new_sym.name;
            }
        }
    }

    String_Builder program = build_prefix(syms, ignored_symbol);

    // append out new code
    if(new_sym.type == EXPRESSION) {
        // wrap expression in a function and call it later
        sb_append_cstr(&program, "int __crepl_expr_(){");
        sb_append_sv(&program, sv);
        sb_append_cstr(&program, "\n;}");
    } else {
        sb_append_sv(&program, sv);
    }

    sb_free(line);

    // init
    TCCState* state = tcc_new();
    new_sym.state = state;
    if(!state) {
        puts("crepl: error: failed to create new tcc state");
        clear_symbol(&new_sym);
        sb_free(program);
        return 3;
    }

    tcc_set_error_func(state, NULL, error_func);
    tcc_set_output_type(state, TCC_OUTPUT_MEMORY);

    // -nostdlib prevents tcc to search for its own libtcc1.a
    // since we want the repl to be standalone, enabling this flag
    // help us add our own libtcc1.a dynamically
    tcc_set_options(state, "-nostdlib");

    // set search path for tcc headers
    // TODO: embed those as binary blobs and extract them at runtime
    const char* sysinclude = tcc_sysinclude_path();
    tcc_add_sysinclude_path(state, sysinclude);
    free((void*)sysinclude);

    // add saved symbols
    for(unsigned i = 0; i < syms->count; i++) {
        if(syms->items[i].type != SYMBOL)
            continue;
        if(ignored_symbol && strcmp(ignored_symbol, syms->items[i].name) == 0)
            continue;
        tcc_add_symbol(state, syms->items[i].name, syms->items[i].addr);
    }

    // now compile
    sb_append_null(&program);
    if(tcc_compile_string(state, program.items) == -1) {
        // our error func already print the error message
        clear_symbol(&new_sym);
        sb_free(program);
        return 2;
    }
    sb_free(program);

    // add the archive after the program is compiled
    // because a static archive only pulls in members that resolve an undefined symbol.
    // TODO: include libtcc1.a as a binary blob and extract it at runtime
    const char* libtcc1a = libtcc1_archive_path();
    if(tcc_add_file(state, libtcc1a) < 0) {
        printf("crepl: error: failed to load %s\n", libtcc1a);
        clear_symbol(&new_sym);
        free((void*)libtcc1a);
        return 3;
    }
    if(tcc_add_library(state, "c") < 0) {
        puts("crepl: error: failed to load libc");
        clear_symbol(&new_sym);
        free((void*)libtcc1a);
        return 3;
    }
    free((void*)libtcc1a);

    switch(new_sym.type) {
        case SYMBOL:
            if(tcc_relocate(state)) {
                puts("crepl: error: failed to relocate compiled code. idk");
                clear_symbol(&new_sym);
                return 2;
            }
            new_sym.addr = tcc_get_symbol(state, new_sym.name);
            if(!find_and_replace_symbol(syms, types, new_sym))
                da_append(syms, new_sym);
            break;

        case EXPRESSION:
            if(tcc_relocate(state)) {
                puts("crepl: error: failed to relocate compiled code. idk");
                tcc_delete(state);
                return 2;
            }

            int (*fn)(void) = tcc_get_symbol(state, "__crepl_expr_");

            if(fn) {
                fn();
                clear_symbol(&new_sym);
            } else {
                puts("crepl: error: failed to eval expression. idk");
                clear_symbol(&new_sym);
                return 2;
            }
            break;

        case TYPEDEF:
            tcc_delete(state);
            new_sym.state = NULL;
            if(!find_and_replace_symbol(syms, types, new_sym))
                da_append(syms, new_sym);
            if(add_type(types, new_sym.name) == 2) {
                puts("crepl: error: failed to add the new type to current state. out of memory.");
                return 2;
            }
            break;

        case MACRO:
            tcc_delete(state);
            new_sym.state = NULL;
            da_append(syms, new_sym);
            break;

        default:
            puts("crepl: warning: not implemented.");
            clear_symbol(&new_sym);
            return 2;
    }

    return 0;
}

int main() {
    setbuf(stdout, NULL);

    symbols_t syms = {0};

    types_t types = {0};
    add_type(&types, "_Bool");
    add_type(&types, "void");
    add_type(&types, "bool");
    add_type(&types, "char");
    add_type(&types, "signed");
    add_type(&types, "unsigned");
    add_type(&types, "short");
    add_type(&types, "int");
    add_type(&types, "long");
    add_type(&types, "float");
    add_type(&types, "double");

    int ret;
    for(;;) {
        ret = repl(&syms, &types);
        if(ret == 0 || ret == 2) continue;
        if(ret == 1) {
            ret = 0;
            break;
        }
        break;
    }

    for(unsigned i = 0; i < syms.count; i++) {
        clear_symbol(syms.items + i);
    }
    da_free(syms);

    for(unsigned i = 0; i < types.count; i++) {
        free((void*)types.items[i]);
    }
    da_free(types);

    return ret;
}
