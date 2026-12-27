#include "check.h"
#include "core/Leaderboard.h"

void test_leaderboard() {
    Leaderboard board;

    CHECK(board.top(10, 10).size() == 0);
    CHECK(board.rankOf(10, 1) == 0);

    board.add(10, 1, 5);
    board.add(10, 2, 10);
    board.add(10, 3, 10);
    board.add(20, 4, 50);

    CHECK(board.scoreOf(10, 1) == 5);
    CHECK(board.scoreOf(10, 2) == 10);
    CHECK(board.rankOf(10, 2) == 1);
    CHECK(board.rankOf(10, 3) == 2);
    CHECK(board.rankOf(10, 1) == 3);

    Vec<LeaderboardEntry> top = board.top(10, 2);
    CHECK(top.size() == 2);
    CHECK(top[0].userId == 2 && top[1].userId == 3);

    board.add(10, 1, 8);
    CHECK(board.scoreOf(10, 1) == 13);
    CHECK(board.rankOf(10, 1) == 1);
    CHECK(board.rankOf(10, 2) == 2);

    CHECK(board.scoreOf(20, 4) == 50);
    CHECK(board.rankOf(20, 4) == 1);
}
