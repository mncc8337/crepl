#include <libtcc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>

#define NOB_STRIP_PREFIX
#include <nob.h>

typedef struct {
    TCCState** items;
    unsigned count;
    unsigned capacity;
} TCCStates_t;

typedef struct {
    const char* name;
    const void* addr;
    char* decl;
    int type;
} symbol_t;
typedef struct {
    symbol_t* items;
    unsigned count;
    unsigned capacity;
} symbols_t;

enum LINETYPE {
    VARIABLE,
    FUNCTION,
    EXPRESSION,
    MACRO,
    STRUCT,
};

void error_func(void* error_opaque, const char* msg) {
    (void)error_opaque;

    puts(msg);
}

// not going to refactor this since i have planned to replace this with a real lexer
void parse(const char* line, symbol_t* sym) {
    // treats everything as expression by default
    sym->name = NULL;
    sym->addr = NULL; // filled in after relocation
    sym->decl = NULL;
    sym->type = EXPRESSION;

    const char *eq     = strchr(line, '=');
    const char *sharp  = strchr(line, '#');
    const char *pareno = strchr(line, '(');
    const char *braceo = strchr(line, '{');

    if(sharp) {
        // macro: replay the whole line in every compilation
        size_t len = strlen(line);
        char* decl = malloc(len + 2);
        if(decl) {
            strncpy(decl, line, len);
            decl[len] = '\n';
            decl[len + 1] = 0;
            sym->decl = decl;
            sym->type = MACRO;
        }
        return;
    }

    if(eq && (!pareno || eq < pareno) && (!braceo || eq < braceo)) {
        // variable: name is the identifier just before '='
        const char* end = eq;
        while(end > line && isspace((unsigned char)end[-1])) end--;

        // skip array suffixes, e.g. "int a[3] = ..."
        while(end > line && end[-1] == ']') {
            int depth = 0;
            do {
                char c = *--end;
                if(c == ']') depth++;
                else if(c == '[') depth--;
            } while(end > line && depth > 0);
            while(end > line && isspace((unsigned char)end[-1])) end--;
        }

        const char* start = end;
        while(start > line && (isalnum((unsigned char)start[-1]) || start[-1] == '_')) start--;
        if(start == end) return;

        char* name = malloc((size_t)(end - start) + 1);
        if(!name) return;
        memcpy(name, start, (size_t)(end - start));
        name[end - start] = '\0';

        // declaration: "int a = 5;" -> "extern int a;"
        const char* prefix = line;
        if(strncmp(prefix, "static ", 7) == 0) prefix += 7;
        int add_extern = strncmp(prefix, "extern ", 7) != 0;
        size_t plen = (size_t)(eq - prefix);
        while(plen > 0 && isspace((unsigned char)prefix[plen - 1])) plen--;

        char* decl = malloc(plen + 16);
        if(!decl) { free(name); return; }
        snprintf(decl, plen + 16, "%s%.*s;", add_extern ? "extern " : "", (int)plen, prefix);

        sym->name = name;
        sym->decl = decl;
        sym->type = VARIABLE;
        return;

        // NOTE:
        // onliner declaration int a, b = 5; will not work
        // because im not willing to write a lexer, no
    }

    // struct/enum/typedef lines have no '=' and must be checked before functions
    if(
        !strncmp(line, "struct ", 7)
        || !strncmp(line, "union ", 6)
        || !strncmp(line, "enum ", 5)
        || !strncmp(line, "typedef ", 8)
    ) {
        char* decl = malloc(strlen(line) + 1);
        if(decl) {
            strcpy(decl, line);
            sym->decl = decl;
            sym->type = STRUCT;
        }
        return;
    }

    if(braceo && pareno) {
        // function: name is the identifier just before '('
        const char* end = pareno;
        while(end > line && isspace((unsigned char)end[-1])) end--;
        const char* start = end;
        while(start > line && (isalnum((unsigned char)start[-1]) || start[-1] == '_')) start--;
        if(start == end) return;

        // prototype ends at the last ')' before the body
        const char* parenc = NULL;
        for(const char* p = braceo; p > line; --p) {
            if(*p == ')') { parenc = p; break; }
        }
        if(!parenc) return;

        char* name = malloc((size_t)(end - start) + 1);
        if(!name) return;
        memcpy(name, start, (size_t)(end - start));
        name[end - start] = '\0';

        // "int f(int x) { ... }" -> "extern int f(int x);"
        const char* prefix = line;
        if(strncmp(prefix, "static ", 7) == 0) prefix += 7;
        int add_extern = strncmp(prefix, "extern ", 7) != 0;
        size_t plen = (size_t)(parenc - prefix + 1);

        char* decl = malloc(plen + 16);
        if(!decl) { free(name); return; }
        snprintf(decl, plen + 16, "%s%.*s;", add_extern ? "extern " : "", (int)plen, prefix);

        sym->name = name;
        sym->decl = decl;
        sym->type = FUNCTION;
        return;
    }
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
        char chr = getchar();
        if(chr == EOF)
            return NULL;

        if(chr == '\n') {
            if(bracket_opended == 0) {
                // only stop if all brackets are closed and we just ended a C line
                // i know it also accept (} or sth like that but it is invalid syntaxs anyway
                if(line_len >= max_line_len) {
                    max_line_len += max_line_len - line_len + 1;
                    line_buffer = realloc(line_buffer, max_line_len);
                    if(!line_buffer) {
                        puts("crepl: error: not enough memory to store inputs");
                        return NULL;
                    }
                    *ptr_to_free = line_buffer;
                }
                line_buffer[line_len] = 0;
                break;
            } else {
                // ignore, they are just for human readability anyway
            }
        } else if(chr == '\b') {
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
                    return NULL;
                }
                *ptr_to_free = line_buffer;
            }
            line_buffer[line_len++] = chr;

            if(chr == '(' || chr == '[' || chr == '{') {
                bracket_opended++;
            } else if(chr == ')' || chr == ']' || chr == '}') {
                bracket_opended--;
            }
        }
    }

    return trim_white_space(line_buffer);
}

char* build_prefix(symbols_t* syms, unsigned max_size) {
    char* prefix = malloc(max_size);
    if(!prefix) {
        puts("crepl: error: not enough memory to build the program");
        return NULL;
    }
    // mark the first element NULL
    // so it is a valid 0-len ccstring
    prefix[0] = 0;

    for(unsigned i = 0; i < syms->count; i++) {
        // symbols
        if(syms->items[i].type == VARIABLE || syms->items[i].type == FUNCTION) {
            strcat(prefix, syms->items[i].decl);
        }
        // macros, structs
        if(syms->items[i].type == MACRO || syms->items[i].type == STRUCT) {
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
//        1 if requested exite
int process_builtin(const char* line, symbols_t* syms) {
    if(strcmp(line, "#exit") == 0) {
        return 1;
    } else if(strcmp(line, "#vars") == 0) {
        for(unsigned i = 0; i < syms->count; i++) {
            if(syms->items[i].type == VARIABLE) {
                printf("%s\n", syms->items[i].decl);
            }
        }
        return 0;
    } else if(strcmp(line, "#funcs") == 0) {
        for(unsigned i = 0; i < syms->count; i++) {
            if(syms->items[i].type == FUNCTION) {
                printf("%s\n", syms->items[i].decl);
            }
        }
        return 0;
    } else if(strcmp(line, "#structs") == 0) {
        for(unsigned i = 0; i < syms->count ; i++) {
            if(syms->items[i].type == STRUCT) {
                printf("%s\n", syms->items[i].decl);
            }
        }
        return 0;
    } else if(strcmp(line, "#prefixe") == 0) {
        char* pref = build_prefix(syms, 4096);
        if(!pref)  {
            puts("not enough memory to build the prefix");
            return 2;
        }
        printf("%s", pref);
        return 0;
    }

    return -1;
}

// return 0 if success
//        1 if exit requested
//        2 if current repl failed
//        3 if cannot create new state
// TODO: pass return value to main()
int repl(TCCStates_t* states, symbols_t* syms) {
    if(isatty(STDIN_FILENO)) {
        fputs(">>> ", stdout);
    }

    const char* line_ptr;
    const char* line = input(&line_ptr);
    if(!line) {
        return 1;
    }
    if(line[0] == 0) {
        return 0;
    }

    int builtin = process_builtin(line, syms);
    if(builtin >= 0) return builtin;

    symbol_t new_sym;
    parse(line, &new_sym);

    // TODO:
    // check if this symbol is already existed and replace it

    // init
    TCCState* state = tcc_new();
    if(!state) {
        puts("crepl: error: failed to create new tcc state");
        return 3;
    }

    tcc_set_error_func(state, NULL, error_func);
    tcc_set_output_type(state, TCC_OUTPUT_MEMORY);

    char* program = build_prefix(syms, 4096);
    if(!program) {
        // that func has already yelled the error
        goto tcc_repl_error;
    }

    // append out new code
    if(new_sym.type == EXPRESSION) {
        // wrap expression in a function and call it later
        strcat(program, "int __crepl_expr_wrapper(){");
        strcat(program, line);
        strcat(program, ";}");
    } else {
        strcat(program, line);
    }

    free((void*)line_ptr);

    // add saved symbols
    for(unsigned i = 0; i < syms->count; i++) {
        if(syms->items[i].type == VARIABLE || syms->items[i].type == FUNCTION) {
            tcc_add_symbol(state, syms->items[i].name, syms->items[i].addr);
        }
    }

    // now compile
    if(tcc_compile_string(state, program) == -1) {
        free(program);
        // our error func already print the error message
        goto tcc_repl_error;
    }

    free(program);

    switch(new_sym.type) {
        case VARIABLE:
        case FUNCTION:
            if(tcc_relocate(state)) {
                puts("crepl: error: failed to relocate compiled code. idk");
                goto tcc_repl_error;
            }
            new_sym.addr = tcc_get_symbol(state, new_sym.name);
            da_append(syms, new_sym);
            da_append(states, state);
            break;

        case EXPRESSION:
            if(tcc_relocate(state)) {
                puts("crepl: error: failed to relocate compiled code. idk");
                goto tcc_repl_error;
            }
            int (*fn)(void) = tcc_get_symbol(state, "__crepl_expr_wrapper");
            if(fn) {
                fn();
            } else {
                puts("crepl: error: failed to eval expression. idk");
                goto tcc_repl_error;
            }
            tcc_delete(state);
            break;

        case STRUCT:
            da_append(syms, new_sym);
            tcc_delete(state);
            break;

        case MACRO:
            tcc_delete(state);
            break;

        default:
            if(new_sym.decl) free(new_sym.decl);
            puts("crepl: warning: not implemented.");
            goto tcc_repl_error;
    }

    return 0;

tcc_repl_error:
    tcc_delete(state);
    return 2;
}

int main() {
    setbuf(stdout, NULL);

    TCCStates_t states = {0};
    symbols_t syms = {0};

    int ret;
    for(;;) {
        ret = repl(&states, &syms);
        if(ret == 0 || ret == 2) continue;
        if(ret == 1) {
            ret = 0;
            break;
        }
        break;
    }

    for(unsigned i = 0; i < states.count; i++) {
        tcc_delete(states.items[i]);
    }

    return ret;
}
