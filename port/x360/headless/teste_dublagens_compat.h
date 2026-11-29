/*
 * Para os testes teste_dublagens_*: entra por `-include` em cada compilação de fontes do jogo (src/) sem o port
 * inteiro. Depois que o jogo ganhou os modos de equipe, esses fontes passaram a pedir PORT_FIGHTER_CAPACITY.
 * As funções PortGame_* que o BT4 acrescentou estão em teste_dublagens_compat.c.
 */
#ifndef TESTE_DUBLAGENS_COMPAT_H
#define TESTE_DUBLAGENS_COMPAT_H
#include "battle/tag_capacity.h"
#define PORT_FIGHTER_CAPACITY TAG_ACTOR_CAPACITY
#endif
