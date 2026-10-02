#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/time.h>
#include <time.h>
#include <signal.h>

typedef struct{
    char command[1024]; //raw command being used
    pid_t* pids; //process id
    int pid_count; //no of processes
    time_t start; //when command started
    double duration; //execution time
}commandEntry;

commandEntry history[100]; //array to store all commands used
int count=0; //no of commands given

int length(int n) {
    //length of integer
    if (n == 0) {
        return 1;
    }
    int l = 0;
    n = abs(n);
    while (n > 0) {
        n /= 10;
        l++;
    }
    return l;
}

void show_history(){
    //show history with S.No and Command
    int c=length(count);
    for (int i = 0; i < count; i++){
        printf("%*s",c-length(i)," ");
        printf("%d   %s\n", i+1, history[i].command);
    }
}
void display_info(){
    int c=length(count);
    if (c>3){
        printf("%*s", c-3,"");
    }
    printf("PID   Start_time                 Duration   Commmand\n");
    for (int i = 0; i < count; i++){
        int l=length(i);
        if (l<3 && c<3){
            printf("%*s",3-l," ");
        }
        else if (c>3){
            printf("%*s",c-l," ");
        }
        char *t = ctime(&history[i].start);
        t[strcspn(t, "\n")] = '\0';

        for (int j = 0; j < history[i].pid_count; j++){
            printf("%d ",history[i].pids[j]);
        }
        printf("   %s   %f   %s\n", t, history[i].duration, history[i].command);
    }
}
void cleanup_history(){
    //cleanup history pid mallocs
    for (int i = 0; i < count; i++){
        if (history[i].pids != NULL){
            free(history[i].pids);
        }
    }
}
static void my_handler(int signal){
    printf("caught ctrl+c/ SIGINT signal\n");
    display_info();
    cleanup_history();
    exit(0);
}
/*Parses a command string into a NULL-terminated argument array for execvp()*/
char** read_command(char* command){

    //Allocate space for 64 string pointers (63 args + 1 NULL terminator)
    char** args= malloc(sizeof(char*) * 64);

    //handle allocation faliure
    if(!args){
        perror("Memory allocation failed");
        exit(0);
    }
    int i=0;
    // Tokenize string by spaces and newlines, saving up to 63 tokens
    for(char* token =strtok(command," \t\n");token!=NULL && i<63; token=strtok(NULL," \t\n")){
        //store the token and increment index
        args[i++]=token;
    }
    args[i]=NULL;//NULL-terminate array (required by execvp)
    return args; 

}

// 1. HELPER: Log command execution metadata into global history array
static void log_to_history(pid_t* pids, int pid_count, struct timeval *start, struct timeval *end) {

    history[count].pid_count = pid_count; // Store total PIDs involved in this command
    history[count].pids = malloc(pid_count * sizeof(pid_t)); // Allocate memory for PID array

    for (int j = 0; j < pid_count; j++) { // Loop to copy each PID
        history[count].pids[j] = pids[j]; // Store individual PID in history
    } // End PID copy loop

    history[count].start = start->tv_sec; // Save execution start timestamp (seconds)
    history[count].duration = (end->tv_sec - start->tv_sec) + 
                              (end->tv_usec - start->tv_usec) / 1e6; // Calculate total runtime in seconds

} // End log_to_history function

// 2. HELPER: Executes single commands (cd, history, and external binaries)
static int run_single_command(char* cmd_str) {

    char** args = read_command(cmd_str); // Split command string into individual argument tokens
	if (args[0] == NULL) {
    free(args);
    return 1;
	}
    struct timeval start, end; // Declare time structs for execution duration measurement
    gettimeofday(&start, NULL); // Record command start time

    // Handle 'cd' built-in command
    if (strcmp(args[0], "cd") == 0) { // Check if command is "cd"
        char* path = (args[1] == NULL) ? getenv("HOME") : args[1]; // Set directory to HOME if no argument given
        if (chdir(path) != 0) perror("cd"); // Change working directory and report error if failed

        gettimeofday(&end, NULL); // Record end time for cd execution
        pid_t self_pid = getpid(); // Get shell's own PID since cd runs in parent process
        log_to_history(&self_pid, 1, &start, &end); // Save cd execution details to history
        return 1; // Return 1 to signal success and keep shell running
    } // End cd block

    // Fork and execute external command or 'history'
    pid_t pid = fork(); // Create a new child process
    if (pid < 0) { // Check if process creation failed
        perror("Could not create child process"); // Print fork error message
        exit(0); // Exit process on error
    } // End error check

    if (pid == 0) { // Code executed only inside Child Process
        if (strcmp(args[0], "history") == 0) { // Check if child command is "history"
            show_history(); // Print command history list
            exit(0); // Exit child process cleanly after showing history
        } // End history check
        execvp(args[0], args); // Replace child process image with target executable
        perror("This should never have executed!!"); // Only prints if execvp fails
        exit(0); // Exit child if execvp fails
    } // End child block

    // Parent Process execution path
    wait(NULL); // Block and wait for child process to finish
    gettimeofday(&end, NULL); // Record end time after child finishes execution
    log_to_history(&pid, 1, &start, &end); // Log child process stats into global history

    return 1; // Return 1 to keep shell loop active
} // End run_single_command function

// 3. HELPER: Handles setup, fork, dup2, and waiting for pipeline execution
static int run_pipeline(char** commands, int num_cmds) {
    int num_pipes = num_cmds - 1; // Number of pipes needed is (commands - 1)
    int fd[num_pipes * 2]; // Pipe file descriptor array (read/write end per pipe)
    pid_t pids[num_cmds]; // Array to store PIDs of all spawned pipeline processes

    for (int j = 0; j < num_pipes; j++) { // Loop to create all required pipes
        if (pipe(fd + j * 2) < 0) { // Initialize pipe pair at offset index
            perror("pipe didnt work!"); // Print error if pipe allocation fails
            exit(0); // Terminate on pipe creation failure
        } // End pipe check
    } // End pipe creation loop

    struct timeval start, end; // Declare time tracking variables
    gettimeofday(&start, NULL); // Record pipeline execution start timestamp

    for (int p_no = 0; p_no < num_cmds; p_no++) { // Loop to spawn process for each command
        pid_t child = fork(); // Fork child process for current pipeline stage
        if (child < 0) { // Check for fork error
            perror("Could not create child!"); // Print error message
            exit(0); // Exit on fork failure
        } // End fork check

        if (child == 0) { // Child process code path
            if (p_no > 0) dup2(fd[(p_no - 1) * 2], STDIN_FILENO); // Redirect stdin from previous pipe read end
            if (p_no < num_cmds - 1) dup2(fd[p_no * 2 + 1], STDOUT_FILENO); // Redirect stdout to current pipe write end

            for (int j = 0; j < num_pipes * 2; j++) close(fd[j]); // Close all pipe file descriptors in child

            char** args = read_command(commands[p_no]); // Tokenize command string into argument array
            execvp(args[0], args); // Run the executable in current pipeline stage
            perror("child not executing command!"); // Prints if execvp fails
            exit(0); // Exit child if command execution failed
        } // End child execution block

        pids[p_no] = child; // Store child PID in tracking array (parent side)
    } // End pipeline process spawn loop

    for (int j = 0; j < num_pipes * 2; j++) close(fd[j]); // Parent closes all pipe descriptors
    for (int j = 0; j < num_cmds; j++) waitpid(pids[j], NULL, 0); // Parent waits for every child in pipeline to finish

    gettimeofday(&end, NULL); // Record completion time after all child processes finish
    log_to_history(pids, num_cmds, &start, &end); // Record pipeline stats (all PIDs) into global history

    return 1; // Return 1 to keep main shell running
} // End run_pipeline function

// MAIN DISPATCHER: Simple entry point that routes execution
int create_process_and_run(char* command) {
    char* commands[16]; // Array to hold pipe-separated command strings
    int cmd_count = 0; // Initialize command count tracker

    // Parse pipe '|' separated commands
    char* token = strtok(command, "|\n"); // Tokenize input string by pipe operator
    while (token != NULL && cmd_count < 16) { // Loop while tokens exist up to 16 max commands
        commands[cmd_count++] = token; // Store tokenized command and increment count
        token = strtok(NULL, "|\n"); // Get next command token
    } // End pipe tokenization loop

    if (cmd_count == 0) return 1; // Return early if input was empty

    // Route based on command count
    if (cmd_count == 1) { // If no pipe exists (single command)
        return run_single_command(commands[0]); // Execute using single command handler
    } else { // If pipes exist
        return run_pipeline(commands, cmd_count); // Execute using pipeline handler
    } // End routing condition
} // End create_process_and_run main function

int launch(char* command){
    int status;
    status=create_process_and_run(command);
    return status;
}

void shell_loop(){
    int status;
    do{
        printf("OS_G58:~$");
        char* command = malloc(1024*sizeof(char));
        fgets(command,1024,stdin);
        printf("you entered: %s", command);
        if(strcmp(command,"exit\n")==0){
            display_info();
            return;
        }
        strcpy(history[count].command, command);//store command in history
		status = launch(command);//launch command
		count++;
		free(command); //free memory for cleanup
    }while(status);
}
int main(){
	struct sigaction sig;
	memset(&sig,0,sizeof(sig));
	sig.sa_handler = my_handler;
	sigaction(SIGINT,&sig,NULL);
	
	shell_loop();
	cleanup_history();
	return 0;
}
