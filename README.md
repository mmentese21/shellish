# Shell-ish (COMP 304 - Assignment 1)

**Student Name:** Murat Mentese
**GitHub Repository:**

## Description
Shell-ish is a custom, interactive Unix-style operating system shell written in C. It parses user commands and executes them using the `fork()` and `execv()` system calls. It supports standard shell features including background execution, I/O redirection, piping, and several custom built-in commands.

## Features Implemented

### Part I: Process Execution
* **Command Execution:** Parses input and searches the `$PATH` environment variable to execute binaries using `execv()`.
* **Background Processes:** Supports running commands in the background using the `&` operator (e.g., `sleep 5 &`), allowing the shell to accept new commands without waiting.

### Part II: Redirection and Piping
* **I/O Redirection:** * `<` : Reads standard input from a file (e.g., `wc < input.txt`).
    * `>` : Redirects standard output to a file, overwriting it if it exists (e.g., `ls > output.txt`).
    * `>>`: Redirects standard output to a file, appending to it if it exists.
* **Piping (`|`):** Connects the standard output of one command to the standard input of the next using recursive process creation and the `pipe()` system call (e.g., `ls -la | grep .c | wc`).

### Part III: Built-in Commands
* **`cut`**: A simplified version of the Unix `cut` command. Reads from standard input and extracts specific fields based on a delimiter.
    * *Usage:* `cut -d [delimiter] -f [fields]` (e.g., `cut -d : -f 1,3 < /etc/passwd`)
* **`chatroom`**: A local serverless chatroom utilizing named pipes (FIFOs) for inter-process communication between different shell instances.
    * *Usage:* `chatroom <roomname> <username>`
* **`color` (Custom Command)**: Explained below.

---

## Custom Command: `color`

The `color` command allows the user to dynamically change the background color of the entire terminal window. It utilizes ANSI escape codes to modify the terminal's visual output, clear the screen, and reset the cursor position. 

### Usage & Examples
1.  **Random Color:** Typing `color` with no arguments will randomly select one of the 8 standard terminal background colors and apply it.
    ```bash
    shellish$ color
    ```
    *(Implementation note: Uses `srand(time(NULL) * getpid())` to ensure a truly random color is generated even across rapid, consecutive child process forks).*

2.  **Specific Color:**
    You can specify exactly which color you want using the `-c` flag followed by the color name (black, red, green, yellow, blue, magenta, cyan, white).
    ```bash
    shellish$ color -c blue
    ```

---

## How to Build and Run

To compile the shell, use the standard `gcc` compiler:

```bash
gcc -o shell-ish shellish-skeleton.c
    ```
