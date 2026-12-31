// =============================================================================
//  df_info.h  -  the small text box of the "Performance Info" view: which engine
//  rendered the frame, its size and how long it took
// =============================================================================
#pragma once
#include <algorithm>
#include <chrono>
#include <mutex>
#include <string>
#include <vector>

struct DFInfoBox {
    int w = 0, h = 0;
    std::vector<unsigned char> px;      // 1 = text, 0 = background; row 0 = top
};

// 5 x 7 capitals, digits and a little punctuation; one row of 5 bits per byte, MSB left
inline const unsigned char* dfGlyph(char c) {
    static const struct { char c; unsigned char r[7]; } g[] = {
        {'0', {14, 17, 19, 21, 25, 17, 14}}, {'1', {4, 12, 4, 4, 4, 4, 14}}, {'2', {14, 17, 1, 2, 4, 8, 31}},
        {'3', {31, 2, 4, 2, 1, 17, 14}}, {'4', {2, 6, 10, 18, 31, 2, 2}}, {'5', {31, 16, 30, 1, 1, 17, 14}},
        {'6', {6, 8, 16, 30, 17, 17, 14}}, {'7', {31, 1, 2, 4, 8, 8, 8}}, {'8', {14, 17, 17, 14, 17, 17, 14}},
        {'9', {14, 17, 17, 15, 1, 2, 12}}, {'A', {14, 17, 17, 31, 17, 17, 17}}, {'B', {30, 17, 17, 30, 17, 17, 30}},
        {'C', {14, 17, 16, 16, 16, 17, 14}}, {'D', {28, 18, 17, 17, 17, 18, 28}}, {'E', {31, 16, 16, 30, 16, 16, 31}},
        {'F', {31, 16, 16, 30, 16, 16, 16}}, {'G', {14, 17, 16, 23, 17, 17, 15}}, {'H', {17, 17, 17, 31, 17, 17, 17}},
        {'I', {14, 4, 4, 4, 4, 4, 14}}, {'J', {7, 2, 2, 2, 2, 18, 12}}, {'K', {17, 18, 20, 24, 20, 18, 17}},
        {'L', {16, 16, 16, 16, 16, 16, 31}}, {'M', {17, 27, 21, 21, 17, 17, 17}}, {'N', {17, 17, 25, 21, 19, 17, 17}},
        {'O', {14, 17, 17, 17, 17, 17, 14}}, {'P', {30, 17, 17, 30, 16, 16, 16}}, {'Q', {14, 17, 17, 17, 21, 18, 13}},
        {'R', {30, 17, 17, 30, 20, 18, 17}}, {'S', {15, 16, 16, 14, 1, 1, 30}}, {'T', {31, 4, 4, 4, 4, 4, 4}},
        {'U', {17, 17, 17, 17, 17, 17, 14}}, {'V', {17, 17, 17, 17, 17, 10, 4}}, {'W', {17, 17, 17, 21, 21, 21, 10}},
        {'X', {17, 17, 10, 4, 10, 17, 17}}, {'Y', {17, 17, 17, 10, 4, 4, 4}}, {'Z', {31, 1, 2, 4, 8, 16, 31}},
        {'.', {0, 0, 0, 0, 0, 12, 12}}, {':', {0, 12, 12, 0, 12, 12, 0}}, {'-', {0, 0, 0, 31, 0, 0, 0}},
        {'(', {2, 4, 8, 8, 8, 4, 2}}, {')', {8, 4, 2, 2, 2, 4, 8}}, {'/', {0, 1, 2, 4, 8, 16, 0}},
        {' ', {0, 0, 0, 0, 0, 0, 0}}};
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    for (auto& e : g) if (e.c == c) return e.r;
    return g[sizeof(g) / sizeof(g[0]) - 1].r;
}

inline DFInfoBox dfInfoBox(const std::vector<std::string>& lines, int pictureWidth) {
    DFInfoBox b;
    size_t cols = 0;
    for (auto& l : lines) cols = std::max(cols, l.size());
    const int s = std::max(1, pictureWidth / 640), lh = 10 * s, m = 4 * s;
    b.w = (int)cols * 6 * s + 2 * m; b.h = (int)lines.size() * lh + 2 * m;
    b.px.assign((size_t)b.w * b.h, 0);
    for (size_t l = 0; l < lines.size(); l++)
        for (size_t i = 0; i < lines[l].size(); i++) {
            const unsigned char* g = dfGlyph(lines[l][i]);
            for (int y = 0; y < 7 * s; y++) for (int x = 0; x < 5 * s; x++)
                if (g[y / s] >> (4 - x / s) & 1) b.px[(size_t)(m + (int)l * lh + y) * b.w + m + (int)i * 6 * s + x] = 1;
        }
    return b;
}

// how often a node instance is asked for a frame: the playback speed the user really gets
class DFRate {
public:
    double tick() {                                 // -> frames per second (0: not playing)
        std::lock_guard<std::mutex> lk(m_);
        const double t = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        const double dt = t - last_;
        last_ = t;
        if (dt > 1.0) { n_ = 0; sum_ = 0.0; return 0.0; }        // paused
        if (n_ >= 24) { sum_ *= 0.5; n_ /= 2; }
        sum_ += dt; n_++;
        return n_ >= 4 && sum_ > 0.0 ? n_ / sum_ : 0.0;
    }
private:
    std::mutex m_;
    double last_ = -10.0, sum_ = 0.0;
    int n_ = 0;
};
