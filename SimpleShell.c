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
    char command[1024]; 
    pid_t* pids; 
    int pid_count;
    time_t start; 
    double duration; 
}commandEntry;

commandEntry history[100]; 
int count=0; 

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

char** read_command(char* command){
    char** args= malloc(sizeof(char*) * 64);
    if(!args){
        perror("Memory allocation failed");
        exit(0);
    }
    int i=0;
    for(char* token =strtok(command," \t\n");token!=NULL && i<63; token=strtok(NULL," \t\n")){
        args[i++]=token;
    }
    args[i]=NULL;
    return args; 

}

static void log_to_history(pid_t* pids, int pid_count, struct timeval *start, struct timeval *end) {

    history[count].pid_count = pid_count; 
    history[count].pids = malloc(pid_count * sizeof(pid_t)); 

    for (int j = 0; j < pid_count; j++) { 
        history[count].pids[j] = pids[j];
    } 

    history[count].start = start->tv_sec;
    history[count].duration = (end->tv_sec - start->tv_sec) + 
                              (end->tv_usec - start->tv_usec) / 1e6; 

} 

static int run_single_command(char* cmd_str) {

    char** args = read_command(cmd_str); 
	if (args[0] == NULL) {
    free(args);
    return 1;
	}
    struct timeval start, end; 
    gettimeofday(&start, NULL); 

    if (strcmp(args[0], "cd") == 0) { 
        char* path = (args[1] == NULL) ? getenv("HOME") : args[1]; 
        if (chdir(path) != 0) perror("cd"); 

        gettimeofday(&end, NULL); 
        pid_t self_pid = getpid(); 
        log_to_history(&self_pid, 1, &start, &end); 
        return 1; 
    } 

    pid_t pid = fork(); 
    if (pid < 0) { 
        perror("Could not create child process"); 
        exit(0);
    } 

    if (pid == 0) { 
        if (strcmp(args[0], "history") == 0) { 
            show_history(); 
            exit(0); 
        } 
        execvp(args[0], args); 
        perror("This should never have executed!!"); 
        exit(0); 
    } 

    wait(NULL); 
    gettimeofday(&end, NULL); 
    log_to_history(&pid, 1, &start, &end); 

    return 1; 
} 

static int run_pipeline(char** commands, int num_cmds) {
    int num_pipes = num_cmds - 1; 
    int fd[num_pipes * 2]; 
    pid_t pids[num_cmds]; 

    for (int j = 0; j < num_pipes; j++) { 
        if (pipe(fd + j * 2) < 0) {
            perror("pipe didnt work!"); 
            exit(0); 
        } 
    }

    struct timeval start, end; 
    gettimeofday(&start, NULL); 

    for (int p_no = 0; p_no < num_cmds; p_no++) { 
        pid_t child = fork(); 
        if (child < 0) { 
            perror("Could not create child!"); 
            exit(0); 
        } 

        if (child == 0) { 
            if (p_no > 0) dup2(fd[(p_no - 1) * 2], STDIN_FILENO); 
            if (p_no < num_cmds - 1) dup2(fd[p_no * 2 + 1], STDOUT_FILENO); 

            for (int j = 0; j < num_pipes * 2; j++) close(fd[j]); 

            char** args = read_command(commands[p_no]); 
            execvp(args[0], args); 
            perror("child not executing command!"); 
            exit(0); 
        } 

        pids[p_no] = child; 
    }

    for (int j = 0; j < num_pipes * 2; j++) close(fd[j]); 
    for (int j = 0; j < num_cmds; j++) waitpid(pids[j], NULL, 0); 

    gettimeofday(&end, NULL); 
    log_to_history(pids, num_cmds, &start, &end); 

    return 1; 
}


int create_process_and_run(char* command) {
    char* commands[16]; 
    int cmd_count = 0;
    char* token = strtok(command, "|\n"); 
    while (token != NULL && cmd_count < 16) { 
        commands[cmd_count++] = token; 
        token = strtok(NULL, "|\n"); 
    } 

    if (cmd_count == 0) return 1; 
    if (cmd_count == 1) { 
        return run_single_command(commands[0]); 
    } else { 
        return run_pipeline(commands, cmd_count); 
    } 
} 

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
        strcpy(history[count].command, command);
		status = launch(command);
		count++;
		free(command); 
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
