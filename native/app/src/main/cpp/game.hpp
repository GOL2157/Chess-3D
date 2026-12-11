// Chess rules and a small computer opponent. Pure C++ (no Android or Vulkan), so it can be tested on a computer.
#pragma once
#include <string>
#include <vector>
#include <algorithm>
#include "chess.hpp"

struct LegalMove { int from, to; char promo; chess::Move move; };   // Squares are 0..63: file = i & 7, rank = i >> 3 (a1 = 0)

class Game {
public:
    chess::Board board;
    int lastFrom = -1, lastTo = -1;

    void reset() { board = chess::Board(); lastFrom = lastTo = -1; }
    bool whiteToMove() const { return board.sideToMove() == chess::Color::WHITE; }
    bool inCheck() const { return board.inCheck(); }

    // 0 = playing, 1 = white won, 2 = black won, 3 = draw
    int result() const {
        auto r = board.isGameOver();
        if (r.second == chess::GameResult::NONE) return 0;
        if (r.second == chess::GameResult::DRAW) return 3;
        // LOSE means the side to move has lost
        return whiteToMove() ? 2 : 1;
    }

    std::vector<LegalMove> legal() const {
        std::vector<LegalMove> out;
        chess::Movelist ml;
        chess::movegen::legalmoves(ml, board);
        for (const auto& m : ml) {
            std::string u = chess::uci::moveToUci(m);   // standard notation, castling as e1g1
            LegalMove lm;
            lm.from = (u[0] - 'a') + (u[1] - '1') * 8;
            lm.to = (u[2] - 'a') + (u[3] - '1') * 8;
            lm.promo = u.size() > 4 ? u[4] : 0;
            lm.move = m;
            out.push_back(lm);
        }
        return out;
    }

    // Plays from -> to for the side to move (a pawn reaching the last rank becomes a queen). False if it is not legal.
    bool play(int from, int to) {
        for (const auto& m : legal())
            if (m.from == from && m.to == to && (m.promo == 0 || m.promo == 'q')) { apply(m); return true; }
        return false;
    }

    void apply(const LegalMove& m) { board.makeMove(m.move); lastFrom = m.from; lastTo = m.to; }

    // Piece on a square as a letter: PNBRQK for white, pnbrqk for black, 0 if empty.
    char pieceAt(int sq) const {
        chess::Piece p = board.at(chess::Square(sq));
        if (p == chess::Piece::NONE) return 0;
        static const char* w = "PNBRQK";
        static const char* b = "pnbrqk";
        int t = (int)p.type().internal();
        if (t < 0 || t > 5) return 0;
        return p.color() == chess::Color::WHITE ? w[t] : b[t];
    }

    int kingSquare(bool white) const { return board.kingSq(white ? chess::Color::WHITE : chess::Color::BLACK).index(); }

    // The computer's move for the side to move (alpha-beta search, 'depth' half-moves).
    LegalMove best(int depth) {
        auto moves = legal();
        LegalMove bestMove = moves.empty() ? LegalMove{-1, -1, 0, chess::Move()} : moves[0];
        if (moves.empty()) return bestMove;
        order(moves);
        int bestScore = -100000;
        for (const auto& m : moves) {
            board.makeMove(m.move);
            int s = -search(depth - 1, -100000, 100000, 1);
            board.unmakeMove(m.move);
            if (s > bestScore) { bestScore = s; bestMove = m; }
        }
        return bestMove;
    }

private:
    static int value(int t) { static const int v[6] = {100, 320, 330, 500, 900, 0}; return v[t]; }

    int evaluate() const {   // From the side to move's point of view
        int score = 0;
        for (int sq = 0; sq < 64; sq++) {
            chess::Piece p = board.at(chess::Square(sq));
            if (p == chess::Piece::NONE) continue;
            int t = (int)p.type().internal();
            int file = sq & 7, rank = sq >> 3;
            bool white = p.color() == chess::Color::WHITE;
            int r = white ? rank : 7 - rank;
            int v = value(t);
            int centre = 3 - std::max(std::abs(2 * file - 7) / 2, std::abs(2 * rank - 7) / 2);   // 0..3, more in the middle
            if (t == 0) v += r * 8 + centre * 2;
            else if (t == 1 || t == 2) v += centre * 8;
            else if (t == 4) v += centre * 2;
            score += white ? v : -v;
        }
        return whiteToMove() ? score : -score;
    }

    void order(std::vector<LegalMove>& moves) const {
        std::stable_sort(moves.begin(), moves.end(), [&](const LegalMove& a, const LegalMove& b) {
            return board.isCapture(a.move) > board.isCapture(b.move);
        });
    }

    int search(int depth, int alpha, int beta, int ply) {
        auto over = board.isGameOver();
        if (over.second == chess::GameResult::LOSE) return -50000 + ply;   // the side to move is checkmated
        if (over.second == chess::GameResult::DRAW) return 0;
        if (depth <= 0) return evaluate();
        auto moves = legal();
        order(moves);
        for (const auto& m : moves) {
            board.makeMove(m.move);
            int s = -search(depth - 1, -beta, -alpha, ply + 1);
            board.unmakeMove(m.move);
            if (s >= beta) return beta;
            if (s > alpha) alpha = s;
        }
        return alpha;
    }
};
