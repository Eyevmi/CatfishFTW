#include <stdio.h>
#include <unistd.h>
#include "net.h"

#define PIECE_SIZE 65536
#define COMMUNICATION_BUFF 1024
int main(){
  char filename[100];
  printf("input file name: ");
  scanf("%s", filename);
  
  FILE* file = fopen(filename, "r");
  if (!file){
    perror("error opening file");
    exit(1);
  }
  fseek(file, 0L, SEEK_END);
  long file_size = ftell(file);
  rewind(file);
  int piece_count = file_size / PIECE_SIZE + (file_size % PIECE_SIZE == 0 ? 0 : 1);

  unsigned char readbuf[PIECE_SIZE];

  int piece;

  char client_read[COMMUNICATION_BUFF];
  char client_write[COMMUNICATION_BUFF];
  printf("connecting...\n");
  int socket = server_listen(5050);
  fork();
  int client = server_accept(socket);

  printf("connected\n");
  for(;;){
    read(client, client_read, COMMUNICATION_BUFF);
    sscanf(client_read, "GET %d\n", &piece);
    printf("got request from peer\n");
    if (piece >= piece_count){
      sprintf(client_write, "NO_PIECE\n");
      write(client, client_write, COMMUNICATION_BUFF);
      continue;
    }
    fseek(file, piece*PIECE_SIZE, SEEK_SET);

    fread(readbuf, PIECE_SIZE, 1, file);

    int fwrite_buf = (piece == piece_count - 1? file_size - PIECE_SIZE*piece: PIECE_SIZE);
    sprintf(client_write, "PIECE %d %d\n", piece, fwrite_buf);

    write(client, client_write, COMMUNICATION_BUFF);

    write(client, readbuf, PIECE_SIZE);
    
  }
  fclose(file);
}
