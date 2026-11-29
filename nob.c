#define NOB_IMPLEMENTATION

#include "nob.h"

#define BUILD_FOLDER "build/"
#define SRC_FOLDER   "src/"
#define LIB_FOLDER   "lib/"
#define APP          "crepl"

int main(int argc, char **argv) {
    NOB_GO_REBUILD_URSELF(argc, argv);
    if(!nob_mkdir_if_not_exists(BUILD_FOLDER)) return 1;

    // build crepl
    Nob_Cmd cmd = {0};
    nob_cmd_append(&cmd, "cc", "-Wall", "-Wextra", "-g", "-Iinclude", "-Llib", "-o", BUILD_FOLDER APP, SRC_FOLDER"main.c", "-ltcc");
    if(!nob_cmd_run(&cmd)) return 1;

    return 0;
}
