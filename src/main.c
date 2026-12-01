#include <libtcc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>

#define NOB_STRIP_PREFIX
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

#define PREFIX_BUFLEN 4096

typedef struct {
    const char* name;
    const void* addr;
    char* decl;
    int type;
    TCCState* state;
} symbol_t;

typedef struct {
    symbol_t* items;
    unsigned count;
    unsigned capacity;
} symbols_t;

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

typedef struct {
    const char** items;
    unsigned count;
    unsigned capacity;
} types_t;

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

// Source - https://stackoverflow.com/a/122721
// Posted by Adam Rosenfield, modified by community. See post 'Timeline' for change history
// Retrieved 2026-11-29, License - CC BY-SA 4.0
char *trim_white_space(char *str) {
    char *end;

    // trim leading space
    while(isspace((unsigned char)*str)) str++;

    if(*str == 0)
        return str;

    // trim trailing space
    end = str + strlen(str) - 1;
    while(end > str && isspace((unsigned char)*end)) end--;

    // write new null terminator character
    end[1] = '\0';

    return str;
}

// FIXME: determine end condition via a lexer
const char* input(const char** ptr_to_free) {
    unsigned max_line_len = 128;
    char* line_buffer = malloc(max_line_len);
    if(!line_buffer) {
        puts("crepl: error: not enough memory to store inputs");
        return NULL;
    }
    *ptr_to_free = line_buffer;

    unsigned line_len = 0;
    int bracket_opended = 0;

    for(;;) {
        int chr = getchar();
        if(chr == EOF) {
            free((void*) line_buffer);
            return NULL;
        }

        if(chr == '\n' && bracket_opended == 0) {
            // only stop if all brackets are closed and we just ended a C line
            // i know it also accept (} or sth like that but it is invalid syntaxs anyway
            if(line_len >= max_line_len) {
                max_line_len += max_line_len - line_len + 1;
                line_buffer = realloc(line_buffer, max_line_len);
                if(!line_buffer) {
                    puts("crepl: error: not enough memory to store inputs");
                    *ptr_to_free = NULL;
                    return NULL;
                }
                *ptr_to_free = line_buffer;
            }
            line_buffer[line_len] = 0;
            break;
        }

        if(chr == '\b') {
            if(line_len > 0) {
                line_len--;
            }
        } else {
            // add to the buffer
            if(line_len >= max_line_len) {
                max_line_len += max_line_len / 2;
                line_buffer = realloc(line_buffer, max_line_len);
                if(!line_buffer) {
                    puts("crepl: error: not enough memory to store inputs");
                    *ptr_to_free = NULL;
                    return NULL;
                }
                *ptr_to_free = line_buffer;
            }
            line_buffer[line_len++] = chr;

            if(chr == '(' || chr == '[' || chr == '{') {
                bracket_opended++;
            } else if(chr == ')' || chr == ']' || chr == '}') {
                if(bracket_opended > 0) bracket_opended--;
            }
        }
    }

    return trim_white_space(line_buffer);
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
    static char prototype[1024]; prototype[0] = 0;
    static char prev_token_str[256]; prev_token_str[0] = 0;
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
                strcat(prototype, " ");
            strcat(prototype, lexer->string);
            if(!bracket_opened)
                id_count++;
            last_token_is_an_id = 1;
        } else {
            if(lexer->token == '{') {
                strcat(prototype, " {");
            } else if(lexer->token == '}') {
                strcat(prototype, "} ");
            } else if(lexer->token == ';') {
                strcat(prototype, "; ");
            } else {
                char chr[2];
                chr[0] = lexer->token;
                chr[1] = 0;
                strcat(prototype, chr);
            }
            last_token_is_an_id = 0;
        }

        strncpy(prev_token_str, lexer->string, ARRAY_LEN(prev_token_str));
        prev_token = lexer->token;
    }

    if(id_count < 2 || !has_type_specifier)
        return 0;

    if(prev_token != CLEX_id) {
        // the last token of the prototype isnt an id token
        // likely an declaration without declaring anything
        // so just pass it as an expression since it does
        // not change the state
        puts("crepl: parser: warning: a declaration which declares nothing.");
        sym->type = EXPRESSION;
        return 3;
    }

    if(is_typedef) {
        // name of the type must be the last token
        // typedef'ed types cannot have multiple token so this works
        strcat(prototype, ";\n");

        sym->name = strdup(prev_token_str);
        sym->addr = NULL;
        sym->decl = strdup(prototype);
        sym->type = TYPEDEF;

        if(!sym->decl || !sym->name) {
            puts("crepl: parser: error: not enough memory to parse this statement");
            return 2;
        }
        return 1;
    }

    // the final id token should be a symbolname
    const char* symbolname = strdup(prev_token_str);
    if(!symbolname) {
        puts("crepl: parser: error: not enough memory to parse this statement");
        return 2;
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
        strcat(prototype, "(");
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
                    free((void*)symbolname);
                    return 3;
                }
                paren_count--;
            }

        add_to_func_param:
            if(lexer->token == CLEX_id) {
                if(is_prev_token_id)
                    strcat(prototype, " ");
                strcat(prototype, lexer->string);
                id_count++;
                is_prev_token_id = 1;
            } else {
                // this also append illegal tokens
                // the compiler should catch these anyway
                if(lexer->token == ',') {
                    strcat(prototype, ", ");
                } else {
                    char chr[2];
                    chr[0] = lexer->token;
                    chr[1] = 0;
                    strcat(prototype, chr);
                }
                is_prev_token_id = 0;
            }
        }
        if(paren_count > 0) {
            puts("crepl: parser: error: statement has unclosed parenthesis");
            free((void*)symbolname);
            return 3;
        }
    } else if(is_variable == 1) {
        // empty
    } else {
        puts("crepl: parser: error: cannot parse this statement");
        free((void*)symbolname);
        return 3;
    }

    strcat(prototype, ";\n");

    // build the header declaration
    char* decl;
    const char* extern_str = "extern ";
    decl = malloc(strlen(prototype) + strlen(extern_str) + 1);
    if(!decl) {
        puts("crepl: parser: error: not enough memory to parse this statement");
        free((void*)symbolname);
        return 2;
    }
    decl[0] = 0;
    strcat(decl, extern_str);
    strcat(decl, prototype);

    sym->name = symbolname;
    sym->addr = NULL;
    sym->decl = decl;
    sym->type = SYMBOL;

    return 1;
}

// return 1 if succeed
//        0 if error
//        2 if error and the compiler should identify it
int parse(const char* line, symbol_t* sym, types_t* types) {
    sym->name = NULL;
    sym->addr = NULL;
    sym->decl = NULL;
    sym->type = EXPRESSION;

    // FIXME: weak condition
    if(line[0] == '#') {
        sym->decl = malloc(strlen(line) + 2);
        if(!sym->decl) {
            puts("crepl: parser: error: not enough memory to parse this statement.");
            return 0;
        }
        sym->decl[0] = 0;
        sprintf(sym->decl, "%s\n", line);
        sym->name = NULL;
        sym->addr = NULL;
        sym->type = MACRO;
        return 1;
    }

    // set up the lexer
    static char string_store[1024];
    stb_lexer lexer;
    stb_c_lexer_init(&lexer, line, NULL, string_store, 1024);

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

char* build_prefix(symbols_t* syms, const char* ignored_symbol) {
    static char prefix[PREFIX_BUFLEN];

    // mark the first element NULL
    // so it is a valid 0-len cstring
    prefix[0] = 0;

    for(unsigned i = 0; i < syms->count; i++) {
        // symbols
        if(syms->items[i].type == SYMBOL) {
            if(ignored_symbol && strcmp(ignored_symbol, syms->items[i].name) == 0)
                continue;
            strcat(prefix, syms->items[i].decl);
        }
        // macros, structs
        if(syms->items[i].type == MACRO || syms->items[i].type == TYPEDEF) {
            strcat(prefix, syms->items[i].decl);
        }
    }

    // set the compiler error line number
    // so that it will not count the prefixes we added
    strcat(prefix, "\n#line 1 \"crepl: \"\n");

    return prefix;
}

// return -1 if no builtin called
//        0 if succeed
//        1 if requested exited
int process_builtin(const char* line, symbols_t* syms, types_t* types) {
    if(strcmp(line, "#exit") == 0) {
        return 1;
    } else if(strcmp(line, "#symbols") == 0) {
        for(unsigned i = 0; i < syms->count; i++) {
            if(syms->items[i].type == SYMBOL) {
                printf("%s", syms->items[i].decl);
            }
        }
        return 0;
    } else if(strcmp(line, "#typedefs") == 0) {
        for(unsigned i = 0; i < syms->count ; i++) {
            if(syms->items[i].type == TYPEDEF) {
                printf("%s", syms->items[i].decl);
            }
        }
        return 0;
    } else if(strcmp(line, "#prefixes") == 0) {
        char* pref = build_prefix(syms, NULL);
        if(!pref)  {
            puts("crepl: builtin: error: not enough memory to build the prefix");
            return 2;
        }
        printf("%s", pref);
        return 0;
    } else if(strcmp(line, "#types") == 0) {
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

    const char* line_ptr;
    const char* line = input(&line_ptr);
    if(!line)
        return 1;

    if(line[0] == 0) {
        free((void*)line_ptr);
        return 0;
    }

    int builtin_ret = process_builtin(line, syms, types);
    if(builtin_ret >= 0) {
        free((void*)line_ptr);
        return builtin_ret;
    }

    symbol_t new_sym = {0};
    int parse_res = parse(line, &new_sym, types);
    if(parse_res == 0) {
        free((void*)line_ptr);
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

    char* program = build_prefix(syms, ignored_symbol);
    if(!program) {
        // that func has already yelled the error
        free((void*)line_ptr);
        clear_symbol(&new_sym);
        return 2;
    }

    // append out new code
    if(new_sym.type == EXPRESSION) {
        // wrap expression in a function and call it later
        strcat(program, "int __crepl_expr_(){");
        strcat(program, line);
        strcat(program, "\n;}");
    } else {
        strcat(program, line);
    }

    free((void*)line_ptr);

    // init
    TCCState* state = tcc_new();
    new_sym.state = state;
    if(!state) {
        puts("crepl: error: failed to create new tcc state");
        clear_symbol(&new_sym);
        return 3;
    }

    tcc_set_error_func(state, NULL, error_func);
    tcc_set_output_type(state, TCC_OUTPUT_MEMORY);

    // TODO: implement foreigh function interface so we can use the #include macro
    // tcc_set_options(state, "-nostdlib");

    // add saved symbols
    for(unsigned i = 0; i < syms->count; i++) {
        if(syms->items[i].type != SYMBOL)
            continue;
        if(ignored_symbol && strcmp(ignored_symbol, syms->items[i].name) == 0)
            continue;
        tcc_add_symbol(state, syms->items[i].name, syms->items[i].addr);
    }

    // now compile
    if(tcc_compile_string(state, program) == -1) {
        // our error func already print the error message
        clear_symbol(&new_sym);
        return 2;
    }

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
