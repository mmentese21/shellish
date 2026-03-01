#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <termios.h> // termios, TCSANOW, ECHO, ICANON
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>
#include <signal.h>
#include <fcntl.h>

const char *sysname = "shellish";


char my_fifo_path[1024] = ""; 
pid_t chat_listener_pid = -1;

void chat_cleanup_handler(int sig) {
    if (strlen(my_fifo_path) > 0) {
        unlink(my_fifo_path);
        printf("\nLeft the chatroom.\n");
    }
    if (chat_listener_pid > 0) {
        kill(chat_listener_pid, SIGKILL);
    }
    exit(0);
}

const char *color[] = {"black", "red", "green", "yellow", "blue", "magenta", "cyan", "white"};

enum return_codes {
  SUCCESS = 0,
  EXIT = 1,
  UNKNOWN = 2,
};

struct command_t {
  char *name;
  bool background;
  bool auto_complete;
  int arg_count;
  char **args;
  char *redirects[3];     // in/out redirection
  struct command_t *next; // for piping
};

/**
 * Prints a command struct
 * @param struct command_t *
 */
void print_command(struct command_t *command) {
  int i = 0;
  printf("Command: <%s>\n", command->name);
  printf("\tIs Background: %s\n", command->background ? "yes" : "no");
  printf("\tNeeds Auto-complete: %s\n", command->auto_complete ? "yes" : "no");
  printf("\tRedirects:\n");
  for (i = 0; i < 3; i++)
    printf("\t\t%d: %s\n", i,
           command->redirects[i] ? command->redirects[i] : "N/A");
  printf("\tArguments (%d):\n", command->arg_count);
  for (i = 0; i < command->arg_count; ++i)
    printf("\t\tArg %d: %s\n", i, command->args[i]);
  if (command->next) {
    printf("\tPiped to:\n");
    print_command(command->next);
  }
}

/**
 * Release allocated memory of a command
 * @param  command [description]
 * @return         [description]
 */
int free_command(struct command_t *command) {
  if (command->arg_count) {
    for (int i = 0; i < command->arg_count; ++i)
      free(command->args[i]);
    free(command->args);
  }
  for (int i = 0; i < 3; ++i)
    if (command->redirects[i])
      free(command->redirects[i]);
  if (command->next) {
    free_command(command->next);
    command->next = NULL;
  }
  free(command->name);
  free(command);
  return 0;
}

/**
 * Show the command prompt
 * @return [description]
 */
int show_prompt() {
  char cwd[1024], hostname[1024];
  gethostname(hostname, sizeof(hostname));
  getcwd(cwd, sizeof(cwd));
  printf("%s@%s:%s %s$ ", getenv("USER"), hostname, cwd, sysname);
  return 0;
}

/**
 * Parse a command string into a command struct
 * @param  buf     [description]
 * @param  command [description]
 * @return         0
 */
int parse_command(char *buf, struct command_t *command) {
  const char *splitters = " \t"; // split at whitespace
  int index, len;
  len = strlen(buf);
  while (len > 0 && strchr(splitters, buf[0]) != NULL) // trim left whitespace
  {
    buf++;
    len--;
  }
  while (len > 0 && strchr(splitters, buf[len - 1]) != NULL)
    buf[--len] = 0; // trim right whitespace

  if (len > 0 && buf[len - 1] == '?') // auto-complete
    command->auto_complete = true;
  if (len > 0 && buf[len - 1] == '&') // background
    command->background = true;

  char *pch = strtok(buf, splitters);
  if (pch == NULL) {
    command->name = (char *)malloc(1);
    command->name[0] = 0;
  } else {
    command->name = (char *)malloc(strlen(pch) + 1);
    strcpy(command->name, pch);
  }

  command->args = (char **)malloc(sizeof(char *));

  int redirect_index;
  int arg_index = 0;
  char temp_buf[1024], *arg;
  while (1) {
    // tokenize input on splitters
    pch = strtok(NULL, splitters);
    if (!pch)
      break;
    arg = temp_buf;
    strcpy(arg, pch);
    len = strlen(arg);

    if (len == 0)
      continue; // empty arg, go for next
    while (len > 0 && strchr(splitters, arg[0]) != NULL) // trim left whitespace
    {
      arg++;
      len--;
    }
    while (len > 0 && strchr(splitters, arg[len - 1]) != NULL)
      arg[--len] = 0; // trim right whitespace
    if (len == 0)
      continue; // empty arg, go for next

    // piping to another command
    if (strcmp(arg, "|") == 0) {
      struct command_t *c =
          (struct command_t *)malloc(sizeof(struct command_t));
      memset(c, 0, sizeof(struct command_t)); // <--- MAKE SURE THIS IS HERE!
      int l = strlen(pch);
      pch[l] = splitters[0]; // restore strtok termination
      index = 1;
      while (pch[index] == ' ' || pch[index] == '\t')
        index++; // skip whitespaces

      parse_command(pch + index, c);
      pch[l] = 0; // put back strtok termination
      command->next = c;
      continue;
    }

    // background process
    if (strcmp(arg, "&") == 0)
      continue; // handled before

    // handle input redirection
    redirect_index = -1;
    if (arg[0] == '<')
      redirect_index = 0;
    if (arg[0] == '>') {
      if (len > 1 && arg[1] == '>') {
        redirect_index = 2;
        arg++;
        len--;
      } else
        redirect_index = 1;
    }
    if (redirect_index != -1) {
      command->redirects[redirect_index] = (char *)malloc(len);
      strcpy(command->redirects[redirect_index], arg + 1);
      continue;
    }

    // normal arguments
    if (len > 2 &&
        ((arg[0] == '"' && arg[len - 1] == '"') ||
         (arg[0] == '\'' && arg[len - 1] == '\''))) // quote wrapped arg
    {
      arg[--len] = 0;
      arg++;
    }
    command->args =
        (char **)realloc(command->args, sizeof(char *) * (arg_index + 1));
    command->args[arg_index] = (char *)malloc(len + 1);
    strcpy(command->args[arg_index++], arg);
  }
  command->arg_count = arg_index;

  // increase args size by 2
  command->args = (char **)realloc(command->args,
                                   sizeof(char *) * (command->arg_count += 2));

  // shift everything forward by 1
  for (int i = command->arg_count - 2; i > 0; --i)
    command->args[i] = command->args[i - 1];

  // set args[0] as a copy of name
  command->args[0] = strdup(command->name);
  // set args[arg_count-1] (last) to NULL
  command->args[command->arg_count - 1] = NULL;

  return 0;
}

void prompt_backspace() {
  putchar(8);   // go back 1
  putchar(' '); // write empty over
  putchar(8);   // go back 1 again
}

/**
 * Prompt a command from the user
 * @param  buf      [description]
 * @param  buf_size [description]
 * @return          [description]
 */
int prompt(struct command_t *command) {
  int index = 0;
  char c;
  char buf[4096];
  static char oldbuf[4096];

  // tcgetattr gets the parameters of the current terminal
  // STDIN_FILENO will tell tcgetattr that it should write the settings
  // of stdin to oldt
  static struct termios backup_termios, new_termios;
  tcgetattr(STDIN_FILENO, &backup_termios);
  new_termios = backup_termios;
  // ICANON normally takes care that one line at a time will be processed
  // that means it will return if it sees a "\n" or an EOF or an EOL
  new_termios.c_lflag &=
      ~(ICANON |
        ECHO); // Also disable automatic echo. We manually echo each char.
  // Those new settings will be set to STDIN
  // TCSANOW tells tcsetattr to change attributes immediately.
  tcsetattr(STDIN_FILENO, TCSANOW, &new_termios);

  show_prompt();
  buf[0] = 0;
  while (1) {
    c = getchar();
    // printf("Keycode: %u\n", c); // DEBUG: uncomment for debugging

    if (c == 9) // handle tab
    {
      buf[index++] = '?'; // autocomplete
      break;
    }

    if (c == 127) // handle backspace
    {
      if (index > 0) {
        prompt_backspace();
        index--;
      }
      continue;
    }

    if (c == 27 || c == 91 || c == 66 || c == 67 || c == 68) {
      continue;
    }

    if (c == 65) // up arrow
    {
      while (index > 0) {
        prompt_backspace();
        index--;
      }

      char tmpbuf[4096];
      printf("%s", oldbuf);
      strcpy(tmpbuf, buf);
      strcpy(buf, oldbuf);
      strcpy(oldbuf, tmpbuf);
      index += strlen(buf);
      continue;
    }

    putchar(c); // echo the character
    buf[index++] = c;
    if (index >= sizeof(buf) - 1)
      break;
    if (c == '\n') // enter key
      break;
    if (c == 4) // Ctrl+D
      return EXIT;
  }
  if (index > 0 && buf[index - 1] == '\n') // trim newline from the end
    index--;
  buf[index++] = '\0'; // null terminate string

  strcpy(oldbuf, buf);

  parse_command(buf, command);

  // print_command(command); // DEBUG: uncomment for debugging

  // restore the old settings
  tcsetattr(STDIN_FILENO, TCSANOW, &backup_termios);
  return SUCCESS;
}

int process_command(struct command_t *command) {
  int r;
  if (strcmp(command->name, "") == 0) return SUCCESS;
  if (strcmp(command->name, "exit") == 0) return EXIT;

  if (strcmp(command->name, "cd") == 0) {
    if (command->arg_count > 0) {
      r = chdir(command->args[1]);
      if (r == -1) printf("-%s: %s: %s\n", sysname, command->name, strerror(errno));
      return SUCCESS;
    }
  }

  int pipefd[2];
  if (command->next) {
    if (pipe(pipefd) == -1) {
        perror("pipe failed");
        return EXIT;
    }
  }

  pid_t pid = fork();
  
  
  if (pid == 0) //child
  {
    signal(SIGINT, SIG_DFL);
    if (command->next) {
        close(pipefd[0]); // Child does not read from this pipe
        dup2(pipefd[1], STDOUT_FILENO); // Point stdout to the pipe
        close(pipefd[1]);
    }

    if (command->redirects[0]) {
        int fd = open(command->redirects[0], O_RDONLY);
        if (fd < 0) { perror("Error opening input file"); exit(EXIT_FAILURE); }
        dup2(fd, STDIN_FILENO); close(fd);
    }
    if (command->redirects[1]) {
        int fd = open(command->redirects[1], O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fd < 0) { perror("Error opening output file"); exit(EXIT_FAILURE); }
        dup2(fd, STDOUT_FILENO); close(fd);
    }
    if (command->redirects[2]) {
        int fd = open(command->redirects[2], O_WRONLY | O_CREAT | O_APPEND, 0666);
        if (fd < 0) { perror("Error opening append file"); exit(EXIT_FAILURE); }
        dup2(fd, STDOUT_FILENO); close(fd);
    }
    if (strcmp(command->name, "cut") == 0) {
      builtin_cut(command);
    }
    
    if (strcmp(command->name, "chatroom") == 0){builtin_chatroom(command);}
    if (strcmp(command->name, "color") == 0){builtin_color(command);}
    char *path_env = getenv("PATH");
    char *path_copy = strdup(path_env);
    char *dir = strtok(path_copy, ":");
    char full_path[1024];

    if (strchr(command->name, '/') != NULL) {
        if (access(command->name, X_OK) == 0) execv(command->name, command->args);
    } else {
        while (dir != NULL) {
            snprintf(full_path, sizeof(full_path), "%s/%s", dir, command->name);
            if (access(full_path, X_OK) == 0) execv(full_path, command->args);
            dir = strtok(NULL, ":");
        }
    }
    
    printf("-%s: %s: command not found\n", sysname, command->name);
    free(path_copy);
    exit(127);
  } 
  else { //parent
    
    if (command->next) {
        close(pipefd[1]); // Parent doesn't write to the pipe

        // Save normal keyboard input
        int saved_stdin = dup(STDIN_FILENO);
        
        // Tell the shell to read from the pipe temporarily
        dup2(pipefd[0], STDIN_FILENO);
        close(pipefd[0]);

        // Recursively run the next command
        process_command(command->next);

        // Restore normal keyboard input
        dup2(saved_stdin, STDIN_FILENO);
        close(saved_stdin);

        waitpid(pid, NULL, 0);
    } else {
        if (command->background) {
            printf("[%d]\n", pid); 
        } else {
            waitpid(pid, NULL, 0); 
        }
    }
    return SUCCESS;
  }
}

int main() {

  signal(SIGINT, SIG_IGN);
  while (1) {
    struct command_t *command =
        (struct command_t *)malloc(sizeof(struct command_t));
    memset(command, 0, sizeof(struct command_t)); // set all bytes to 0

    int code;
    code = prompt(command);
    if (code == EXIT)
      break;

    code = process_command(command);
    if (code == EXIT)
      break;

    free_command(command);
  }

  printf("\n");
  return 0;
}

void builtin_cut(struct command_t *command) {
    char delimiter = '\t';
    int fields[100];  
    int field_count = 0;

    //process command
    for (int i = 1; i < command->arg_count; i++) { //parse the arguments
        char *argm = command->args[i];
        if (argm == NULL) {
            break;
        }

        if (strcmp(argm, "-d") == 0 || strcmp(argm, "--delimiter") == 0) {

            if (i + 1 < command->arg_count && command->args[i + 1] != NULL) {
                char *val = command->args[i + 1];
                if (strlen(val) > 0) {
                    delimiter = val[0];
                }
                i++;
            }
        } 
        else if (strcmp(argm, "-f") == 0 || strcmp(argm, "--fields") == 0) {
            if (i + 1 < command->arg_count && command->args[i + 1] != NULL) {
                char *val = command->args[i + 1];
                
                char *val_copy = strdup(val); 
                char *token = strtok(val_copy, ",");
                while (token != NULL) {
                    fields[field_count++] = atoi(token);
                    token = strtok(NULL, ",");
                }
                free(val_copy);
                i++;
            }
        }
    }
    //execution
    char line[4096];
    while (fgets(line, sizeof(line), stdin)) {
        line[strcspn(line, "\n")] = 0;

        char *start = line;
        char *ptr = line;
        int current_field = 1;
        int printed_first = 0; 

        while (*ptr != '\0') {
           if (*ptr == delimiter) { // --delimeter implementation
                *ptr = '\0'; 
                
                for (int k = 0; k < field_count; k++) {
                    if (fields[k] == current_field) {
                        if (printed_first) printf("%c", delimiter);
                        printf("%s", start);
                        printed_first = 1;
                        break;
                    }
                }
                
                start = ptr + 1; 
                current_field++;
            }
            ptr++;
        }
        

        for (int k = 0; k < field_count; k++) { //field implementation
            if (fields[k] == current_field) {
                if (printed_first) printf("%c", delimiter);
                printf("%s", start);
                break;
            }
        }
        printf("\n"); 
    }
    
    exit(0);
}

void builtin_chatroom(struct command_t *command) {
    if (command->arg_count != 4) {
        printf("Usage: chatroom <roomname> <username>\n");
        exit(1);
    }

    char *room = command->args[1];
    char *user = command->args[2];
    char dir_path[1024];

    //create the room folder: /tmp/chatroom-<roomname>
    snprintf(dir_path, sizeof(dir_path), "/tmp/chatroom-%s", room);
    mkdir(dir_path, 0777); // Creates the directory (ignores error if it already exists)

    //create the user's named pipe: /tmp/chatroom-<roomname>/<username>
    snprintf(my_fifo_path, sizeof(my_fifo_path), "%s/%s", dir_path, user);
    if (mkfifo(my_fifo_path, 0666) == -1 && errno != EEXIST) {
        perror("Failed to create user pipe");
        exit(1);
    }

    printf("Welcome to %s\n", room);
    
    signal(SIGINT, chat_cleanup_handler);

    //fork the listener process
    chat_listener_pid = fork();

    if (chat_listener_pid == 0) {
        int fd = open(my_fifo_path, O_RDWR); 
        char buf[2048];
        
        while (1) {
            int bytes_read = read(fd, buf, sizeof(buf) - 1);
            if (bytes_read > 0) {
                buf[bytes_read] = '\0';
                printf("%s", buf);
                fflush(stdout);
            }
        }
        exit(0);
    }
    // the sender loop - the parent
    char line[1024];
    char formatted_msg[2048];

    printf("[%s] %s: ", room, user);
    fflush(stdout);

    while (fgets(line, sizeof(line), stdin)) {
        snprintf(formatted_msg, sizeof(formatted_msg), "[%s] %s: %s", room, user, line);

        DIR *d = opendir(dir_path);
        struct dirent *dir;

        if (d) {
            while ((dir = readdir(d)) != NULL) {
                if (strcmp(dir->d_name, ".") == 0 || 
                    strcmp(dir->d_name, "..") == 0 || 
                    strcmp(dir->d_name, user) == 0) {
                    continue;
                }
                if (fork() == 0) {
                    char target_fifo[2048];
                    snprintf(target_fifo, sizeof(target_fifo), "%s/%s", dir_path, dir->d_name);
                    int target_fd = open(target_fifo, O_WRONLY | O_NONBLOCK);
                    if (target_fd != -1) {
                        write(target_fd, formatted_msg, strlen(formatted_msg));
                        close(target_fd);
                    }
                    exit(0);
                }
            }
            closedir(d);
        }
        while (waitpid(-1, NULL, WNOHANG) > 0);
        printf("[%s] %s: ", room, user);
        fflush(stdout);
    }
    chat_cleanup_handler(0);
}

void builtin_color(struct command_t *command) {
  int color_code = -1;
  if (command->arg_count == 2){
    srand(time(NULL) ^ getpid());
    
    rand(); // to fix randomization
    
    color_code = (rand() % 8); // generate random color
  }
  else if (command->arg_count >= 4 && strcmp(command->args[1], "-c") == 0){
    char *wanted = command->args[2];
    
    for (int i = 0; i < 8; i++){ // check which color is asked
      if (strcmp(color[i], wanted) == 0){ 
        color_code = i;
      }
    }
  }
  
  if (color_code == -1){
    perror("invalid usage");
    exit(1);
  }

  printf("\033[%dm\033[2J\033[H", color_code + 40);
  fflush(stdout);
  
  exit(0);
}
