#define NOB_IMPLEMENTATION
#include "include/nob.h"

#define BUILD_FOLDER   "build/"
#define SRC_FOLDER     "src/"
#define INC_FOLDER     "include/"
#define TCC_FOLDER     SRC_FOLDER "tcc/"
#define TCC_INC_FOLDER "tcc_include/"
#define TCC_LIB_FOLDER TCC_FOLDER "lib/"
#define LIBTCC_OBJ     BUILD_FOLDER "libtcc.o"
#define LIBTCC1_FOLDER BUILD_FOLDER "libtcc1/"
#define LIBTCC1_A      BUILD_FOLDER "libtcc1.a"
#define APP            "crepl"
#define APP_TEST       BUILD_FOLDER "crepl_test"
#define TEST_FOLDER    "test/"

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

static bool build_crepl_test(void) {
    Nob_Cmd cmd = {0};
    nob_cmd_append(
        &cmd,
        "cc",
        "-g",
        "-O1",
        "-Wall",
        "-Wextra",
        "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all",
        "-fno-omit-frame-pointer",
        "-Iinclude",
        "-I" TCC_INC_FOLDER,
        "-o",
        APP_TEST,
        SRC_FOLDER "main.c",
        LIBTCC_OBJ,
    );
    return nob_cmd_run(&cmd);
}

static void print_test_file(const char *label, const char *path) {
    Nob_String_Builder sb = {0};
    if(!nob_read_entire_file(path, &sb)) {
        fprintf(stderr, "%s: <could not read %s>\n", label, path);
        nob_sb_free(sb);
        return;
    }
    fprintf(stderr, "%s (%s):\n", label, path);
    fwrite(sb.items, 1, sb.count, stderr);
    if(sb.count == 0 || sb.items[sb.count - 1] != '\n') fputc('\n', stderr);
    nob_sb_free(sb);
}

static bool run_one_test(const char *crepl_name) {
    const char *stem = nob_temp_strndup(crepl_name, strlen(crepl_name) - strlen(".crepl"));
    const char *crepl_path  = nob_temp_sprintf("%s%s", TEST_FOLDER, crepl_name);
    const char *expect_path = nob_temp_sprintf("%s%s.expect", TEST_FOLDER, stem);
    const char *out_path    = nob_temp_sprintf("%s%s.out", BUILD_FOLDER, stem);
    const char *err_path    = nob_temp_sprintf("%s%s.err", BUILD_FOLDER, stem);

    Nob_String_Builder expected = {0};
    if(!nob_read_entire_file(expect_path, &expected)) {
        nob_log(NOB_ERROR, "test %s: cannot read expected output %s", crepl_name, expect_path);
        nob_sb_free(expected);
        return false;
    }

    Nob_Cmd cmd = {0};
    nob_cmd_append(&cmd, APP_TEST);
    bool ran = nob_cmd_run(
        &cmd,
        .stdin_path  = crepl_path,
        .stdout_path = out_path,
        .stderr_path = err_path
    );

    Nob_String_Builder actual = {0};
    bool read_ok = nob_read_entire_file(out_path, &actual);
    bool count_ok = expected.count == actual.count;
    bool mem_ok = memcmp(expected.items, actual.items, expected.count) == 0;
    bool ok = ran && read_ok && count_ok && (expected.count == 0 || mem_ok);

    if(!ok) {
        nob_log(NOB_ERROR, "test %s: failed", crepl_name);
        if(!ran) {
            print_test_file("stderr", err_path);
        } else if(!read_ok) {
            nob_log(NOB_ERROR, "test %s: cannot read actual output %s", crepl_name, out_path);
        } else {
            print_test_file("expected", expect_path);
            print_test_file("actual", out_path);
        }
    }

    nob_sb_free(expected);
    nob_sb_free(actual);
    return ok;
}

static bool run_tests(void) {
    if(!build_libtcc()) return false;
    if(!build_libtcc1()) return false;
    if(!build_crepl_test()) return false;

    Nob_File_Paths entries = {0};
    if(!nob_read_entire_dir(TEST_FOLDER, &entries)) return false;

    size_t ran = 0;
    size_t failed = 0;
    for(size_t i = 0; i < entries.count; i++) {
        const char *entry = entries.items[i];
        if(!nob_sv_ends_with_cstr(nob_sv_from_cstr(entry), ".crepl")) continue;
        ran++;
        if(run_one_test(entry)) {
            nob_log(NOB_INFO, "test %s: ok", entry);
        } else {
            failed++;
        }
    }

    nob_da_free(entries);

    if(ran == 0) {
        nob_log(NOB_ERROR, "no *.crepl tests found in %s", TEST_FOLDER);
        return false;
    }

    if(failed > 0) {
        nob_log(NOB_ERROR, "%zu of %zu tests failed", failed, ran);
        return false;
    }

    nob_log(NOB_INFO, "all %zu tests passed", ran);
    return true;
}

int main(int argc, char **argv) {
    NOB_GO_REBUILD_URSELF(argc, argv);
    if(!nob_mkdir_if_not_exists(BUILD_FOLDER)) return 1;

    if(argc > 1 && strcmp(argv[1], "test") == 0) {
        return run_tests() ? 0 : 1;
    }

    if(!build_libtcc()) return 1;
    if(!build_libtcc1()) return 1;
    if(!build_crepl()) return 1;
    return 0;
}
