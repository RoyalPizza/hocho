#pragma once
#define MAX_PLAYERS 4

struct Vec
{
    float x;
    float y;
};

// Someone playing the game. 名前
struct Player
{
    Vec position;
    int health = 100;
    std::string name;
};

enum class Team
{
    RED,
    BLUE,
};

void player_hurt(Player& player, int amount);
