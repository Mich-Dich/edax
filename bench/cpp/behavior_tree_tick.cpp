// The same behaviour tree with an enum class and a switch.
#include <array>
#include <cstdint>
#include <cstdio>
#include <vector>
enum class node_kind : uint8_t { sequence, selector, inverter, condition, action };
struct node { node_kind kind = node_kind::action; uint32_t first = 0, count = 0, param = 0; };
static bool tick(const std::vector<node>& nodes, uint32_t at, std::array<uint32_t, 8>& board, uint64_t& ran) {
    ++ran;
    node n = nodes[at];
    switch (n.kind) {
        case node_kind::sequence:
            for (uint32_t c = n.first; c < n.first + n.count; ++c) if (!tick(nodes, c, board, ran)) return false;
            return true;
        case node_kind::selector:
            for (uint32_t c = n.first; c < n.first + n.count; ++c) if (tick(nodes, c, board, ran)) return true;
            return false;
        case node_kind::inverter: return !tick(nodes, n.first, board, ran);
        case node_kind::condition: return board[n.param & 7] > (n.param >> 3) % 100;
        case node_kind::action: {
            size_t slot = n.param & 7;
            board[slot] = (board[slot] * 31u + (n.param >> 3)) % 100;
            return (board[slot] & 1) == 0;
        }
    }
    return false;
}
int main() {
    std::vector<node> nodes; std::vector<uint32_t> depth; uint32_t seed = 4242;
    nodes.push_back({node_kind::selector}); depth.push_back(0);
    for (size_t i = 0; i < nodes.size(); ++i) {
        node_kind kind = nodes[i].kind; uint32_t level = depth[i], children = 0;
        if (kind == node_kind::sequence || kind == node_kind::selector) { seed = seed * 1664525u + 1013904223u; children = 3 + (seed >> 8) % 3; }
        else if (kind == node_kind::inverter) children = 1;
        nodes[i].first = uint32_t(nodes.size()); nodes[i].count = children;
        for (uint32_t c = 0; c < children; ++c) {
            seed = seed * 1664525u + 1013904223u; uint32_t r = seed >> 8, pick = r % 10;
            node_kind made = node_kind::action;
            if (level < 2 && pick < 5) made = node_kind::sequence;
            else if (level < 2) made = node_kind::selector;
            else if (level < 4 && pick < 3) made = node_kind::sequence;
            else if (level < 4 && pick < 6) made = node_kind::selector;
            else if (level < 4 && pick < 7) made = node_kind::inverter;
            else if (pick < 9) made = node_kind::condition;
            node m; m.kind = made; m.param = r >> 4;
            nodes.push_back(m); depth.push_back(level + 1);
        }
    }
    const size_t agents = 20000;
    std::vector<std::array<uint32_t, 8>> boards(agents);
    for (size_t a = 0; a < agents; ++a) for (size_t k = 0; k < 8; ++k) { seed = seed * 1664525u + 1013904223u; boards[a][k] = (seed >> 8) % 100; }
    uint64_t ran = 0, succeeded = 0;
    for (uint32_t frame = 0; frame < 150; ++frame) for (size_t a = 0; a < agents; ++a) if (tick(nodes, 0, boards[a], ran)) ++succeeded;
    uint64_t sum = 0;
    for (size_t a = 0; a < agents; ++a) for (size_t k = 0; k < 8; ++k) sum += boards[a][k];
    std::printf("%zu %llu %llu %llu\n", nodes.size(), (unsigned long long)ran, (unsigned long long)succeeded, (unsigned long long)sum);
}
