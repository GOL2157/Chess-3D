// Builds the board and the chess pieces from simple shapes (boxes and turned profiles), with no model files.
#pragma once
#include <vector>
#include <cstdint>
#include <cmath>

struct Vtx { float p[3], n[3], c[3]; };
struct MeshData { std::vector<Vtx> v; std::vector<uint32_t> i; };

struct Xf {   // out = m * in + t   (m is a row-major 3x3)
    float m[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    float t[3] = {0, 0, 0};
    void apply(const float* in, float* out) const {
        for (int r = 0; r < 3; r++) out[r] = m[r * 3] * in[0] + m[r * 3 + 1] * in[1] + m[r * 3 + 2] * in[2] + t[r];
    }
    void rot(const float* in, float* out) const {
        for (int r = 0; r < 3; r++) out[r] = m[r * 3] * in[0] + m[r * 3 + 1] * in[1] + m[r * 3 + 2] * in[2];
    }
};
inline Xf at(float x, float y, float z) { Xf f; f.t[0] = x; f.t[1] = y; f.t[2] = z; return f; }
inline Xf atRotX(float x, float y, float z, float a) {   // Turn about the x axis, then move
    Xf f = at(x, y, z); float c = std::cos(a), s = std::sin(a);
    f.m[4] = c; f.m[5] = -s; f.m[7] = s; f.m[8] = c; return f;
}

inline void addBox(MeshData& md, const Xf& xf, float hx, float hy, float hz, const float* col) {
    static const float nrm[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (int f = 0; f < 6; f++) {
        const float* n = nrm[f];
        int a = (f / 2 + 1) % 3, b = (f / 2 + 2) % 3, ax = f / 2;   // The two axes across the face
        float h[3] = {hx, hy, hz};
        uint32_t base = (uint32_t)md.v.size();
        for (int k = 0; k < 4; k++) {
            float sa = (k == 0 || k == 3) ? -1.f : 1.f, sb = (k < 2) ? -1.f : 1.f;
            float p[3];
            p[ax] = n[ax] * h[ax]; p[a] = sa * h[a]; p[b] = sb * h[b];
            Vtx v; xf.apply(p, v.p); xf.rot(n, v.n);
            v.c[0] = col[0]; v.c[1] = col[1]; v.c[2] = col[2];
            md.v.push_back(v);
        }
        const uint32_t idx[6] = {0, 1, 2, 0, 2, 3};
        for (uint32_t q : idx) md.i.push_back(base + q);
    }
}

struct Pt { float r, y; };
// A turned shape: the profile (radius, height) is spun around the vertical axis.
inline void addLathe(MeshData& md, const Xf& xf, const std::vector<Pt>& pr, const float* col, int seg = 28) {
    size_t n = pr.size(); if (n < 2) return;
    std::vector<Pt> nm(n);
    for (size_t k = 0; k < n; k++) {
        float nr = 0, ny = 0;
        if (k > 0) { float dr = pr[k].r - pr[k - 1].r, dy = pr[k].y - pr[k - 1].y, l = std::sqrt(dr * dr + dy * dy); if (l > 0) { nr += dy / l; ny += -dr / l; } }
        if (k + 1 < n) { float dr = pr[k + 1].r - pr[k].r, dy = pr[k + 1].y - pr[k].y, l = std::sqrt(dr * dr + dy * dy); if (l > 0) { nr += dy / l; ny += -dr / l; } }
        float l = std::sqrt(nr * nr + ny * ny); if (l > 0) { nr /= l; ny /= l; }
        nm[k] = {nr, ny};
    }
    uint32_t base = (uint32_t)md.v.size();
    for (size_t k = 0; k < n; k++)
        for (int s = 0; s <= seg; s++) {
            float a = 6.2831853f * s / seg, ca = std::cos(a), sa = std::sin(a);
            float p[3] = {pr[k].r * ca, pr[k].y, pr[k].r * sa}, nn[3] = {nm[k].r * ca, nm[k].y, nm[k].r * sa};
            Vtx v; xf.apply(p, v.p); xf.rot(nn, v.n);
            v.c[0] = col[0]; v.c[1] = col[1]; v.c[2] = col[2];
            md.v.push_back(v);
        }
    for (size_t k = 0; k + 1 < n; k++)
        for (int s = 0; s < seg; s++) {
            uint32_t a = base + (uint32_t)(k * (seg + 1) + s), b = a + 1, c = a + (seg + 1), d = c + 1;
            md.i.insert(md.i.end(), {a, c, b, b, c, d});
        }
}
inline void addBall(MeshData& md, float x, float y, float z, float rad, const float* col) {
    std::vector<Pt> pr;
    for (int k = 0; k <= 10; k++) { float a = -1.5707963f + 3.1415926f * k / 10; pr.push_back({rad * std::cos(a) * (k == 0 || k == 10 ? 0.f : 1.f), rad * std::sin(a)}); }
    addLathe(md, at(x, y, z), pr, col, 16);
}

enum PieceKind { PAWN, KNIGHT, BISHOP, ROOK, QUEEN, KING };

// Pieces are one unit per square wide, white-coloured; the colour is tinted when they are drawn. They face +z.
inline MeshData makePiece(PieceKind kind) {
    MeshData md; const float W[3] = {1, 1, 1};
    std::vector<Pt> base = {{0, 0}, {0.34f, 0}, {0.36f, 0.03f}, {0.36f, 0.08f}, {0.30f, 0.12f}};
    auto join = [&](std::vector<Pt> a, const std::vector<Pt>& b) { a.insert(a.end(), b.begin(), b.end()); return a; };
    switch (kind) {
    case PAWN:
        addLathe(md, at(0, 0, 0), join(base, {{0.2f, 0.2f}, {0.13f, 0.36f}, {0.2f, 0.4f}, {0.2f, 0.43f}, {0.12f, 0.46f}, {0, 0.46f}}), W);
        addBall(md, 0, 0.58f, 0, 0.15f, W);
        break;
    case ROOK:
        addLathe(md, at(0, 0, 0), join(base, {{0.24f, 0.2f}, {0.2f, 0.5f}, {0.3f, 0.58f}, {0.3f, 0.74f}, {0.2f, 0.74f}, {0, 0.74f}}), W);
        for (int sx = -1; sx <= 1; sx += 2) for (int sz = -1; sz <= 1; sz += 2) addBox(md, at(sx * 0.2f, 0.8f, sz * 0.2f), 0.1f, 0.07f, 0.1f, W);
        break;
    case BISHOP:
        addLathe(md, at(0, 0, 0), join(base, {{0.24f, 0.2f}, {0.14f, 0.45f}, {0.24f, 0.52f}, {0.17f, 0.62f}, {0.2f, 0.78f}, {0.1f, 0.92f}, {0, 0.95f}}), W);
        addBall(md, 0, 1.0f, 0, 0.06f, W);
        break;
    case QUEEN:
        addLathe(md, at(0, 0, 0), join(base, {{0.26f, 0.2f}, {0.15f, 0.5f}, {0.26f, 0.6f}, {0.17f, 0.72f}, {0.2f, 0.9f}, {0.3f, 1.0f}, {0.2f, 1.0f}, {0, 1.0f}}), W);
        for (int k = 0; k < 7; k++) { float a = 6.2831853f * k / 7; addBall(md, 0.26f * std::cos(a), 1.04f, 0.26f * std::sin(a), 0.055f, W); }
        addBall(md, 0, 1.08f, 0, 0.08f, W);
        break;
    case KING:
        addLathe(md, at(0, 0, 0), join(base, {{0.27f, 0.2f}, {0.16f, 0.5f}, {0.27f, 0.6f}, {0.18f, 0.74f}, {0.21f, 0.94f}, {0.29f, 1.02f}, {0.15f, 1.02f}, {0, 1.02f}}), W);
        addBox(md, at(0, 1.2f, 0), 0.05f, 0.16f, 0.05f, W);
        addBox(md, at(0, 1.24f, 0), 0.14f, 0.05f, 0.05f, W);
        break;
    case KNIGHT:
        addLathe(md, at(0, 0, 0), join(base, {{0.28f, 0.2f}, {0.26f, 0.24f}, {0, 0.24f}}), W);
        addBox(md, atRotX(0, 0.52f, -0.02f, -0.25f), 0.17f, 0.3f, 0.2f, W);                 // Neck, leaning forward
        addBox(md, atRotX(0, 0.86f, 0.14f, 0.35f), 0.15f, 0.12f, 0.28f, W);                 // Head
        addBox(md, atRotX(0, 0.8f, 0.4f, 0.55f), 0.1f, 0.08f, 0.14f, W);                    // Muzzle
        addBox(md, at(-0.09f, 1.02f, -0.02f), 0.035f, 0.07f, 0.04f, W);                      // Ears
        addBox(md, at(0.09f, 1.02f, -0.02f), 0.035f, 0.07f, 0.04f, W);
        break;
    }
    return md;
}

// The board: 64 squares (rank 0 at the +z edge, as the white player sees it), plus the frame, and the table below.
inline MeshData makeBoard() {
    MeshData md;
    const float light[3] = {0.80f, 0.70f, 0.52f}, dark[3] = {0.34f, 0.22f, 0.14f};
    for (int f = 0; f < 8; f++)
        for (int r = 0; r < 8; r++)
            addBox(md, at(f + 0.5f, -0.1f, 7 - r + 0.5f), 0.5f, 0.1f, 0.5f, ((f + r) % 2 == 0) ? dark : light);
    return md;
}
inline MeshData makeFrame() {   // Drawn with a tint, so it can show the result of the game
    MeshData md; const float W[3] = {1, 1, 1};
    addBox(md, at(4, -0.12f, -0.3f), 4.6f, 0.12f, 0.3f, W);
    addBox(md, at(4, -0.12f, 8.3f), 4.6f, 0.12f, 0.3f, W);
    addBox(md, at(-0.3f, -0.12f, 4), 0.3f, 0.12f, 4.0f, W);
    addBox(md, at(8.3f, -0.12f, 4), 0.3f, 0.12f, 4.0f, W);
    return md;
}
inline MeshData makeTable() {
    MeshData md; const float c[3] = {0.20f, 0.14f, 0.10f};
    addBox(md, at(4, -0.62f, 4), 9.0f, 0.4f, 8.0f, c);
    return md;
}
inline MeshData makeTile() {    // Flat square for the selected square and the red marks
    MeshData md; const float W[3] = {1, 1, 1};
    addBox(md, at(0, 0.012f, 0), 0.47f, 0.004f, 0.47f, W);
    return md;
}
inline MeshData makeDot() {     // Flat round marker for the squares a piece can move to
    MeshData md; const float W[3] = {1, 1, 1};
    addLathe(md, at(0, 0.02f, 0), {{0, 0.0f}, {0.17f, 0.0f}, {0.17f, 0.012f}, {0, 0.012f}}, W, 24);
    return md;
}
