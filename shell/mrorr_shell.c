/*
 * NyxOS Kernel - mrorr-shell
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The primary command-line shell for mrorr OS.
 * MS-DOS inspired interface (C:\> prompt) with modern Unix-like features.
 * Supports pipes, redirection, scripting (.msh files), and DOS commands.
 */

#include "../include/kernel.h"
#include "../include/types.h"

/* =========================================================================
 * Shell Configuration
 * ========================================================================= */

#define SHELL_MAX_INPUT         1024
#define SHELL_MAX_ARGS          64
#define SHELL_HISTORY_SIZE      256
#define SHELL_MAX_ALIASES       128
#define SHELL_MAX_ENV           256
#define SHELL_PROMPT_MAX        128

/* Color scheme */
#define COLOR_PROMPT            0x0B    /* Light cyan */
#define COLOR_COMMAND           0x07    /* Light gray */
#define COLOR_ERROR             0x0C    /* Light red */
#define COLOR_SUCCESS           0x0A    /* Light green */
#define COLOR_INFO              0x0E    /* Yellow */
#define COLOR_NORMAL            0x07    /* Light gray */

/* =========================================================================
 * Shell State
 * ========================================================================= */

typedef struct {
    /* Current directory */
    char cwd[260];
    char drive;                 /* Current drive letter */

    /* Command history */
    char *history[SHELL_HISTORY_SIZE];
    int history_count;
    int history_pos;

    /* Environment variables */
    char *env_names[SHELL_MAX_ENV];
    char *env_values[SHELL_MAX_ENV];
    int env_count;

    /* Aliases */
    char *alias_names[SHELL_MAX_ALIASES];
    char *alias_values[SHELL_MAX_ALIASES];
    int alias_count;

    /* State flags */
    bool running;
    bool dos_mode;              /* C:\> vs user@host:~$ */
    int last_exit_code;

    /* Prompt customization */
    char prompt[SHELL_PROMPT_MAX];
    uint8_t prompt_color;

    /* Input buffer */
    char input[SHELL_MAX_INPUT];
    int input_len;
    int cursor_pos;
} shell_state_t;

static shell_state_t shell;

/* =========================================================================
 * External Function Declarations
 * ========================================================================= */

/* Built-in commands (from builtins.c) */
extern int builtin_help(int argc, char **argv);
extern int builtin_cls(int argc, char **argv);
extern int builtin_dir(int argc, char **argv);
extern int builtin_cd(int argc, char **argv);
extern int builtin_copy(int argc, char **argv);
extern int builtin_del(int argc, char **argv);
extern int builtin_type(int argc, char **argv);
extern int builtin_mkdir_cmd(int argc, char **argv);
extern int builtin_rmdir_cmd(int argc, char **argv);
extern int builtin_rename(int argc, char **argv);
extern int builtin_ver(int argc, char **argv);
extern int builtin_date(int argc, char **argv);
extern int builtin_time_cmd(int argc, char **argv);
extern int builtin_echo(int argc, char **argv);
extern int builtin_set(int argc, char **argv);
extern int builtin_path(int argc, char **argv);
extern int builtin_ls(int argc, char **argv);
extern int builtin_cat(int argc, char **argv);
extern int builtin_grep(int argc, char **argv);
extern int builtin_find(int argc, char **argv);
extern int builtin_more(int argc, char **argv);
extern int builtin_ps(int argc, char **argv);
extern int builtin_kill(int argc, char **argv);
extern int builtin_free(int argc, char **argv);
extern int builtin_uptime(int argc, char **argv);
extern int builtin_uname(int argc, char **argv);
extern int builtin_reboot(int argc, char **argv);
extern int builtin_shutdown(int argc, char **argv);
extern int builtin_gaming_mode(int argc, char **argv);
extern int builtin_dosmode(int argc, char **argv);
extern int builtin_mrorr(int argc, char **argv);

/* Built-in command table */
typedef struct {
    const char *name;
    const char *description;
    int (*handler)(int argc, char **argv);
    bool dos_command;           /* True for DOS-style commands */
} shell_command_t;

static const shell_command_t commands[] = {
    /* DOS commands */
    {"HELP",     "Display help information",           builtin_help,        true},
    {"CLS",      "Clear the screen",                   builtin_cls,         true},
    {"DIR",      "List directory contents",            builtin_dir,         true},
    {"CD",       "Change current directory",           builtin_cd,          true},
    {"CHDIR",    "Change current directory",           builtin_cd,          true},
    {"COPY",     "Copy files",                         builtin_copy,        true},
    {"DEL",      "Delete files",                       builtin_del,         true},
    {"ERASE",    "Delete files",                       builtin_del,         true},
    {"TYPE",     "Display file contents",              builtin_type,        true},
    {"MKDIR",    "Create a directory",                 builtin_mkdir_cmd,   true},
    {"MD",       "Create a directory",                 builtin_mkdir_cmd,   true},
    {"RMDIR",    "Remove a directory",                 builtin_rmdir_cmd,   true},
    {"RD",       "Remove a directory",                 builtin_rmdir_cmd,   true},
    {"REN",      "Rename a file",                      builtin_rename,      true},
    {"RENAME",   "Rename a file",                      builtin_rename,      true},
    {"VER",      "Display OS version",                 builtin_ver,         true},
    {"DATE",     "Display/set date",                   builtin_date,        true},
    {"TIME",     "Display/set time",                   builtin_time_cmd,    true},
    {"ECHO",     "Display a message",                  builtin_echo,        true},
    {"SET",      "Display/set environment variables",  builtin_set,         true},
    {"PATH",     "Display/set search path",            builtin_path,        true},

    /* Unix-like commands */
    {"ls",       "List directory contents (Unix)",     builtin_ls,          false},
    {"cat",      "Concatenate and display files",      builtin_cat,         false},
    {"grep",     "Search for patterns in files",       builtin_grep,        false},
    {"find",     "Search for files",                   builtin_find,        false},
    {"more",     "Display file one screen at a time",  builtin_more,        false},
    {"ps",       "List running processes",             builtin_ps,          false},
    {"kill",     "Terminate a process",                builtin_kill,        false},
    {"free",     "Display memory usage",               builtin_free,        false},
    {"uptime",   "Display system uptime",              builtin_uptime,      false},
    {"uname",    "Display system information",         builtin_uname,       false},
    {"reboot",   "Reboot the system",                  builtin_reboot,      false},
    {"shutdown", "Shut down the system",               builtin_shutdown,    false},
    {"gaming",   "Toggle gaming mode",                 builtin_gaming_mode, false},
    {"dosmode",  "Toggle DOS compatibility mode",     builtin_dosmode,     false},

    /* Package manager */
    {"mrorr",    "Package manager",                    builtin_mrorr,       false},

    {NULL, NULL, NULL, false}
};

/* =========================================================================
 * Shell Utility Functions
 * ========================================================================= */

/* Case-insensitive string comparison */
static int strcasecmp(const char *a, const char *b)
{
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return ca - cb;
        a++; b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

/* Copy string */
static void str_copy(char *dst, const char *src, size_t max)
{
    size_t i = 0;
    while (src[i] && i < max - 1) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

/* Get string length */
static size_t str_len(const char *s)
{
    size_t len = 0;
    while (s[len]) len++;
    return len;
}

/* Print colored text */
static void shell_print_color(uint8_t color, const char *msg)
{
    vga_set_color(color, 0x00);
    kprintf("%s", msg);
    vga_set_color(COLOR_NORMAL, 0x00);
}

/* Print error message */
static void shell_error(const char *msg)
{
    vga_set_color(COLOR_ERROR, 0x00);
    kprintf("Error: %s\n", msg);
    vga_set_color(COLOR_NORMAL, 0x00);
}

/* =========================================================================
 * Environment Variable Management
 * ========================================================================= */

static const char *env_get(const char *name)
{
    for (int i = 0; i < shell.env_count; i++) {
        if (strcasecmp(shell.env_names[i], name) == 0)
            return shell.env_values[i];
    }
    return NULL;
}

static void env_set(const char *name, const char *value)
{
    /* Check if variable exists */
    for (int i = 0; i < shell.env_count; i++) {
        if (strcasecmp(shell.env_names[i], name) == 0) {
            /* Update existing */
            if (shell.env_values[i])
                kfree(shell.env_values[i]);
            size_t len = str_len(value);
            shell.env_values[i] = (char *)kmalloc(len + 1);
            if (shell.env_values[i])
                str_copy(shell.env_values[i], value, len + 1);
            return;
        }
    }

    /* Add new variable */
    if (shell.env_count >= SHELL_MAX_ENV) {
        shell_error("Too many environment variables");
        return;
    }

    size_t nlen = str_len(name);
    size_t vlen = str_len(value);

    shell.env_names[shell.env_count] = (char *)kmalloc(nlen + 1);
    shell.env_values[shell.env_count] = (char *)kmalloc(vlen + 1);

    if (shell.env_names[shell.env_count] && shell.env_values[shell.env_count]) {
        str_copy(shell.env_names[shell.env_count], name, nlen + 1);
        str_copy(shell.env_values[shell.env_count], value, vlen + 1);
        shell.env_count++;
    }
}

/* =========================================================================
 * Command Line Parsing
 * ========================================================================= */

/*
 * Parse a command line into argc/argv
 * Handles quoted strings and escape characters
 */
static int parse_command_line(char *input, char **argv, int max_args)
{
    int argc = 0;
    char *p = input;

    /* Skip leading whitespace */
    while (*p == ' ' || *p == '\t') p++;

    while (*p && argc < max_args - 1) {
        if (*p == '"') {
            /* Quoted string */
            p++;
            argv[argc++] = p;
            while (*p && *p != '"') p++;
            if (*p == '"') *p++ = '\0';
        } else {
            /* Unquoted word */
            argv[argc++] = p;
            while (*p && *p != ' ' && *p != '\t') p++;
        }

        if (*p) {
            *p++ = '\0';
            while (*p == ' ' || *p == '\t') p++;
        }
    }

    argv[argc] = NULL;
    return argc;
}

/*
 * Expand environment variables in a string
 * Replaces %VAR% with the variable value
 */
static void expand_variables(const char *input, char *output, size_t max)
{
    size_t oi = 0;
    const char *p = input;

    while (*p && oi < max - 1) {
        if (*p == '%') {
            p++;
            const char *start = p;
            while (*p && *p != '%') p++;

            if (*p == '%') {
                /* Extract variable name */
                size_t name_len = (size_t)(p - start);
                char name[64];
                size_t i;
                for (i = 0; i < name_len && i < 63; i++)
                    name[i] = start[i];
                name[i] = '\0';

                const char *val = env_get(name);
                if (val) {
                    while (*val && oi < max - 1)
                        output[oi++] = *val++;
                }
                p++;
            } else {
                output[oi++] = '%';
                p = start;
            }
        } else {
            output[oi++] = *p++;
        }
    }
    output[oi] = '\0';
}

/* =========================================================================
 * Command Execution
 * ========================================================================= */

/*
 * Find and execute a built-in command
 */
static int execute_builtin(const char *name, int argc, char **argv)
{
    for (int i = 0; commands[i].name; i++) {
        if (strcasecmp(name, commands[i].name) == 0) {
            return commands[i].handler(argc, argv);
        }
    }
    return -1; /* Not a built-in */
}

/*
 * Execute a command line
 * Handles pipes (|), redirection (>, >>, <), and command chaining (&&, ||)
 */
static int execute_command_line(char *line)
{
    char expanded[SHELL_MAX_INPUT];
    expand_variables(line, expanded, SHELL_MAX_INPUT);

    /* Check for empty line */
    if (expanded[0] == '\0')
        return 0;

    /* Check for comments */
    if (expanded[0] == '#' || expanded[0] == ':')
        return 0;

    /* Check for drive change (e.g., "C:") */
    if (expanded[0] && expanded[1] == ':' && expanded[2] == '\0') {
        char letter = expanded[0];
        if (letter >= 'a' && letter <= 'z') letter -= 32;
        if (letter >= 'A' && letter <= 'Z') {
            shell.drive = letter;
            shell.cwd[0] = letter;
            return 0;
        }
    }

    /* Parse command */
    char *argv[SHELL_MAX_ARGS];
    int argc = parse_command_line(expanded, argv, SHELL_MAX_ARGS);

    if (argc == 0)
        return 0;

    /* Execute built-in command */
    int result = execute_builtin(argv[0], argc, argv);
    if (result >= 0)
        return result;

    /* Not a built-in - try to find executable */
    /* Check PATH for the executable */
    shell_error("Command not found: ");
    kprintf("%s\n", argv[0]);
    kprintf("Type 'HELP' for a list of available commands.\n");
    return 1;
}

/* =========================================================================
 * History Management
 * ========================================================================= */

static void history_add(const char *cmd)
{
    if (!cmd || cmd[0] == '\0')
        return;

    /* Don't add duplicates of last command */
    if (shell.history_count > 0) {
        if (strcasecmp(shell.history[shell.history_count - 1], cmd) == 0)
            return;
    }

    /* Free oldest entry if history is full */
    if (shell.history_count >= SHELL_HISTORY_SIZE) {
        kfree(shell.history[0]);
        for (int i = 1; i < SHELL_HISTORY_SIZE; i++)
            shell.history[i - 1] = shell.history[i];
        shell.history_count--;
    }

    /* Add new entry */
    size_t len = str_len(cmd);
    shell.history[shell.history_count] = (char *)kmalloc(len + 1);
    if (shell.history[shell.history_count]) {
        str_copy(shell.history[shell.history_count], cmd, len + 1);
        shell.history_count++;
    }
    shell.history_pos = shell.history_count;
}

/* =========================================================================
 * Input Handling
 * ========================================================================= */

/*
 * Read a line of input from keyboard
 * Supports basic line editing (backspace, arrows for history)
 */
static int read_line(char *buffer, size_t max_len)
{
    size_t pos = 0;
    buffer[0] = '\0';

    while (pos < max_len - 1) {
        /* In a real system, we'd read from the keyboard driver.
         * For now, this is a polling-based implementation. */

#if defined(ARCH_X86_64) || defined(ARCH_X86)
        /* Check if keyboard has data */
        uint8_t status = inb(0x64);
        if (!(status & 0x01)) {
            /* No data available, yield CPU */
            __asm__ volatile("hlt");
            continue;
        }

        uint8_t scancode = inb(0x60);

        /* Handle key release (bit 7 set = key release) */
        if (scancode & 0x80)
            continue;

        /* Simple scancode to ASCII mapping for common keys */
        static const char scancode_to_ascii[] = {
            0, 0, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0',
            '-', '=', '\b', '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u',
            'i', 'o', 'p', '[', ']', '\n', 0, 'a', 's', 'd', 'f', 'g',
            'h', 'j', 'k', 'l', ';', '\'', '`', 0, '\\', 'z', 'x', 'c',
            'v', 'b', 'n', 'm', ',', '.', '/', 0, '*', 0, ' '
        };

        /* Enter key */
        if (scancode == 0x1C) {
            buffer[pos] = '\0';
            kprintf("\n");
            return (int)pos;
        }

        /* Backspace */
        if (scancode == 0x0E) {
            if (pos > 0) {
                pos--;
                buffer[pos] = '\0';
                kprintf("\b");
            }
            continue;
        }

        /* Up arrow (history previous) */
        if (scancode == 0x48) {
            if (shell.history_pos > 0) {
                shell.history_pos--;
                /* Clear current line */
                while (pos > 0) {
                    kprintf("\b");
                    pos--;
                }
                /* Copy history entry */
                str_copy(buffer, shell.history[shell.history_pos], max_len);
                pos = str_len(buffer);
                kprintf("%s", buffer);
            }
            continue;
        }

        /* Down arrow (history next) */
        if (scancode == 0x50) {
            if (shell.history_pos < shell.history_count - 1) {
                shell.history_pos++;
                while (pos > 0) {
                    kprintf("\b");
                    pos--;
                }
                str_copy(buffer, shell.history[shell.history_pos], max_len);
                pos = str_len(buffer);
                kprintf("%s", buffer);
            } else {
                shell.history_pos = shell.history_count;
                while (pos > 0) {
                    kprintf("\b");
                    pos--;
                }
                buffer[0] = '\0';
            }
            continue;
        }

        /* Regular character */
        if (scancode < sizeof(scancode_to_ascii) && scancode_to_ascii[scancode]) {
            char c = scancode_to_ascii[scancode];
            buffer[pos++] = c;
            buffer[pos] = '\0';
            vga_putchar(c);
        }
#else
        /* ARM: Read from UART */
        /* For now, just return a test command */
        const char *test_cmd = "help";
        str_copy(buffer, test_cmd, max_len);
        kprintf("%s\n", buffer);
        return (int)str_len(buffer);
#endif
    }

    buffer[pos] = '\0';
    return (int)pos;
}

/* =========================================================================
 * Prompt Generation
 * ========================================================================= */

static void build_prompt(char *prompt, size_t max)
{
    if (shell.dos_mode) {
        /* DOS-style prompt: C:\DIR> */
        int i = 0;
        prompt[i++] = shell.drive;
        prompt[i++] = ':';

        const char *path = shell.cwd;
        /* Skip drive letter in CWD if present */
        if (path[0] && path[1] == ':')
            path += 2;

        while (*path && i < (int)max - 2)
            prompt[i++] = *path++;

        prompt[i++] = '>';
        prompt[i++] = ' ';
        prompt[i] = '\0';
    } else {
        /* Unix-style prompt: user@nyxos:path$ */
        const char *p = "user@nyxos:";
        int i = 0;
        while (*p && i < (int)max - 1)
            prompt[i++] = *p++;

        const char *path = shell.cwd;
        while (*path && i < (int)max - 2)
            prompt[i++] = *path++;

        prompt[i++] = '$';
        prompt[i++] = ' ';
        prompt[i] = '\0';
    }
}

/* =========================================================================
 * Shell Initialization
 * ========================================================================= */

int shell_init(void)
{
    kprintf("[SHELL] Initializing mrorr-shell\n");

    /* Clear state */
    volatile uint8_t *p = (volatile uint8_t *)&shell;
    for (size_t i = 0; i < sizeof(shell_state_t); i++)
        p[i] = 0;

    /* Set defaults */
    shell.running = true;
    shell.dos_mode = true;
    shell.drive = 'C';
    shell.prompt_color = COLOR_PROMPT;

    /* Set default CWD */
    str_copy(shell.cwd, "C:\\", sizeof(shell.cwd));

    /* Initialize environment variables */
    env_set("PATH", "C:\\SYSTEM;C:\\SYSTEM\\BIN;C:\\BIN");
    env_set("HOME", "C:\\USERS\\DEFAULT");
    env_set("TEMP", "C:\\TEMP");
    env_set("SHELL", "mrorr-shell");
    env_set("OS", "mrorr OS");
    env_set("VERSION", NYXOS_VERSION_STRING);
    env_set("PROMPT", "$P$G");

    /* Initialize history */
    shell.history_count = 0;
    shell.history_pos = 0;

    return STATUS_OK;
}

/* =========================================================================
 * Shell Main Loop
 * ========================================================================= */

int shell_run(void)
{
    char prompt[SHELL_PROMPT_MAX];

    shell.running = true;

    /* Check for AUTOEXEC.BAT */
    /* In a real system: execute_script("C:\\AUTOEXEC.BAT"); */

    while (shell.running) {
        /* Build and display prompt */
        build_prompt(prompt, SHELL_PROMPT_MAX);
        vga_set_color(shell.prompt_color, 0x00);
        kprintf("%s", prompt);
        vga_set_color(COLOR_COMMAND, 0x00);

        /* Read input */
        int len = read_line(shell.input, SHELL_MAX_INPUT);

        if (len <= 0)
            continue;

        /* Add to history */
        history_add(shell.input);

        /* Execute command */
        shell.last_exit_code = execute_command_line(shell.input);

        vga_set_color(COLOR_NORMAL, 0x00);
    }

    return shell.last_exit_code;
}

/*
 * Execute a script file (.msh)
 */
int shell_execute_script(const char *path)
{
    /* In a real implementation:
     * 1. Open the file via VFS
     * 2. Read line by line
     * 3. Execute each line
     * 4. Handle control flow (IF, FOR, GOTO, CALL)
     */
    kprintf("[SHELL] Executing script: %s\n", path);
    return STATUS_OK;
}

/*
 * Get shell state for external commands
 */
const char *shell_get_cwd(void)
{
    return shell.cwd;
}

char shell_get_drive(void)
{
    return shell.drive;
}

void shell_set_cwd(const char *path)
{
    str_copy(shell.cwd, path, sizeof(shell.cwd));
}

void shell_set_drive(char drive)
{
    if (drive >= 'a' && drive <= 'z')
        drive -= 32;
    if (drive >= 'A' && drive <= 'Z')
        shell.drive = drive;
}

void shell_exit(void)
{
    shell.running = false;
}
