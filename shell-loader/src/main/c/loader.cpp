#ifdef LOADER_IMPL
#include <android/api-level.h>
#include <android/log.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define LOG_TAG "Termux:X11 loader"

static int startAppProcess(int argc, char **argv, const char *apk);
static int readChild(pid_t pid, int fd, char *buffer, size_t size);

static const char headless[] =
        "Headless system detected. Termux:X11 requires standard Android to work,\n"
        "and depends on APKs and system properties.\n"
        "If you are using termux-docker, the 'vncserver' command\n"
        "from 'pkg install tigervnc' is recommended instead.\n";
static const char tooOld[] =
        "Termux:X11 requires at least Android 7 or newer.\n"
        "Please upgrade your Android device.\n"
        "If you cannot upgrade, the 'vncserver' command\n"
        "from 'pkg install tigervnc' is recommended instead.\n";

/*
 * The loader is shipped inside the host application's native library directory.
 * The host provides the APK path (needed for the client-info helper) and the
 * package name; the libXlorie.so path defaults to the loader's own directory.
 * No package lookup or APK signature verification is performed.
 */
static bool openLibrary(char **apk, void **library) {
    *library = NULL;

    const char *apkPath = getenv("TERMUX_X11_APK");
    if (!apkPath || !*apkPath) {
        fputs("TERMUX_X11_APK is not set.\n", stderr);
        return false;
    }
    *apk = (char*) apkPath;

    char libPath[PATH_MAX];
    const char *configuredLib = getenv("TERMUX_X11_LORIE_LIB");
    if (configuredLib && *configuredLib) {
        snprintf(libPath, sizeof(libPath), "%s", configuredLib);
    } else {
        char exePath[PATH_MAX];
        ssize_t length = readlink("/proc/self/exe", exePath, sizeof(exePath) - 1);
        if (length <= 0) {
            fputs("Cannot resolve loader executable path.\n", stderr);
            return false;
        }
        exePath[length] = 0;
        char *slash = strrchr(exePath, '/');
        if (!slash) {
            fputs("Cannot resolve loader directory.\n", stderr);
            return false;
        }
        *slash = 0;
        snprintf(libPath, sizeof(libPath), "%s/libXlorie.so", exePath);
    }

    *library = dlopen(libPath, RTLD_NOW | RTLD_LOCAL);
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "%s %s (loader commit " COMMIT ")%s%s",
            *library ? "loaded" : "cannot load", libPath, *library ? "" : ": ", *library ? "" : dlerror());
    return *library != NULL;
}

/* Returns the client API table of libXlorie, NULL if it cannot be loaded or has no client API */
extern "C" __attribute__((visibility("default"))) const void *lorieLoadInterface(void) {
    char *apk;
    void *library;
    auto getInterface = (const void *(*)(void)) (openLibrary(&apk, &library) && library ? dlsym(library, "lorieGetInterface") : NULL);
    return getInterface ? getInterface() : NULL;
}

/*
 * Re-executes the loader with the command line app_process gives the X server,
 * keeping argv[0] "termux-x11" for pidof; the restarted loader drops the inserted argument.
 * The package name is supplied by the host at runtime through TERMUX_X11_PACKAGE.
 */
static void restartAsServer(int *argc, char ***argv) {
    static const char restarted[] = "TERMUX_X11_LOADER_RESTARTED";
    const char *pkg = getenv("TERMUX_X11_PACKAGE");
    if (!pkg || !*pkg)
        pkg = "com.fct.tc4";

    if (getenv(restarted)) {
        unsetenv(restarted);
        if (*argc > 1 && !strcmp((*argv)[1], pkg)) {
            (*argv)[1] = (*argv)[0];
            (*argv)++;
            (*argc)--;
        }
        return;
    }

    char path[PATH_MAX];
    ssize_t length = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (length <= 0)
        return;
    path[length] = 0;
    const char *name = strrchr(path, '/'), *executable = getenv("TERMUX_EXEC__PROC_SELF_EXE");
    if (!executable || !name || strncmp(name, "/linker", 7))
        executable = path;

    const char **args = (const char**) calloc(*argc + 2, sizeof(char*));
    if (!args)
        return;
    args[0] = "termux-x11";
    args[1] = pkg;
    memcpy(args + 2, *argv + 1, (*argc - 1) * sizeof(char*));
    setenv(restarted, "1", 1);
    execv(executable, (char**) args);
    unsetenv(restarted);
    free(args);
}

/* Runs lorieMain of libXlorie, or app_process for libraries without it; started as termux-x11-preference it changes preferences */
int main(int argc, char **argv) {
    if (access("/system/bin/app_process", F_OK)) {
        fputs(headless, stderr);
        return 1;
    }
    if (android_get_device_api_level() < 24) {
        fputs(tooOld, stderr);
        return 1;
    }

    const char *name = strrchr(argv[0], '/');
    if (!strcmp(name ? name + 1 : argv[0], "termux-x11-preference"))
        setenv("TERMUX_X11_LOADER_OVERRIDE_CMDENTRYPOINT_CLASS", "com.termux.x11.LoriePreferences$Receiver", 1);
    else
        restartAsServer(&argc, &argv);

    struct sigaction usr1;
    if (!sigaction(SIGUSR1, NULL, &usr1) && usr1.sa_handler == SIG_IGN)
        setenv("TERMUX_X11_NOTIFY_PARENT", "1", 1);

    char *apk;
    void *library;
    if (!openLibrary(&apk, &library))
        return 1;

    setenv("TERMUX_X11_SERVER", "1", 1);
    auto lorieMain = (int (*)(int, char**, const char*)) (library ? dlsym(library, "lorieMain") : NULL);
    if (!lorieMain) {
        __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "falling back to app_process");
        return startAppProcess(argc, argv, apk);
    }
    return lorieMain(argc, argv, apk);
}
#endif

#define ENTRY_POINT "com.termux.x11.CmdEntryPoint"
#define PREFERENCE_RECEIVER "com.termux.x11.LoriePreferences$Receiver"

static const char preferenceUsage[] = "termux-x11-preference [list] {key:value} [{key2:value2}]...\n";

static size_t readAll(int fd, char *buffer, size_t size) {
    size_t length = 0;
    for (ssize_t n; length < size - 1 && (n = read(fd, buffer + length, size - 1 - length)) != 0;)
        if (n > 0)
            length += n;
        else if (errno != EINTR)
            break;
    buffer[length] = 0;
    return length;
}

static const char appNotResponding[] =
        "Termux:X11 application did not respond in 10 seconds.\n"
        "Starting it through app_process or am hung, please try again.\n";

/* Reads the output of the child until it ends or stays silent for 10 s, then kills and reaps the child; returns its wait status, -1 after the timeout */
static int readChild(pid_t pid, int fd, char *buffer, size_t size) {
    size_t length = 0;
    int ready = 1;
    struct pollfd readable = { fd, POLLIN, 0 };
    for (ssize_t n; length < size - 1 && (ready = poll(&readable, 1, 10000)) > 0 && (n = read(fd, buffer + length, size - 1 - length)) > 0;)
        length += n;
    buffer[length] = 0;
    int status = 0;
    if (pid > 0) {
        kill(pid, SIGKILL);
        waitpid(pid, &status, 0);
    }
    return ready ? status : -1;
}

/* termux-x11-preference through `am broadcast`, for Android versions where am still reports the broadcast result */
static int amPreferences(int argc, char **argv) {
    static char input[16384], output[1 << 16];
    static const char *args[4096];
    const char *pkg = getenv("TERMUX_X11_PACKAGE");
    if (!pkg || !*pkg)
        pkg = "com.fct.tc4";
    const char *command[] = { "am", "broadcast", "-a", "com.termux.x11.CHANGE_PREFERENCE", "-p", pkg };
    const size_t base = sizeof(command) / sizeof(command[0]), max = sizeof(args) / sizeof(args[0]) - 4;
    size_t count = base;
    memcpy(args, command, sizeof(command));
    bool list = false;

    if (argc < 2) {
        if (isatty(0)) {
            fputs(preferenceUsage, stderr);
            return 1;
        }
        readAll(0, input, sizeof(input));
        for (char *save, *line = strtok_r(input, "\n", &save); line && count < max; line = strtok_r(NULL, "\n", &save)) {
            char *separator = line[0] == '"' ? strstr(line + 1, "\"=\"") : NULL;
            size_t length = strlen(line);
            if (!separator || line[length - 1] != '"')
                continue;
            *separator = line[length - 1] = 0;
            args[count++] = "-e";
            args[count++] = line + 1;
            args[count++] = separator + 3;
        }
        if (count == base) {
            fputs(preferenceUsage, stderr);
            return 1;
        }
    }
    for (int i = 1; i < argc && !list && count < max; i++) {
        char *separator = strchr(argv[i], ':');
        if ((list = !strcmp(argv[i], "list")) || separator) {
            args[count++] = "-e";
            args[count++] = list ? "list" : strndup(argv[i], separator - argv[i]);
            args[count++] = list ? "null" : separator + 1;
        } else {
            fprintf(stderr, "Unrecognised option %s\n%s", argv[i], preferenceUsage);
            return 1;
        }
    }

    int out[2];
    if (pipe2(out, O_CLOEXEC))
        return 1;
    pid_t pid = fork();
    if (pid == 0) {
        dup2(out[1], 1);
        dup2(out[1], 2);
        unsetenv("LD_LIBRARY_PATH");
        unsetenv("LD_PRELOAD");
        execvp(args[0], (char**) args);
        _exit(127);
    }
    close(out[1]);
    int status = readChild(pid, out[0], output, sizeof(output));
    close(out[0]);
    if (status == -1) {
        fputs(appNotResponding, stderr);
        return 1;
    }

    char *result = strstr(output, "result="), *data = NULL;
    int code = result ? atoi(result + 7) : -1;
    if (code == 0) {
        puts("Something went wrong.");
        return 1;
    }
    if (code != 2 && code != 4) {
        printf("%s: Unexpected result %.*s\n%s", list ? "list" : "set", result ? (int) strspn(result + 7, "0123456789") : 0, result ? result + 7 : "", output);
        return 1;
    }
    for (char *p = output; (p = strstr(p, "data=\"")); p += 6)
        data = p + 6;
    data = data ?: output;
    size_t length = strlen(data);
    while (length && data[length - 1] == '\n')
        length--;
    if (length && data[length - 1] == '"')
        length--;
    printf("%.*s\n", (int) length, data);
    return 0;
}

/* Moves the variables the server must not get to XSTARTUP_<name>, CmdEntryPoint restores them for the X session */
static void backupEnvironment(void) {
    static const char *const names[] = { "LD_LIBRARY_PATH", "LD_PRELOAD", "CLASSPATH" };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        const char *value = getenv(names[i]);
        char saved[32];
        snprintf(saved, sizeof(saved), "XSTARTUP_%s", names[i]);
        if (value)
            setenv(saved, value, 1);
        unsetenv(names[i]);
    }
}

/* Starts CmdEntryPoint, or the preference receiver, the way APKs without lorieMain expect it */
static int startAppProcess(int argc, char **argv, const char *apk) {
    const char *entryPoint = getenv("TERMUX_X11_LOADER_OVERRIDE_CMDENTRYPOINT_CLASS");
    if (entryPoint && !strcmp(entryPoint, PREFERENCE_RECEIVER) && android_get_device_api_level() < 34)
        return amPreferences(argc, argv);
    const char *pkg = getenv("TERMUX_X11_PACKAGE");
    if (!pkg || !*pkg)
        pkg = "com.fct.tc4";
    char niceName[4096] = "--nice-name=termux-x11 ";
    strlcat(niceName, pkg, sizeof(niceName));
    strlcat(niceName, " ", sizeof(niceName));
    for (int i = 1; i < argc; i++) {
        if (i > 1)
            strlcat(niceName, " ", sizeof(niceName));
        strlcat(niceName, argv[i], sizeof(niceName));
    }
    const char *prefix[] = { "/system/bin/app_process", "-Xnoimage-dex2oat", "/", niceName, ENTRY_POINT };
    size_t prefixCount = sizeof(prefix) / sizeof(prefix[0]);
    if (entryPoint) {
        prefix[3] = entryPoint;
        prefix[4] = NULL;
        prefixCount--;
    }
    const char **args = (const char**) calloc(prefixCount + argc, sizeof(char*));
    memcpy(args, prefix, sizeof(prefix));
    memcpy(args + prefixCount, argv + 1, (argc - 1) * sizeof(char*));
    backupEnvironment();
    setenv("CLASSPATH", apk, 1);
    execv(args[0], (char**) args);
    perror("Failed to start app_process");
    return 1;
}
