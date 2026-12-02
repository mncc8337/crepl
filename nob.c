#define NOB_IMPLEMENTATION
#include "include/nob.h"

#define BUILD_FOLDER   "build/"
#define SRC_FOLDER     "src/"
#define LIB_FOLDER     "lib/"
#define INC_FOLDER     "include/"
#define TCC_FOLDER     SRC_FOLDER "tcc/"
#define TCC_INC_FOLDER "tcc_include/"
#define TCC_LIB_FOLDER TCC_FOLDER "lib/"
#define LIBTCC_OBJ     BUILD_FOLDER "libtcc.o"
#define LIBTCC1_FOLDER BUILD_FOLDER "libtcc1/"
#define LIBTCC1_A      BUILD_FOLDER "libtcc1.a"
#define APP            "crepl"

static bool build_libtcc(void) {
    Nob_Cmd cmd = {0};
    nob_cmd_append(
        &cmd,
        "cc",
        "-g",
        "-DONE_SOURCE=1",
        "-DCONFIG_TCC_PREDEFS=1",
        "-I" TCC_FOLDER,
        "-I" TCC_INC_FOLDER,
        "-I" INC_FOLDER,
        "-c",
        TCC_FOLDER "libtcc.c",
        "-o",
        LIBTCC_OBJ,
    );
    return nob_cmd_run(&cmd);
}

static bool build_libtcc1(void) {
    if(!nob_mkdir_if_not_exists(LIBTCC1_FOLDER)) return false;

    static const struct {
        const char *src;
        const char *obj;
    } files[] = {
        { TCC_LIB_FOLDER "libtcc1.c",   LIBTCC1_FOLDER "libtcc1.o"   },
        { TCC_LIB_FOLDER "stdatomic.c", LIBTCC1_FOLDER "stdatomic.o" },
        { TCC_LIB_FOLDER "atomic.S",    LIBTCC1_FOLDER "atomic.o"    },
        { TCC_LIB_FOLDER "builtin.c",   LIBTCC1_FOLDER "builtin.o"   },
        { TCC_LIB_FOLDER "alloca.S",    LIBTCC1_FOLDER "alloca.o"    },
        { TCC_LIB_FOLDER "alloca-bt.S", LIBTCC1_FOLDER "alloca-bt.o" },
        { TCC_LIB_FOLDER "tcov.c",      LIBTCC1_FOLDER "tcov.o"      },
        { TCC_LIB_FOLDER "va_list.c",   LIBTCC1_FOLDER "va_list.o"   },
        { TCC_LIB_FOLDER "dsohandle.c", LIBTCC1_FOLDER "dsohandle.o" },
    };

    for(size_t i = 0; i < NOB_ARRAY_LEN(files); i++) {
        Nob_Cmd cmd = {0};
        nob_cmd_append(
            &cmd,
            "cc",
            "-g",
            "-fPIC",
            "-fno-omit-frame-pointer",
            "-Wno-unused-function",
            "-Wno-unused-variable",
            "-c",
            files[i].src,
            "-o",
            files[i].obj,
        );
        if(!nob_cmd_run(&cmd)) return false;
    }

    // remove the archive first so members that disappeared from the list do
    // not linger from an older build.
    remove(LIBTCC1_A);

    Nob_Cmd cmd = {0};
    nob_cmd_append(&cmd, "ar", "rcs", LIBTCC1_A);
    for(size_t i = 0; i < NOB_ARRAY_LEN(files); i++) {
        nob_cmd_append(&cmd, files[i].obj);
    }
    return nob_cmd_run(&cmd);
}

static bool build_crepl(void) {
    Nob_Cmd cmd = {0};
    nob_cmd_append(
        &cmd,
        "cc",
        "-g",
        "-Iinclude",
        "-I" TCC_INC_FOLDER,
        "-o",
        BUILD_FOLDER APP,
        SRC_FOLDER "main.c",
        LIBTCC_OBJ,
    );
    return nob_cmd_run(&cmd);
}

int main(int argc, char **argv) {
    NOB_GO_REBUILD_URSELF(argc, argv);
    if(!nob_mkdir_if_not_exists(BUILD_FOLDER)) return 1;

    if(!build_libtcc()) return 1;
    if(!build_libtcc1()) return 1;
    if(!build_crepl()) return 1;
}
