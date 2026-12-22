// The same delta snapshots with the same bit writer and reader on std::vector.
#include <cstdint>
#include <cstdio>
#include <vector>
struct entity_state { uint32_t x = 0, y = 0, z = 0, yaw = 0, health = 100; };
struct bit_writer {
    std::vector<uint8_t> bytes; uint64_t hold = 0; uint32_t held = 0;
    void put(uint32_t value, uint32_t bits) {
        hold |= uint64_t(value) << held; held += bits;
        while (held >= 8) { bytes.push_back(uint8_t(hold & 0xff)); hold >>= 8; held -= 8; }
    }
    void finish() { if (held > 0) bytes.push_back(uint8_t(hold & 0xff)); hold = 0; held = 0; }
};
struct bit_reader {
    size_t at = 0; uint64_t hold = 0; uint32_t held = 0;
    uint32_t take(const std::vector<uint8_t>& bytes, uint32_t bits) {
        while (held < bits) { hold |= uint64_t(bytes[at]) << held; ++at; held += 8; }
        uint32_t value = uint32_t(hold & ((uint64_t(1) << bits) - 1));
        hold >>= bits; held -= bits; return value;
    }
};
static void put_coordinate(bit_writer& w, uint32_t old, uint32_t now) {
    uint32_t delta = (now - old) & 0xffff;
    if (delta == 0) { w.put(0, 1); return; }
    w.put(1, 1);
    if (delta < 32 || delta >= 65504) { w.put(1, 1); w.put(delta & 63, 6); } else { w.put(0, 1); w.put(now, 16); }
}
static uint32_t take_coordinate(bit_reader& r, const std::vector<uint8_t>& bytes, uint32_t old) {
    if (r.take(bytes, 1) == 0) return old;
    if (r.take(bytes, 1) == 0) return r.take(bytes, 16);
    uint32_t small = r.take(bytes, 6);
    uint32_t delta = small < 32 ? small : small + 65472;
    return (old + delta) & 0xffff;
}
int main() {
    const size_t count = 4096;
    std::vector<entity_state> server, client; uint32_t seed = 31337;
    for (size_t i = 0; i < count; ++i) {
        seed = seed * 1664525u + 1013904223u; uint32_t r = seed >> 8;
        entity_state made; made.x = r & 0xffff; made.y = (r >> 4) & 0xffff; made.z = (r >> 8) & 0xffff; made.yaw = r & 1023;
        server.push_back(made); client.push_back(made);
    }
    bit_writer w; uint64_t sent = 0, check = 0xcbf29ce484222325ull;
    for (uint32_t tick = 0; tick < 1200; ++tick) {
        for (size_t i = 0; i < count; ++i) {
            seed = seed * 1664525u + 1013904223u; uint32_t r = seed >> 8;
            if (r % 10 < 3) {
                server[i].x = (server[i].x + (r >> 4) % 64 + 65504) & 0xffff;
                server[i].y = (server[i].y + (r >> 10) % 64 + 65504) & 0xffff;
            }
            if (r % 10 == 0) server[i].z = (r >> 3) & 0xffff;
            if (r % 4 == 1) server[i].yaw = (server[i].yaw + (r >> 16) % 16) & 1023;
            if (r % 50 == 7) server[i].health = (r >> 9) % 128;
        }
        w.bytes.clear();
        for (size_t i = 0; i < count; ++i) {
            entity_state now = server[i], old = client[i];
            if (now.x == old.x && now.y == old.y && now.z == old.z && now.yaw == old.yaw && now.health == old.health) { w.put(0, 1); continue; }
            w.put(1, 1);
            put_coordinate(w, old.x, now.x); put_coordinate(w, old.y, now.y); put_coordinate(w, old.z, now.z);
            if (now.yaw == old.yaw) w.put(0, 1); else { w.put(1, 1); w.put(now.yaw, 10); }
            if (now.health == old.health) w.put(0, 1); else { w.put(1, 1); w.put(now.health, 7); }
        }
        w.finish();
        sent += w.bytes.size();
        for (uint8_t b : w.bytes) check = (check ^ uint64_t(b)) * 1099511628211ull;
        bit_reader r;
        for (size_t i = 0; i < count; ++i) {
            if (r.take(w.bytes, 1) == 0) continue;
            client[i].x = take_coordinate(r, w.bytes, client[i].x);
            client[i].y = take_coordinate(r, w.bytes, client[i].y);
            client[i].z = take_coordinate(r, w.bytes, client[i].z);
            if (r.take(w.bytes, 1) == 1) client[i].yaw = r.take(w.bytes, 10);
            if (r.take(w.bytes, 1) == 1) client[i].health = r.take(w.bytes, 7);
        }
    }
    uint64_t wrong = 0, sum = 0;
    for (size_t i = 0; i < count; ++i) {
        entity_state a = server[i], b = client[i];
        if (a.x != b.x || a.y != b.y || a.z != b.z || a.yaw != b.yaw || a.health != b.health) ++wrong;
        sum += uint64_t(b.x + b.y + b.z + b.yaw + b.health);
    }
    std::printf("%llu %llu %llu %llu\n", (unsigned long long)sent, (unsigned long long)check, (unsigned long long)wrong, (unsigned long long)sum);
}
