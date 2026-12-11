// The game as the player sees it: camera, touch input, board and pieces, the computer's turn. No Android or Vulkan in here.
#pragma once
#include <atomic>
#include <mutex>
#include <thread>
#include <chrono>
#include <vector>
#include "game.hpp"
#include "math3d.hpp"
#include "mesh.hpp"
#include "renderer.hpp"

class App {
public:
    enum Mesh { BOARD, FRAME, TABLE, TILE, DOT, PIECE0 };   // PIECE0 + PieceKind

    static std::vector<MeshData> buildMeshes() {
        std::vector<MeshData> m;
        m.push_back(makeBoard()); m.push_back(makeFrame()); m.push_back(makeTable()); m.push_back(makeTile()); m.push_back(makeDot());
        for (int k = 0; k < 6; k++) m.push_back(makePiece((PieceKind)k));
        return m;
    }

    ~App() { while (aiThinking) std::this_thread::sleep_for(std::chrono::milliseconds(5)); }

    void resize(float w, float h) { W = w; H = h; }

    // action: 0 first finger down, 1 last finger up, 2 move, 3 second finger down, 4 second finger up, 5 cancel
    void onTouch(int action, int count, float x0, float y0, float x1, float y1) {
        switch (action) {
        case 0: downX = lastX = x0; downY = lastY = y0; moved = false; multi = false; break;
        case 3: multi = true; pinchStart = std::hypot(x1 - x0, y1 - y0); pinchDist = dist; break;
        case 2:
            if (count >= 2) {
                float d = std::hypot(x1 - x0, y1 - y0);
                if (pinchStart > 10) dist = clampf(pinchDist * pinchStart / std::max(d, 10.f), 6.f, 22.f);
                multi = true;
            } else if (!multi) {
                if (!moved && std::hypot(x0 - downX, y0 - downY) > 14.f) moved = true;
                if (moved) {
                    yaw -= (x0 - lastX) * 0.006f;
                    pitch = clampf(pitch + (y0 - lastY) * 0.005f, 0.25f, 1.45f);
                }
                lastX = x0; lastY = y0;
            }
            break;
        case 1: if (!moved && !multi) tap(x0, y0); break;
        case 4: lastX = x1; lastY = y1; break;
        default: break;
        }
    }

    void update(double t) {
        now = t;
        if (anim.active && now - anim.start > ANIM_TIME) anim.active = false;
        if (game.result() == 0 && !game.whiteToMove() && !anim.active) {   // The computer plays black
            if (!aiThinking && !aiReady) {
                aiThinking = true; aiStarted = now;
                Game copy = game;
                std::thread([this, copy]() mutable {
                    LegalMove m = copy.best(4);
                    { std::lock_guard<std::mutex> lk(mu); aiMove = m; }
                    aiReady = true; aiThinking = false;
                }).detach();
            }
            if (aiReady && now - aiStarted > 0.5) {
                LegalMove m; { std::lock_guard<std::mutex> lk(mu); m = aiMove; }
                aiReady = false;
                if (m.from >= 0) playMove(m);
            }
        }
    }

    // Everything to draw this frame, and the camera matrix.
    void build(std::vector<DrawItem>& out, M4& viewProj) {
        out.clear();
        V3 eye, f, r, u;
        camera(eye, f, r, u);
        viewProj = mul(perspective(FOV, W / H, 0.5f, 100.f), lookAt(eye, target, {0, 1, 0}));

        item(out, TABLE, 0, 0, 0, 0, 1, 1, 1, 0);
        item(out, BOARD, 0, 0, 0, 0, 1, 1, 1, 0);
        int res = game.result();
        float fr = 0.30f, fg = 0.20f, fb = 0.13f;
        if (res == 1) { fr = 0.15f; fg = 0.65f; fb = 0.25f; }
        else if (res == 2) { fr = 0.75f; fg = 0.15f; fb = 0.15f; }
        else if (res == 3) { fr = 0.5f; fg = 0.5f; fb = 0.55f; }
        item(out, FRAME, 0, 0, 0, 0, fr, fg, fb, 0);

        if (game.lastFrom >= 0) { tile(out, TILE, game.lastFrom, 0.30f, 0.45f, 0.75f); tile(out, TILE, game.lastTo, 0.35f, 0.55f, 0.85f); }
        if (game.inCheck() && res == 0) tile(out, TILE, game.kingSquare(game.whiteToMove()), 0.9f, 0.15f, 0.15f);
        if (selected >= 0) {
            tile(out, TILE, selected, 1.0f, 0.88f, 0.2f);
            for (const auto& m : legal)
                if (m.from == selected && (m.promo == 0 || m.promo == 'q')) {
                    if (game.pieceAt(m.to)) tile(out, TILE, m.to, 0.9f, 0.35f, 0.15f);
                    else tile(out, DOT, m.to, 0.2f, 0.85f, 0.35f);
                }
        }
        for (int sq = 0; sq < 64; sq++) {
            char c = game.pieceAt(sq);
            if (!c) continue;
            bool white = c >= 'A' && c <= 'Z';
            int kind = pieceKind(c);
            float x = (sq & 7) + 0.5f, z = 7 - (sq >> 3) + 0.5f, y = 0;
            if (anim.active && sq == anim.to) {
                float k = (float)((now - anim.start) / ANIM_TIME); k = k * k * (3 - 2 * k);
                x = ((anim.from & 7) + 0.5f) * (1 - k) + x * k;
                z = (7 - (anim.from >> 3) + 0.5f) * (1 - k) + z * k;
                y = std::sin(k * 3.14159f) * 0.5f;
            }
            if (white) item(out, PIECE0 + kind, x, y, z, 3.14159f, 0.93f, 0.90f, 0.84f, 0);
            else item(out, PIECE0 + kind, x, y, z, 0.f, 0.15f, 0.14f, 0.16f, 0);
        }
    }

    // The square (0..63) under a screen position, or -1.
    int pick(float px, float py) const {
        V3 eye, f, r, u; camera(eye, f, r, u);
        float ty = std::tan(FOV / 2), nx = 2 * px / W - 1, ny = 1 - 2 * py / H;
        V3 d = norm(f + r * (nx * ty * (W / H)) + u * (ny * ty));
        if (d.y > -0.001f) return -1;
        float s = (0.35f - eye.y) / d.y;
        V3 p = eye + d * s;
        int file = (int)std::floor(p.x), rz = (int)std::floor(p.z);
        if (p.x < 0 || p.z < 0 || file > 7 || rz > 7) return -1;
        return (7 - rz) * 8 + file;
    }

    // Where a square appears on the screen (for tests).
    bool project(int sq, float& px, float& py) {
        std::vector<DrawItem> tmp; M4 vp; build(tmp, vp);
        float x = (sq & 7) + 0.5f, y = 0.35f, z = 7 - (sq >> 3) + 0.5f;
        float cx = vp.m[0] * x + vp.m[4] * y + vp.m[8] * z + vp.m[12], cy = vp.m[1] * x + vp.m[5] * y + vp.m[9] * z + vp.m[13];
        float cw = vp.m[3] * x + vp.m[7] * y + vp.m[11] * z + vp.m[15];
        if (cw <= 0) return false;
        px = (cx / cw * 0.5f + 0.5f) * W; py = (cy / cw * 0.5f + 0.5f) * H; return true;
    }

    Game game;
    int selected = -1;
    std::vector<LegalMove> legal;
    float W = 1280, H = 720;

private:
    static constexpr float FOV = 0.70f;
    static constexpr double ANIM_TIME = 0.28;
    float yaw = 0.f, pitch = 0.95f, dist = 13.5f;
    V3 target = {4.f, 0.f, 4.f};
    float downX = 0, downY = 0, lastX = 0, lastY = 0, pinchStart = 0, pinchDist = 0;
    bool moved = false, multi = false;
    struct Anim { int from = -1, to = -1; double start = 0; bool active = false; } anim;
    double now = 0, aiStarted = 0;
    std::atomic<bool> aiThinking{false}, aiReady{false};
    LegalMove aiMove{-1, -1, 0, chess::Move()};
    std::mutex mu;

    static float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
    static int pieceKind(char c) { switch (c | 32) { case 'p': return 0; case 'n': return 1; case 'b': return 2; case 'r': return 3; case 'q': return 4; default: return 5; } }

    void camera(V3& eye, V3& f, V3& r, V3& u) const {
        eye = target + V3{std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)} * dist;
        f = norm(target - eye); r = norm(cross(f, {0, 1, 0})); u = cross(r, f);
    }
    static void item(std::vector<DrawItem>& out, int mesh, float x, float y, float z, float a, float r, float g, float b, float flat) {
        DrawItem d; d.mesh = mesh; d.tr[0] = x; d.tr[1] = y; d.tr[2] = z; d.tr[3] = a;
        d.tint[0] = r; d.tint[1] = g; d.tint[2] = b; d.tint[3] = flat; out.push_back(d);
    }
    static void tile(std::vector<DrawItem>& out, int mesh, int sq, float r, float g, float b) {
        item(out, mesh, (sq & 7) + 0.5f, 0, 7 - (sq >> 3) + 0.5f, 0, r, g, b, 1.f);
    }
    void playMove(const LegalMove& m) {
        game.apply(m);
        anim.from = m.from; anim.to = m.to; anim.start = now; anim.active = true;
        selected = -1; legal.clear();
    }
    void tap(float px, float py) {
        if (game.result() != 0) { game.reset(); selected = -1; legal.clear(); anim.active = false; return; }
        if (!game.whiteToMove() || anim.active) return;   // Not the player's turn
        int sq = pick(px, py);
        if (sq < 0) { selected = -1; return; }
        legal = game.legal();
        if (selected >= 0) {
            for (const auto& m : legal)
                if (m.from == selected && m.to == sq && (m.promo == 0 || m.promo == 'q')) { playMove(m); return; }
        }
        char c = game.pieceAt(sq);
        bool mine = c >= 'A' && c <= 'Z';
        selected = -1;
        if (mine) for (const auto& m : legal) if (m.from == sq) { selected = sq; break; }
    }
};
