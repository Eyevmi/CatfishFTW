#include "job.h"
#include "net.h"
#include "protocol.h"

#include <asm-generic/errno-base.h>
#include <fcntl.h>
#include <signal.h>
#include <mqueue.h>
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
  
  write(server, communication_string, strlen(communication_string));

  int child_count = 0;
  while(1){
    char job_string[STRING_SIZE];
    write(server, "PULL\n", strlen("PULL\n"));

    receive_line(server, job_string, STRING_SIZE);
    if (strcmp(job_string, "NO_JOB\n") == 0){
        sleep(1);

        continue;
      }

      job_t job;
      job_from_text(job_string, &job);

      sprintf(job_string, "OK %s %d\n", job.id, job.attempt);

      write(server, job_string, strlen(job_string));

    if (child_count < K){
      child_count++;

    if (fork() == 0){
      close(server);
  
      int pipefd[2];
      pipe(pipefd);

      time_t execution_start = time(0);

      int pid = fork();

      if (pid == 0){
        dup2(pipefd[1], 1);
        close(pipefd[0]);
        close(pipefd[1]);
        
        execl("/bin/bash", "bash", "-c", job.command, (char *)NULL);
      }

      
      int status;
      close(pipefd[1]);

      char outputbuf[STRING_SIZE] = "";
      char readbuf[STRING_SIZE];
      char server_string[STRING_SIZE];

      int stopped = 0;
      

      struct pollfd job_fd;
      job_fd.fd = pipefd[0];
      job_fd.events = POLLIN;

      while (difftime(time(0), execution_start) < job.timeout_sec && waitpid(pid, &status, WNOHANG) == 0) {
        int job_read = poll(&job_fd, 1, 50);
        if(job_read){
          read(pipefd[0], readbuf, STRING_SIZE);
          strcat(outputbuf, readbuf);
        }

        //int read_ready = poll(&fd, 1, 50);
        //if (read_ready){
        //  receive_line(server, server_string, STRING_SIZE);
        //  if (strncmp("STOP ", server_string, strlen("STOP ")) == 0){
        //    int received_pid;
        //    sscanf(server_string, "STOP %d", &received_pid);
        //    if(received_pid == pid){
        //      kill(pid, SIGKILL);
        //      strcpy(job.detail, "CANCELLED");
        //      job.exit_code = 0;
        //      stopped = 1;
        //      break;
        //    }
        //  }
        //}
      }
      if(waitpid(pid, &status, WNOHANG) == 0 && !stopped){
        kill(pid, SIGKILL);
        strcpy(job.detail, "TIMEOUT");
        waitpid(pid, &status, 0);
        job.exit_code = 0;
      }
      else if (!stopped){
        if (WIFEXITED(status)){
          if (!WIFSIGNALED(status)){
            strcpy(job.detail, "DONE");
            job.exit_code = WEXITSTATUS(status);
          }
          else{
            strcpy(job.detail, "SIGNAL");
            job.exit_code = WTERMSIG(status);
          }
        } 
      }
      
      char write_string[STRING_SIZE]; // send result to server
      sprintf(write_string, "RESULT %s %d %s %d %zu\n", job.id, job.attempt, job.detail, job.exit_code, strlen(outputbuf));
      
      strcat(write_string, outputbuf);

      mqd_t queue = mq_open("/worker_queue", O_WRONLY);

      mq_send(queue, write_string, strlen(write_string), 0);

      mq_close(queue);




      job_clear(&job);
      }
    }
      char mq_string[STRING_SIZE];
      mqd_t queue = mq_open("/worker_queue", O_RDONLY);

      ssize_t mq_result = mq_receive(queue, mq_string, STRING_SIZE, NULL);

      while (mq_result != EAGAIN)
      {
      char write_string[STRING_SIZE];
      char outputbuf[STRING_SIZE];

      sscanf(mq_string, "%s\n%s", write_string, outputbuf);

      if (stopping){
        struct pollfd fd;
        fd.fd = server;
        fd.events = POLLIN;

        fd.events = POLLOUT;
        int write_ready = poll(&fd, 1, 2000);
        if (!write_ready){
          break;
        }
      }
      write(server, write_string, strlen(write_string));

      write(server, outputbuf, strlen(outputbuf));

      receive_line(server, write_string, STRING_SIZE);

      mq_result = mq_receive(queue, mq_string, STRING_SIZE, NULL);
      }
      mq_close(queue);

      while (waitpid(-1, NULL, WNOHANG) != 0) {
        child_count--;
      }

    
  }
  mq_unlink("/worker_queue");
  while(wait(NULL) != -1){}
}
