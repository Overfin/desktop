// Overfin for desktop's build, with nob (nob.h, tsoding/nob.h).
//
//   cc -o nob nob.c      once; ./nob rebuilds itself when nob.c changes
//   ./nob                the app: build/overfin-desktop
//   ./nob test           the shared core's tests
//   ./nob smoke          the app started in a virtual screen, playing a test file
//   ./nob install DIR    the app as a package installs it, under DIR (DIR/usr/…)
//   ./nob clean
#define NOB_IMPLEMENTATION
#define NOB_STRIP_PREFIX
#include "nob.h"

#include <string.h>

#define BUILD "build"
#define OBJ BUILD "/obj"
#define APP BUILD "/overfin-desktop"
#define TEST_BIN BUILD "/core_test"

// The shared core: no window system in it (Linux now, Windows later).
static const char *core_sources[] = {
    "src/core/json.cpp",
    "src/core/servers.cpp",
    "src/core/texts.cpp",
    "src/core/window_state.cpp",
    "src/core/player.cpp",
    "src/core/bridge.cpp",
};

// Linux's layer: GTK 4, WebKitGTK, libsoup, the video's OpenGL.
static const char *linux_sources[] = {
    "src/linux/main.cpp",
    "src/linux/app.cpp",
    "src/linux/brand.cpp",
    "src/linux/files.cpp",
    "src/linux/http.cpp",
    "src/linux/screens.cpp",
    "src/linux/site.cpp",
    "src/linux/controls.cpp",
    "src/linux/video.cpp",
    "src/linux/video_wayland.cpp",
    "src/linux/mpris.cpp",
    "src/linux/shortcuts.cpp",
};

static const char *core_packages[] = {"mpv"};
static const char *linux_packages[] = {"gtk4", "gtk4-wayland", "gtk4-x11", "webkitgtk-6.0", "libsoup-3.0", "mpv", "epoxy", "egl", "x11",
                                       "wayland-client", "wayland-egl"};

// The Wayland protocols the video's own surface speaks (video_wayland.cpp),
// generated from wayland-protocols' files: without colour management (older
// releases), the video stays in the window's OpenGL area.
#define GEN BUILD "/gen"
static const char *protocols[] = {"stable/viewporter/viewporter.xml", "staging/color-management/color-management-v1.xml"};
static File_Paths protocol_objects = {0};

static const char *cxx(void) {
    const char *c = getenv("CXX");
    return c && *c ? c : "c++";
}

// env_words appends the words of an environment variable: a package's build
// passes its flags (CPPFLAGS, CXXFLAGS, LDFLAGS) so.
static void env_words(Cmd *cmd, const char *name) {
    const char *v = getenv(name);
    if (v == NULL) return;
    char *copy = temp_strdup(v);
    char *save = NULL;
    for (char *word = strtok_r(copy, " \t\r\n", &save); word; word = strtok_r(NULL, " \t\r\n", &save)) cmd_append(cmd, word);
}

// pkg_config appends what pkg-config says (--cflags or --libs) for the packages.
static bool pkg_config(Cmd *cmd, const char *what, const char **packages, size_t count) {
    Cmd pc = {0};
    cmd_append(&pc, "pkg-config", what);
    for (size_t i = 0; i < count; i++) cmd_append(&pc, packages[i]);
    const char *out = temp_sprintf("%s/pkg-config.txt", BUILD);
    if (!cmd_run(&pc, .stdout_path = out)) return false;
    String_Builder sb = {0};
    if (!read_entire_file(out, &sb)) return false;
    sb_append_null(&sb);
    char *save = NULL;
    for (char *word = strtok_r(sb.items, " \t\r\n", &save); word; word = strtok_r(NULL, " \t\r\n", &save)) {
        cmd_append(cmd, temp_sprintf("%s", word));
    }
    return true;
}

// headers lists the headers an object depends on: every header of src/,
// as a change in one may change any object (the app is small).
static void headers(File_Paths *out) {
    const char *dirs[] = {"src/core", "src/linux"};
    for (size_t d = 0; d < ARRAY_LEN(dirs); d++) {
        File_Paths names = {0};
        if (!read_entire_dir(dirs[d], &names)) continue;
        for (size_t i = 0; i < names.count; i++) {
            const char *n = names.items[i];
            size_t len = strlen(n);
            if (len > 2 && strcmp(n + len - 2, ".h") == 0) da_append(out, temp_sprintf("%s/%s", dirs[d], n));
        }
    }
}

static const char *object_of(const char *source) {
    String_Builder sb = {0};
    sb_appendf(&sb, "%s/", OBJ);
    for (const char *c = source; *c; c++) sb_append(&sb, *c == '/' ? '_' : *c);
    sb_append_cstr(&sb, ".o");
    sb_append_null(&sb);
    return sb.items;
}

static bool compile(const char *source, const char *object, Cmd *flags, Procs *procs) {
    File_Paths inputs = {0};
    da_append(&inputs, source);
    headers(&inputs);
    da_append(&inputs, "nob.c");
    if (!needs_rebuild(object, inputs.items, inputs.count)) return true;
    Cmd cmd = {0};
    cmd_append(&cmd, cxx(), "-std=c++20", "-O2", "-g", "-Wall", "-Wextra", "-Wno-missing-field-initializers", "-fPIC");
    env_words(&cmd, "CPPFLAGS");
    env_words(&cmd, "CXXFLAGS");
    cmd_extend(&cmd, flags);
    cmd_append(&cmd, "-c", source, "-o", object);
    return cmd_run(&cmd, .async = procs);
}

static bool build_core_objects(Cmd *core_flags, Procs *procs) {
    for (size_t i = 0; i < ARRAY_LEN(core_sources); i++) {
        if (!compile(core_sources[i], object_of(core_sources[i]), core_flags, procs)) return false;
    }
    return true;
}

static bool link_program(const char *program, const char **sources, size_t count, Cmd *libs) {
    File_Paths objects = {0};
    for (size_t i = 0; i < ARRAY_LEN(core_sources); i++) da_append(&objects, object_of(core_sources[i]));
    for (size_t i = 0; i < count; i++) da_append(&objects, object_of(sources[i]));
    for (size_t i = 0; i < protocol_objects.count; i++) da_append(&objects, protocol_objects.items[i]);
    if (!needs_rebuild(program, objects.items, objects.count)) return true;
    Cmd cmd = {0};
    cmd_append(&cmd, cxx(), "-o", program);
    env_words(&cmd, "LDFLAGS");
    for (size_t i = 0; i < objects.count; i++) cmd_append(&cmd, objects.items[i]);
    cmd_extend(&cmd, libs);
    return cmd_run(&cmd);
}

// pkg_variable is one of a package's variables, or NULL.
static const char *pkg_variable(const char *package, const char *variable) {
    Cmd pc = {0};
    cmd_append(&pc, "pkg-config", temp_sprintf("--variable=%s", variable), package);
    const char *out = temp_sprintf("%s/pkg-config.txt", BUILD);
    if (!cmd_run(&pc, .stdout_path = out)) return NULL;
    String_Builder sb = {0};
    if (!read_entire_file(out, &sb)) return NULL;
    while (sb.count > 0 && (sb.items[sb.count - 1] == '\n' || sb.items[sb.count - 1] == ' ')) sb.count--;
    sb_append_null(&sb);
    return sb.count > 1 ? sb.items : NULL;
}

// generate_protocols writes and compiles the protocols' code, and says so to
// the Linux layer's sources (OVERFIN_COLOR_MANAGEMENT); nothing when
// wayland-protocols has no colour management.
static bool generate_protocols(Cmd *linux_flags) {
    const char *dir = pkg_variable("wayland-protocols", "pkgdatadir");
    const char *scanner = pkg_variable("wayland-scanner", "wayland_scanner");
    if (dir == NULL || scanner == NULL) return true;
    for (size_t i = 0; i < ARRAY_LEN(protocols); i++) {
        if (!file_exists(temp_sprintf("%s/%s", dir, protocols[i]))) {
            nob_log(INFO, "no %s: the video stays in the window's OpenGL area", protocols[i]);
            return true;
        }
    }
    if (!mkdir_if_not_exists(GEN)) return false;
    for (size_t i = 0; i < ARRAY_LEN(protocols); i++) {
        const char *xml = temp_sprintf("%s/%s", dir, protocols[i]);
        const char *base = strrchr(protocols[i], '/') + 1;
        const char *name = temp_sprintf("%.*s", (int)(strlen(base) - 4), base);
        const char *header = temp_sprintf("%s/%s-client-protocol.h", GEN, name);
        const char *code = temp_sprintf("%s/%s-protocol.c", GEN, name);
        const char *object = temp_sprintf("%s/%s-protocol.o", OBJ, name);
        Cmd cmd = {0};
        if (needs_rebuild1(header, xml)) {
            cmd_append(&cmd, scanner, "client-header", xml, header);
            if (!cmd_run(&cmd)) return false;
        }
        if (needs_rebuild1(code, xml)) {
            cmd_append(&cmd, scanner, "private-code", xml, code);
            if (!cmd_run(&cmd)) return false;
        }
        if (needs_rebuild1(object, code)) {
            const char *cc = getenv("CC");
            cmd_append(&cmd, cc && *cc ? cc : "cc", "-O2", "-g", "-fPIC");
            env_words(&cmd, "CPPFLAGS");
            env_words(&cmd, "CFLAGS");
            cmd_append(&cmd, "-c", code, "-o", object);
            if (!cmd_run(&cmd)) return false;
        }
        da_append(&protocol_objects, object);
    }
    cmd_append(linux_flags, "-I" GEN, "-DOVERFIN_COLOR_MANAGEMENT");
    return true;
}

static bool build_app(void) {
    if (!mkdir_if_not_exists(BUILD) || !mkdir_if_not_exists(OBJ)) return false;
    Cmd core_flags = {0}, linux_flags = {0}, libs = {0};
    if (!pkg_config(&core_flags, "--cflags", core_packages, ARRAY_LEN(core_packages))) return false;
    if (!pkg_config(&linux_flags, "--cflags", linux_packages, ARRAY_LEN(linux_packages))) return false;
    if (!pkg_config(&libs, "--libs", linux_packages, ARRAY_LEN(linux_packages))) return false;
    if (!generate_protocols(&linux_flags)) return false;
    Procs procs = {0};
    if (!build_core_objects(&core_flags, &procs)) return false;
    for (size_t i = 0; i < ARRAY_LEN(linux_sources); i++) {
        if (!compile(linux_sources[i], object_of(linux_sources[i]), &linux_flags, &procs)) return false;
    }
    if (!procs_flush(&procs)) return false;
    return link_program(APP, linux_sources, ARRAY_LEN(linux_sources), &libs);
}

static bool run_tests(void) {
    if (!mkdir_if_not_exists(BUILD) || !mkdir_if_not_exists(OBJ)) return false;
    Cmd core_flags = {0}, libs = {0};
    if (!pkg_config(&core_flags, "--cflags", core_packages, ARRAY_LEN(core_packages))) return false;
    if (!pkg_config(&libs, "--libs", core_packages, ARRAY_LEN(core_packages))) return false;
    Procs procs = {0};
    if (!build_core_objects(&core_flags, &procs)) return false;
    const char *test_sources[] = {"tests/core_test.cpp"};
    if (!compile(test_sources[0], object_of(test_sources[0]), &core_flags, &procs)) return false;
    if (!procs_flush(&procs)) return false;
    if (!link_program(TEST_BIN, test_sources, 1, &libs)) return false;
    Cmd cmd = {0};
    cmd_append(&cmd, TEST_BIN);
    return cmd_run(&cmd);
}

static bool smoke(void) {
    if (!build_app()) return false;
    Cmd cmd = {0};
    cmd_append(&cmd, "python3", "tests/smoke.py", APP);
    return cmd_run(&cmd);
}

// install puts the app where a package installs it, under root: the
// program, its launcher, its icon and its metainfo (the licence is each
// package's own business).
static bool install(const char *root) {
    if (!build_app()) return false;
    struct { const char *from, *to; } files[] = {
        {APP, "usr/bin/overfin-desktop"},
        {"data/io.github.overfin.desktop.desktop", "usr/share/applications/io.github.overfin.desktop.desktop"},
        {"data/io.github.overfin.desktop.svg", "usr/share/icons/hicolor/scalable/apps/io.github.overfin.desktop.svg"},
        {"data/io.github.overfin.desktop.metainfo.xml", "usr/share/metainfo/io.github.overfin.desktop.metainfo.xml"},
    };
    for (size_t i = 0; i < ARRAY_LEN(files); i++) {
        const char *to = temp_sprintf("%s/%s", root, files[i].to);
        Cmd cmd = {0};
        cmd_append(&cmd, "install", "-D", "-m", i == 0 ? "0755" : "0644", files[i].from, to);
        if (!cmd_run(&cmd)) return false;
    }
    return true;
}

int main(int argc, char **argv) {
    GO_REBUILD_URSELF(argc, argv);
    const char *program = shift(argv, argc);
    (void)program;
    const char *what = argc > 0 ? shift(argv, argc) : "build";
    if (strcmp(what, "build") == 0) return build_app() ? 0 : 1;
    if (strcmp(what, "test") == 0) return run_tests() ? 0 : 1;
    if (strcmp(what, "smoke") == 0) return smoke() ? 0 : 1;
    if (strcmp(what, "install") == 0) {
        if (argc < 1) {
            nob_log(ERROR, "install: where? ./nob install DIR");
            return 1;
        }
        return install(shift(argv, argc)) ? 0 : 1;
    }
    if (strcmp(what, "clean") == 0) {
        Cmd cmd = {0};
        cmd_append(&cmd, "rm", "-rf", BUILD);
        return cmd_run(&cmd) ? 0 : 1;
    }
    nob_log(ERROR, "unknown: %s (build, test, smoke, install DIR, clean)", what);
    return 1;
}
