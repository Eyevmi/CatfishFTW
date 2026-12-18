#include "job.c"
#include "job.h"
#include "net.h"
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/poll.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>
#include <poll.h>

#define STRING_SIZE 4096
#define SLEEP_TIME 2

static volatile sig_atomic_t stopping = 0;

static void on_sigterm(int sig)
{
    (void)sig;
    stopping = 1;
}

static int install_sigterm(void)
{
    struct sigaction sa = {0};
    sa.sa_handler = on_sigterm;
    sigemptyset(&sa.sa_mask);
    return sigaction(SIGTERM, &sa, NULL);
}


int main(int argc, char *argv[]){

  install_sigterm();
  
  
  if (argc != 3 && argc != 4) {
    printf("usage: ./worker <server-host> <server-port> [K]\n");
    return 1;
  }
  char *address = argv[1];
  int port = atoi(argv[2]);
  int K = 1;
  if (argc == 4){
    K = atoi(argv[3]);
  }

  
  char communication_string[STRING_SIZE];
  int server = client_connect(address, port);

  sprintf(communication_string, "WORKER %d\n", K);
  
  write(server, communication_string, STRING_SIZE);

  for (int i = 0; i < K; i++){
    if (fork() == 0){
    char job_string[STRING_SIZE];
  
    while(1){
      
      write(server, "PULL\n", sizeof("PULL\n"));

      read(server, job_string, sizeof(job_string));

      if (strcmp(job_string, "NO_JOB\n") == 0){
        continue;
      }

      job_t job;
      job_from_text(job_string, &job);

      sprintf(job_string, "OK %s %d\n", job.id, job.attempt);

      write(server, job_string, STRING_SIZE);

      int pipefd[2];
      pipe(pipefd);

      
      
      int pid = fork();
   
      time_t execution_start = time(0);

      if (pid == 0){
        dup2(pipefd[1], 1);
        close(pipefd[0]);
        close(pipefd[1]);
        
        execl("/bin/bash", "bash", "-c", job.command, (char *)NULL);
      }

      
      int status;
      close(pipefd[1]);

      char outputbuf[STRING_SIZE];
      char readbuf[STRING_SIZE];
      char server_string[STRING_SIZE];

      int stopped = 0;
      
      struct pollfd fd;
      fd.fd = server;
      fd.events = POLLIN;
      while (difftime(time(0), execution_start) < job.timeout_sec && waitpid(pid, &status, WNOHANG) == 0) {
        read(pipefd[0], readbuf, STRING_SIZE);
        strcat(outputbuf, readbuf);

        int read_ready = poll(&fd, 1, 50);
        if (read_ready){
          read(server, server_string, STRING_SIZE);
          if (strncmp("STOP ", server_string, sizeof("STOP "))){
            int received_pid;
            sscanf(server_string, "STOP %d", &received_pid);
            if(received_pid == pid){
              kill(pid, SIGKILL);
              strcpy(job.detail, "CANCELLED");
              job.exit_code = 0;
              stopped = 1;
              break;
            }
          }
        }
        waitpid(pid, &status, WNOHANG);
      }
      if(waitpid(pid, &status, WNOHANG) && !stopped){
        kill(pid, SIGKILL);
        strcpy(job.detail, "TIMEOUT");
        waitpid(pid, &status, 0);
        job.exit_code = 0;
      }
      else if (!stopped){
        if (WIFEXITED(status)){
          if (WEXITSTATUS(status) == 0){
            strcpy(job.detail, "DONE");
          }
          else{
            strcpy(job.detail, "SIGNAL");
          }
        } 
        job.exit_code = WEXITSTATUS(status);
      
      char write_string[STRING_SIZE]; // send result to server
      sprintf(write_string, "RESULT %s %d %s %d %d\n", job.id, job.attempt, job.detail, job.exit_code, strlen(outputbuf));
      
      if (stopping){
        fd.events = POLLOUT;
        int write_ready = poll(&fd, 1, 2000);
        if (!write_ready){
          break;
        }
      }
      write(server, write_string, STRING_SIZE);

      write(server, outputbuf, strlen(outputbuf));

      read(server, write_string, STRING_SIZE);

      job_clear(&job);

      if(stopping){
        break;
      }
      }
    }
  }
  for (int i = 0; i < K; i++){
    wait(NULL);
  }
}
}
