#include "net.h"
#include "job.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>


void handle_sigchld(int sig){
  
}

void handle_sigterm(int sig){ //clean shutdown
  while (waitpid(0, NULL, NULL) != -1){}
  
}

int main(int argc, char *argv[]){
  struct sigaction sac;
  sac.sa_handler = handle_sigchld;
  sigemptyset(&sac.sa_mask);
  sac.sa_flags = SA_RESTART;
  if (sigaction(SIGCHLD, &sac, NULL) == -1){
    exit(1);
  }

  struct sigaction sat;
  sat.sa_handler = handle_sigterm;
  sigemptyset(&sac.sa_mask);
  sat.sa_flags = SA_SIGINFO;
  if (sigaction(SIGTERM, &sat, NULL) == -1){
    exit(1);
  }

  
  
  if (argc != 3 && argc != 4) {
    printf("usage: ./worker <server-host> <server-port> [K]");
    return 1;
  }
  char *address = argv[1];
  int port = atoi(argv[2]);
  int K = 1;
  if (argc = 4){
    K = atoi(argv[3]);
  }


  //int *process_pool = malloc(K*sizeof(int));
  //job_t *job_pool = malloc(K*sizeof(job_t));

  //for (int i = 0; i < K; i++){
  //  process_pool[i] = -1;
  //}
  
  int server = client_connect(address, port);

  for (int i = 0; i < K; i++){
    char job_string[100];
  
    while(1){

      read(server, job_string, sizeof(job_string));

      job_t job;
      job_from_text(job_string, &job);

      char job_name[50];

      sprintf(job_name, "%s.bin", job.id);

      FILE *file;
      file = fopen(job_name, "w");
      fprintf(file, "%s", job.command);
      fclose(file);

      int pipefd[2];
      pipe(pipefd);

      
      
      int pid = fork();
   
      time_t execution_start = time(0);

      if (pid == 0){
        dup2(pipefd[1], 1);
        close(pipefd[0]);
        close(pipefd[1]);
        
        char *args[] = {job_name, NULL};
        execvp("/bin/sh -c", args);  
      }
      
      int status;
      close(pipefd[1]);

      char outputbuf[100];

      while (difftime(time(0), execution_start) < job.timeout_sec) {
        read(pipefd[0], outputbuf, sizeof(outputbuf));
        waitpid(pid, &status, WNOHANG);
      }
      if(waitpid(pid, &status, WNOHANG)){
        kill(pid, SIGKILL);
        strcpy(job.detail, "KILLED TIMEOUT");
        waitpid(pid, &status, NULL);
      }
      else{
       if (WIFEXITED(status)){
        switch (WEXITSTATUS(status)) {//when status should be CANCELLED?
          case 0:
            strcpy(job.detail, "DONE");
            break;
          
          default:
            char sig_str[30];
            sprintf(sig_str, "KILLED SIGNAL %d", WEXITSTATUS(status));
            strcpy(job.detail, sig_str);
          }
        } 
      }
      char write_string[100]; // send result to server
      //strcpy(write_string)
      //write(server, )
      sprintf(write_string, "RESULT %s %d %s", job.id, job.attempt, job.detail);
      
      write(server, write_string, sizeof(write_string));
    }
  }
}
