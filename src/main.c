#include <libtcc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>

#define MAXSTATE 512
#define MAXSYMBOL 1024
#define BUFFERSIZE 1024

TCCState* states[MAXSTATE];
unsigned state_count = 0;

typedef struct {
    const char* name;
    const void* addr;
    char* decl;
    int type;
} symbol_t;
symbol_t syms[MAXSYMBOL];
unsigned symcount = 0;

enum LINETYPE {
    VARIABLE,
    FUNCTION,
    EXPRESSION,
    MACRO,
    STRUCT,
};

char line_buffer[BUFFERSIZE];
char* program;

void error_func(void* error_opaque, const char* msg) {
    (void)error_opaque;

    puts(msg);
}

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

char* input() {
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
            if(line_len < BUFFERSIZE) {
                line_buffer[line_len++] = chr;
            }

            if(chr == '(' || chr == '[' || chr == '{') {
                bracket_opended++;
            } else if(chr == ')' || chr == ']' || chr == '}') {
                bracket_opended--;
            }
        }
    }

    return trim_white_space(line_buffer);
}

// return 0 if success
//        1 if exit requested
//        2 if current repl failed
//        3 if cannot create new state
int repl() {
    if(isatty(STDIN_FILENO)) {
        fputs(">>> ", stdout);
        fflush(stdout);
    }

    char* line = input();
    if(!line) {
        return 1;
    }
    if(line[0] == 0) {
        return 0;
    }

    if(strcmp(line, "#exit") == 0) {
        return 1;
    } else if(strcmp(line, "#vars") == 0) {
        for(unsigned i = 0; i < symcount; i++) {
            if(syms[i].type == VARIABLE) {
                printf("%s\n", syms[i].decl);
            }
        }
        return 0;
    } else if(strcmp(line, "#funcs") == 0) {
        for(unsigned i = 0; i < symcount; i++) {
            if(syms[i].type == FUNCTION) {
                printf("%s\n", syms[i].decl);
            }
        }
        return 0;
    } else if(strcmp(line, "#structs") == 0) {
        for(unsigned i = 0; i < symcount; i++) {
            if(syms[i].type == STRUCT) {
                printf("%s\n", syms[i].decl);
            }
        }
        return 0;
    }

    symbol_t* sym = syms + symcount;
    parse(line, sym);

    // check if this symbol is already existed

    // init
    TCCState* state = tcc_new();
    if(!state) {
        puts("crepl: error: failed to create new tcc state");
        return 3;
    }

    tcc_set_error_func(state, NULL, error_func);
    tcc_set_output_type(state, TCC_OUTPUT_MEMORY);

    char* program_ptr = program;

    // make the program prefix
    for(unsigned i = 0; i < symcount; i++) {
        // symbols
        if(syms[i].type == VARIABLE || syms[i].type == FUNCTION) {
            tcc_add_symbol(state, syms[i].name, syms[i].addr);
            strcpy(program_ptr, syms[i].decl);
            program_ptr += strlen(syms[i].decl);
        }
        // macros, structs
        if(syms[i].type == MACRO || syms[i].type == STRUCT) {
            strcpy(program_ptr, syms[i].decl);
            program_ptr += strlen(syms[i].decl);
        }
    }

    // wrap expression in a function then call it
    const char* body = line;
    char wrapped[BUFFERSIZE];
    if(sym->type == EXPRESSION) {
        snprintf(wrapped, sizeof wrapped, "int __crepl_expr_wrapper(){%s}", line);
        body = wrapped;
    }

    // set the compiler error line number
    strcpy(program_ptr, "\n#line 1 \"crepl: \"\n");
    program_ptr += strlen(program_ptr);

    // now the full program is
    strcpy(program_ptr, body);
    if(tcc_compile_string(state, program) == -1) {
        // our error func already print the error message
        goto tcc_repl_error;
    }

    switch(sym->type) {
        case VARIABLE:
        case FUNCTION:
            if(tcc_relocate(state)) {
                puts("crepl: error: failed to relocate compiled code. idk");
                goto tcc_repl_error;
            }
            symcount++;
            sym->addr = tcc_get_symbol(state, sym->name);
            // save state
            states[state_count++] = state;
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
            symcount++;
            tcc_delete(state);
            break;

        case MACRO:
            tcc_delete(state);
            break;

        default:
            if(sym->decl) free(sym->decl);
            puts("crepl: warning: not implemented.");
            goto tcc_repl_error;
    }

    return 0;

tcc_repl_error:
    tcc_delete(state);
    return 2;
}

int main() {
    program = malloc(4096);

    int ret;
    for(;;) {
        ret = repl();
        if(ret == 0 || ret == 2) continue;
        if(ret == 1) {
            ret = 0;
            break;
        }
        break;
    }

    for(unsigned i = 0; i < state_count; i++) {
        tcc_delete(states[i]);
    }

    free(program);

    return ret;
}
