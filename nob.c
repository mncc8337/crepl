#define NOB_IMPLEMENTATION
#include "include/nob.h"

#define BUILD_FOLDER   "build/"
#define SRC_FOLDER     "src/"
#define LIB_FOLDER     "lib/"
#define INC_FOLDER     "include/"
#define TCC_FOLDER     SRC_FOLDER "tcc/"
#define TCC_INC_FOLDER TCC_FOLDER "include/"
#define LIBTCC_OBJ     BUILD_FOLDER "libtcc.o"
#define APP            "crepl"

static bool build_libtcc(void) {
    Nob_Cmd cmd = {0};
    nob_cmd_append(
        &cmd,
        "cc",
        "-g",
        "-DONE_SOURCE=1",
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

static bool build_crepl(void) {
    Nob_Cmd cmd = {0};
    nob_cmd_append(
        &cmd,
        "cc",
        "-g",
        "-Iinclude",
        "-Ilib/tcc/include",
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
    if(!build_crepl()) return 1;
}
