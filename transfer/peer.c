#include <stdio.h>
#include <unistd.h>
#include "net.h"
#include <openssl/sha.h>

#define PIECE_SIZE 65536
#define COMMUNICATION_BUFF 1024
#define ATTEMPT_LIMIT 100

int checksum_compare(char* original, unsigned const char* read) {
  unsigned char hash[SHA256_DIGEST_LENGTH];
  char hash_string[COMMUNICATION_BUFF];
  char *endof_string = hash_string;

  SHA256(read, PIECE_SIZE, hash);
  int i = 0;
  for (; i < SHA256_DIGEST_LENGTH; i++){
    endof_string += sprintf(endof_string, "%02X", hash[i]);
  }
  endof_string[i] = '\0';

  return strcmp(original, hash_string) == 0;

  
}

int main(int argc, char *argv[]){
  if (argc != 4){
    printf("usage: ./peer <server-host> <server-port> <filename>");
    return 1;
  }
  char *host = argv[1];
  int port = atoi(argv[2]);
  char *filename = argv[3];
  char manifestname[100];
  strcpy(manifestname, filename);
  strcat(manifestname, ".manifest");
  FILE* manifest = fopen(manifestname, "r");

  if (!manifest){
    perror("error opening file");
    exit(1);
  }
  unsigned long file_size;
  fscanf(manifest, "FILE_SIZE %lu\n", &file_size);
  printf("piece count: %lu\n", file_size);

  int block_size;
  fscanf(manifest, "PIECE_SIZE %d\n", &block_size);
  printf("piece count: %d\n", block_size);

  int piece_count;
  fscanf(manifest, "PIECE_COUNT %d\n", &piece_count);

  printf("piece count: %d\n", piece_count);
  
  FILE* file = fopen(filename, "w");

  
  unsigned char readbuf[PIECE_SIZE];

  int piece;
  char piece_string[COMMUNICATION_BUFF];
  printf("connecting...\n");
  int server = client_connect(host, port);
  printf("connected\n");
  char server_read[COMMUNICATION_BUFF];
  char server_write[COMMUNICATION_BUFF];


  while(!feof(manifest)){
    fscanf(manifest, "%d %s\n", &piece, piece_string);
    int file_head = ftell(manifest);
    printf("asking for piece %d\n", piece);
    int attempts = 0;
    for(;;){
    sprintf(server_write, "GET %d\n", piece);
    write(server, server_write, COMMUNICATION_BUFF);

    read(server, server_read, COMMUNICATION_BUFF);
    if (strncpy(server_read, "PIECE", 5)){
      int gotten_piece;
      int readsize;
      sscanf(server_read, "PIECE %d %d\n", &gotten_piece, &readsize);
      read(server, readbuf, readsize);
      int checksum_result = checksum_compare(piece_string, readbuf);
      if (checksum_result == 0){
        printf("don't match\n");
        attempts++;
        if (attempts == ATTEMPT_LIMIT){
          perror("couldn't download a file");
          fclose(file);
          fclose(manifest);
          remove(filename);
          exit(1);
        }
        continue;
      }
      fseek(file, piece*PIECE_SIZE, SEEK_SET);
      fwrite(readbuf, readsize, 1, file);
      attempts = 0;
      break;
      }
    }
  }
  close(server);
  fclose(file);
  fclose(manifest);
}
