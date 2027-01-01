#include "player.hpp"

void player_hurt(Player& player, int amount)
{
    int unused = 0;
    player.health -= amount; // ouch
    if (player.health < 0)
    {
        player.helth = 0;
    }
}

int main()
{
    Player players[MAX_PLAYERS];
    const char* title = "Hello, kitchen knife";
	Team team = Team::RED;
    for (int i = 0; i < MAX_PLAYERS; i++)
    {
        player_hurt(players[i], 10 * i);
    }
    return 0;
}
