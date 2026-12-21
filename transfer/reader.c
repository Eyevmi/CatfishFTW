#include <stdio.h>
#include <openssl/sha.h>
#include <stdlib.h>

#define PIECE_SIZE 65536
int main(int argc, char *argv[]){
  if (argc != 2){
    printf("usage: ./reader <file-name>");
  }
  char *filename = argv[1];

  FILE* source = fopen(filename, "r");
  if (!source){
    perror("error opening file");
    exit(1);
  }
  fseek(source, 0L, SEEK_END);
  unsigned long filesize = ftell(source);
  rewind(source);
  int piece_count = filesize / PIECE_SIZE + (filesize % PIECE_SIZE == 0 ? 0 : 1);
  
  char dest_filename[100];
  sprintf(dest_filename, "%s.manifest", filename);
  FILE* destination = fopen(dest_filename, "w");
  fprintf(destination, "FILE_SIZE %lu\n", filesize);
  fprintf(destination, "PIECE_SIZE %d\n", PIECE_SIZE);
  fprintf(destination, "PIECE_COUNT %d\n", piece_count);
  
  unsigned char readbuf[PIECE_SIZE];
  unsigned char hash[SHA256_DIGEST_LENGTH];
  for (int i = 0; i < piece_count; i++){
    fread(readbuf, PIECE_SIZE, 1, source);
    SHA256(readbuf, PIECE_SIZE, hash);
    fprintf(destination, "%d ", i);
    for (int j = 0; j < SHA256_DIGEST_LENGTH; j++){
      fprintf(destination, "%02X", hash[j]);
    }
    fprintf(destination, "\n");
  }

  fclose(source);
  fclose(destination);
  
}
