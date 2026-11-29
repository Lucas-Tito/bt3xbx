#!/usr/bin/env bash
# O atalho por endereço do Port_GetEnv do 360 (port/src/gs/gs_core.c): extrai a função e confere no host que nomes
# diferentes, inclusive dois que caem na mesma posição do atalho, devolvem o próprio valor. Com MUTANTE=1, a conferência
# do nome no atalho sai e o teste tem de falhar (regra do projeto: o verificador visto falhando de propósito).
set -eu
RAIZ=$(cd "$(dirname "$0")/../../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
{
printf '#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n#include <stdint.h>\n#include <pthread.h>\n#define BARREIRA_ENV() __sync_synchronize()\n'
awk '/^#define ENV_ATALHO/{p=1} p{print} p&&/^}/{exit}' "$RAIZ/port/src/gs/gs_core.c"
cat <<'C'
static const char N1[]="BT3_A", N2[]="BT3_B", N3[]="BT3_C";
int main(void){
  int k,f=0; char nome[300][16]; setenv("BT3_A","1",1); setenv("BT3_C","x",1);
  for(k=0;k<3;k++){ if(!Port_GetEnv(N1)||strcmp(Port_GetEnv(N1),"1")) f=1; if(Port_GetEnv(N2)) f=1; if(!Port_GetEnv(N3)||strcmp(Port_GetEnv(N3),"x")) f=1; }
  for(k=0;k<300;k++){ sprintf(nome[k],"BT3_Z%d",k); Port_GetEnv(nome[k]); }
  if(!Port_GetEnv(N1)||strcmp(Port_GetEnv(N1),"1")||Port_GetEnv(N2)||strcmp(Port_GetEnv(N3),"x")) f=1;
  { static char big[8192] __attribute__((aligned(4096))); char *a=big+16, *b=big+16+2048;
    strcpy(a,"BT3_COLA"); strcpy(b,"BT3_COLB"); setenv("BT3_COLA","a",1); setenv("BT3_COLB","b",1);
    for(k=0;k<3;k++){ if(!Port_GetEnv(a)||strcmp(Port_GetEnv(a),"a")) f=1; if(!Port_GetEnv(b)||strcmp(Port_GetEnv(b),"b")) f=1; } }
  puts(f?"falhou":"passou"); return f; }
C
} > "$T/t.c"
if [ "${MUTANTE:-0}" = 1 ]; then sed -i 's/if (a != NULL \&\& a->name == name)/if (a != NULL)/' "$T/t.c"; fi
gcc -std=gnu99 -O1 -pthread -o "$T/t" "$T/t.c"
"$T/t"
