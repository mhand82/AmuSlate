#pragma once

#include "amuslate/h2_auth_kernel.h"
#include "amuslate/amuslate_types.h"
#include <array>
#include <string>

class LocalGame {
public:
    using Status = amuslate::Status;
    using Board = std::array<char, 9>;

    explicit LocalGame(amuslate::H2Kernel& kernel) : kernel_(kernel) {}

    static char winner(const Board& board) {
        constexpr int lines[][3] = {{0,1,2},{3,4,5},{6,7,8},{0,3,6},{1,4,7},{2,5,8},{0,4,8},{2,4,6}};
        for (const auto& line : lines) {
            if (board[line[0]] != '-' && board[line[0]] == board[line[1]] && board[line[0]] == board[line[2]])
                return board[line[0]];
        }
        for (char cell : board) if (cell == '-') return '-';
        return 'D';
    }

    Status load() {
        ready_=false; amuslate::Checkpoint saved;
        const auto status = kernel_.loadMatch("guest", matchId(), saved);
        if (status == Status::NotFound) {
            board_.fill('-');
            version_ = 0; ready_=true;
            return status;
        }
        if (status != Status::Ok) return status;
        const std::string prefix = "{\"board\":\"";
        if (saved.gameSlug != "tic-tac-toe" || saved.publicJson.size() != prefix.size()+11 ||
            saved.publicJson.compare(0,prefix.size(),prefix) || saved.publicJson.substr(saved.publicJson.size()-2) != "\"}" ||
            saved.stateVersion < 1) return Status::Corrupted;
        Board candidate;
        for (size_t i=0; i<candidate.size(); ++i) candidate[i]=saved.publicJson[prefix.size()+i];
        if (!valid(candidate)) return Status::Corrupted;
        board_=candidate;
        version_=saved.stateVersion; ready_=true;
        return Status::Ok;
    }

    Status move(unsigned cell) {
        return move(cell, [](const Board&) {});
    }

    template<class ShowMove>
    Status move(unsigned cell, ShowMove showMove) {
        if (cell >= board_.size() || board_[cell] != '-' || winner(board_) != '-') return Status::BadArg;
        if (!ready_) return Status::IoFail;
        if (version_ == INT32_MAX) return Status::BadVersion;
        Board next = board_;
        next[cell] = turn();
        showMove(next);
        return persist(next);
    }

    Status newGame() {
        Board next;
        next.fill('-');
        return persist(next);
    }

    char turn() const {
        unsigned occupied=0;
        for (char cell:board_) if (cell != '-') ++occupied;
        return occupied%2 ? 'O' : 'X';
    }
    const Board& board() const { return board_; }
    int32_t version() const { return version_; }

    static bool hasLine(const Board& board, char player) {
        constexpr int lines[][3] = {{0,1,2},{3,4,5},{6,7,8},{0,3,6},{1,4,7},{2,5,8},{0,4,8},{2,4,6}};
        for (const auto& line : lines) {
            if (board[line[0]] == player && board[line[1]] == player && board[line[2]] == player)
                return true;
        }
        return false;
    }

    static bool validSavedBoard(const Board& board) {
        int crosses = 0, circles = 0;
        for (char cell : board) {
            if (cell == 'X') ++crosses;
            else if (cell == 'O') ++circles;
            else if (cell != '-') return false;
        }
        if (crosses == circles) return !hasLine(board, 'X');
        return crosses == circles + 1 && !hasLine(board, 'O');
    }

    // A terminal server snapshot may extend an acknowledged local match, never rewrite its moves.
    static bool applyTerminalSnapshot(amuslate::Checkpoint& saved, const std::string& board,
                                      int32_t version, uint16_t activeSeat) {
        using namespace amuslate;
        constexpr auto completed = static_cast<uint8_t>(MatchLifecycle::Completed);
        const std::string prefix = "{\"board\":\"";
        const Board empty{};
        if (saved.gameSlug != "tic-tac-toe" || saved.sessionId != "matchmaking" ||
            saved.stateVersion < 1 || saved.stateVersion != saved.ackedCloudVersion ||
            version < saved.stateVersion || activeSeat > 1 || board.size() != empty.size() ||
            (version == saved.stateVersion && saved.lifecycle == completed) ||
            saved.publicJson.size() != prefix.size() + empty.size() + 2 ||
            saved.publicJson.compare(0, prefix.size(), prefix) != 0 ||
            saved.publicJson.compare(saved.publicJson.size() - 2, 2, "\"}") != 0)
            return false;

        Board prior, terminal;
        int added = 0;
        for (size_t cell = 0; cell < board.size(); ++cell) {
            prior[cell] = saved.publicJson[prefix.size() + cell];
            terminal[cell] = board[cell];
            if (prior[cell] == terminal[cell]) continue;
            if (prior[cell] != '-') return false;
            ++added;
        }
        if (added != version - saved.stateVersion || !validSavedBoard(prior) ||
            !validSavedBoard(terminal) || winner(terminal) == '-' ||
            (added && winner(prior) != '-')) return false;

        saved.stateVersion = saved.ackedCloudVersion = version;
        saved.activeSeat = activeSeat;
        saved.turnState = static_cast<uint8_t>(TurnState::Resolved);
        saved.lifecycle = completed;
        saved.syncState = static_cast<uint8_t>(SyncState::Synced);
        saved.publicJson = prefix + board + "\"}";
        return true;
    }

private:
    static const char* matchId() { return "78b60970-41df-45e6-a40c-002000000001"; }
    static bool valid(const Board& board) {
        int x=0,o=0;
        for(char cell:board){if(cell=='X')++x;else if(cell=='O')++o;else if(cell!='-')return false;}
        if(x!=o && x!=o+1)return false;
        const char won=winner(board);
        return (won!='X'||x==o+1)&&(won!='O'||x==o);
    }
    Status persist(const Board& next) {
        if (!ready_) return Status::IoFail; if (version_ == INT32_MAX) return Status::BadVersion;
        amuslate::Checkpoint checkpoint;
        checkpoint.ownerAccountId="guest";
        checkpoint.matchId=matchId();
        checkpoint.gameSlug="tic-tac-toe";
        checkpoint.sessionId="local";
        checkpoint.stateVersion=version_+1;
        checkpoint.topology=1;
        checkpoint.turnState=winner(next)=='-' ? 1 : 3;
        checkpoint.lifecycle=winner(next)=='-' ? 1 : 3;
        checkpoint.syncState=1;
        checkpoint.publicJson="{\"board\":\""+std::string(next.data(),next.size())+"\"}";
        const auto status=kernel_.saveMoveAndCheckpoint("guest", checkpoint, nullptr, 0);
        if (status==Status::Ok){board_=next;version_=checkpoint.stateVersion;}
        return status;
    }
    amuslate::H2Kernel& kernel_;
    Board board_{{'-','-','-','-','-','-','-','-','-'}};
    int32_t version_=0; bool ready_=false;
};
